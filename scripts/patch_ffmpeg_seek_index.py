#!/usr/bin/env python3
"""Apply the narrowly scoped MOV seek-index fix to the pinned FFmpeg source."""
from __future__ import annotations

import argparse
import subprocess
from pathlib import Path

EXPECTED_FFMPEG_COMMIT = "3166f4523bb7c31e18fdcc498d41fc5c284a21ab"

HEADER = r'''/*
 * Helpers for MOV sample indexes containing more than one timestamp epoch.
 *
 * AVIndexEntry arrays are normally ordered by timestamp. Some fragmented MP4
 * files append tail fragments whose tfdt values restart near zero. In that
 * case, the ordinary libavformat binary search is invalid for the entire
 * array. Search each individually monotonic span and select the best matching
 * candidate across those spans instead.
 */
#ifndef AVFORMAT_MOV_SEEK_INDEX_H
#define AVFORMAT_MOV_SEEK_INDEX_H

#ifdef FF_MOV_SEEK_INDEX_TEST_STUB
#include "tests/mov_seek_index_test_stub.h"
#else
#include "avformat.h"
#endif

static inline int ff_mov_index_search_timestamp_range(const AVIndexEntry *entries,
                                                       int nb_entries,
                                                       int64_t wanted_timestamp,
                                                       int flags)
{
    int low = 0;
    int high = nb_entries;
    int m;
    const int step = (flags & AVSEEK_FLAG_BACKWARD) ? -1 : 1;

    if (!entries || nb_entries <= 0)
        return -1;

    /* Find the closest timestamp bound inside this monotonic span. */
    while (low < high) {
        const int middle = low + (high - low) / 2;
        const int before_or_equal = entries[middle].timestamp <= wanted_timestamp;
        if ((step < 0 && before_or_equal) ||
            (step > 0 && entries[middle].timestamp < wanted_timestamp))
            low = middle + 1;
        else
            high = middle;
    }
    m = step < 0 ? low - 1 : low;

    /* Never return a discarded sample; when needed, keep moving toward the
     * requested direction until a keyframe is found. */
    while (m >= 0 && m < nb_entries) {
        const int sample_flags = entries[m].flags;
        if (!(sample_flags & AVINDEX_DISCARD_FRAME) &&
            ((flags & AVSEEK_FLAG_ANY) || (sample_flags & AVINDEX_KEYFRAME)))
            return m;
        m += step;
    }

    return -1;
}

static inline int ff_mov_index_search_timestamp(const AVIndexEntry *entries,
                                                 int nb_entries,
                                                 int64_t wanted_timestamp,
                                                 int flags)
{
    const int backward = !!(flags & AVSEEK_FLAG_BACKWARD);
    int selected = -1;
    int start = 0;
    int64_t selected_timestamp = backward ? INT64_MIN : INT64_MAX;

    while (start < nb_entries) {
        int end = start + 1;
        int candidate;

        /* Each span is nondecreasing; a strict decrease starts a new epoch. */
        while (end < nb_entries &&
               entries[end].timestamp >= entries[end - 1].timestamp)
            end++;

        candidate = ff_mov_index_search_timestamp_range(entries + start,
                                                         end - start,
                                                         wanted_timestamp,
                                                         flags);
        if (candidate >= 0) {
            const int absolute_candidate = start + candidate;
            const int64_t candidate_timestamp = entries[absolute_candidate].timestamp;
            const int is_better = selected < 0 ||
                (backward ? candidate_timestamp > selected_timestamp
                          : candidate_timestamp < selected_timestamp);

            if (is_better) {
                selected = absolute_candidate;
                selected_timestamp = candidate_timestamp;
            }
        }

        start = end;
    }

    return selected;
}

#endif /* AVFORMAT_MOV_SEEK_INDEX_H */
'''

TEST_STUB = r'''#ifndef AVFORMAT_MOV_SEEK_INDEX_TEST_STUB_H
#define AVFORMAT_MOV_SEEK_INDEX_TEST_STUB_H
#include <stdint.h>

typedef struct AVIndexEntry {
    int64_t timestamp;
    int flags;
} AVIndexEntry;

#define AVINDEX_KEYFRAME       0x0001
#define AVINDEX_DISCARD_FRAME  0x0002
#define AVSEEK_FLAG_BACKWARD   0x0001
#define AVSEEK_FLAG_ANY        0x0004
#endif
'''

TEST = r'''#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define FF_MOV_SEEK_INDEX_TEST_STUB
#include "../mov_seek_index.h"

static void set_entry(AVIndexEntry *entry, int64_t timestamp, int flags)
{
    memset(entry, 0, sizeof(*entry));
    entry->timestamp = timestamp;
    entry->flags = flags;
}

int main(void)
{
    AVIndexEntry entries[7];

    set_entry(&entries[0], 2060, AVINDEX_KEYFRAME);
    set_entry(&entries[1], 2061, 0);
    set_entry(&entries[2], 2062, AVINDEX_KEYFRAME);
    set_entry(&entries[3], 2064, AVINDEX_KEYFRAME);
    set_entry(&entries[4], 2066, AVINDEX_KEYFRAME);
    /* A physically appended tail fragment resets timestamps near zero. */
    set_entry(&entries[5], 0, AVINDEX_KEYFRAME);
    set_entry(&entries[6], 2, AVINDEX_KEYFRAME);

    assert(ff_mov_index_search_timestamp(entries, 7, 2063,
                                         AVSEEK_FLAG_BACKWARD) == 2);
    assert(ff_mov_index_search_timestamp(entries, 7, 2063, 0) == 3);
    assert(ff_mov_index_search_timestamp(entries, 7, 2065,
                                         AVSEEK_FLAG_BACKWARD) == 3);
    assert(ff_mov_index_search_timestamp(entries, 7, 2065, 0) == 4);

    /* A target in the reset tail must still find that tail's own samples. */
    assert(ff_mov_index_search_timestamp(entries, 7, 1,
                                         AVSEEK_FLAG_BACKWARD) == 5);
    assert(ff_mov_index_search_timestamp(entries, 7, 1, 0) == 6);

    /* Out-of-range behavior remains consistent with the requested direction. */
    assert(ff_mov_index_search_timestamp(entries, 7, 2067,
                                         AVSEEK_FLAG_BACKWARD) == 4);
    assert(ff_mov_index_search_timestamp(entries, 7, 2067, 0) == -1);

    /* The target recording's appended reset tail is marked as discarded. */
    {
        AVIndexEntry with_discarded_tail[7];
        memcpy(with_discarded_tail, entries, sizeof(entries));
        with_discarded_tail[5].flags |= AVINDEX_DISCARD_FRAME;
        with_discarded_tail[6].flags |= AVINDEX_DISCARD_FRAME;
        assert(ff_mov_index_search_timestamp(with_discarded_tail, 7, 2063,
                                             AVSEEK_FLAG_BACKWARD) == 2);
        assert(ff_mov_index_search_timestamp(with_discarded_tail, 7, 2063, 0) == 3);
        assert(ff_mov_index_search_timestamp(with_discarded_tail, 7, 1,
                                             AVSEEK_FLAG_BACKWARD) == -1);
    }

    /* Discarded entries are skipped before keyframe selection. */
    {
        AVIndexEntry discarded[4];
        set_entry(&discarded[0], 10, AVINDEX_KEYFRAME);
        set_entry(&discarded[1], 11, AVINDEX_KEYFRAME | AVINDEX_DISCARD_FRAME);
        set_entry(&discarded[2], 12, AVINDEX_KEYFRAME);
        set_entry(&discarded[3], 13, AVINDEX_KEYFRAME);
        assert(ff_mov_index_search_timestamp(discarded, 4, 11,
                                             AVSEEK_FLAG_BACKWARD) == 0);
        assert(ff_mov_index_search_timestamp(discarded, 4, 11, 0) == 2);
    }

    /* A monotonic index remains a single span with the original search rules. */
    {
        AVIndexEntry monotonic[4];
        set_entry(&monotonic[0], 10, AVINDEX_KEYFRAME);
        set_entry(&monotonic[1], 11, 0);
        set_entry(&monotonic[2], 12, AVINDEX_KEYFRAME);
        set_entry(&monotonic[3], 13, AVINDEX_KEYFRAME);
        assert(ff_mov_index_search_timestamp(monotonic, 4, 11,
                                             AVSEEK_FLAG_BACKWARD) == 0);
        assert(ff_mov_index_search_timestamp(monotonic, 4, 11, 0) == 2);
    }

    puts("MOV_SEEK_INDEX_SEGMENTED=PASS");
    return 0;
}
'''

DETECTION_BLOCK = '''    /*
     * av_index_search_timestamp() assumes that the complete sample index is
     * monotonic. Some fragmented MP4 files append a short tail whose tfdt
     * restarts near zero after the main timeline. Detect that once after the
     * file index has been built so seeks use reset-aware lookup only when
     * the index actually needs it.
     */
    for (i = 0; i < s->nb_streams; i++) {
        FFStream *const index_stream = ffstream(s->streams[i]);
        for (int sample = 1; sample < index_stream->nb_index_entries; sample++) {
            if (index_stream->index_entries[sample].timestamp <
                index_stream->index_entries[sample - 1].timestamp) {
                mov->has_non_monotonic_index = 1;
                av_log(s, AV_LOG_VERBOSE,
                       "MOV: non-monotonic sample index detected; using segmented seek lookup\\n");
                break;
            }
        }
        if (mov->has_non_monotonic_index)
            break;
    }
'''


def replace_once(text: str, old: str, new: str, label: str) -> str:
    count = text.count(old)
    if count != 1:
        raise RuntimeError(f"{label}: expected exactly one source match, found {count}")
    return text.replace(old, new, 1)


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--ffmpeg-root", required=True, type=Path)
    parser.add_argument("--allow-unpinned", action="store_true",
                        help="only for synthetic fixture validation")
    args = parser.parse_args()
    root = args.ffmpeg_root.resolve()

    if not args.allow_unpinned:
        revision = subprocess.check_output(
            ["git", "-C", str(root), "rev-parse", "HEAD"], text=True
        ).strip()
        if revision != EXPECTED_FFMPEG_COMMIT:
            raise RuntimeError(
                f"Pinned FFmpeg revision mismatch: {revision}; expected {EXPECTED_FFMPEG_COMMIT}"
            )

    mov_path = root / "libavformat" / "mov.c"
    isom_path = root / "libavformat" / "isom.h"
    helper_path = root / "libavformat" / "mov_seek_index.h"
    test_dir = root / "libavformat" / "tests"
    test_dir.mkdir(parents=True, exist_ok=True)

    mov = mov_path.read_text(encoding="utf-8")
    isom = isom_path.read_text(encoding="utf-8")

    mov = replace_once(
        mov,
        '#include "replaygain.h"\n',
        '#include "replaygain.h"\n#include "mov_seek_index.h"\n',
        "MOV helper include",
    )
    isom = replace_once(
        isom,
        "    MOVFragmentIndex frag_index;\n    uint8_t *pssh_side_data;\n",
        "    MOVFragmentIndex frag_index;\n    int has_non_monotonic_index;\n    uint8_t *pssh_side_data;\n",
        "MOVContext detection flag",
    )

    mov = replace_once(
        mov,
        """    for (i = 0; i < mov->frag_index.nb_items; i++)
        if (mov->frag_index.item[i].moof_offset <= mov->fragment.moof_offset)
            mov->frag_index.item[i].headers_read = 1;

    return 0;
}

static AVIndexEntry *mov_find_next_sample""",
        """    for (i = 0; i < mov->frag_index.nb_items; i++)
        if (mov->frag_index.item[i].moof_offset <= mov->fragment.moof_offset)
            mov->frag_index.item[i].headers_read = 1;

""" + DETECTION_BLOCK + """
    return 0;
}

static AVIndexEntry *mov_find_next_sample""",
        "post-header index discontinuity scan",
    )

    seek_start = mov.index("static int mov_seek_stream(")
    seek_end = mov.index("static int64_t mov_get_skip_samples", seek_start)
    seek_func = mov[seek_start:seek_end]
    seek_func = replace_once(
        seek_func,
        "    MOVStreamContext *sc = st->priv_data;\n",
        "    MOVContext *mov = s->priv_data;\n    MOVStreamContext *sc = st->priv_data;\n",
        "MOVContext seek local",
    )
    seek_func = replace_once(
        seek_func,
        "        sample = av_index_search_timestamp(st, timestamp, flags);\n",
        """        sample = mov->has_non_monotonic_index
            ? ff_mov_index_search_timestamp(sti->index_entries,
                                            sti->nb_index_entries, timestamp, flags)
            : av_index_search_timestamp(st, timestamp, flags);
""",
        "primary seek lookup",
    )
    seek_func = replace_once(
        seek_func,
        "        requested_sample = av_index_search_timestamp(st, next_ts, flags);\n",
        """        requested_sample = mov->has_non_monotonic_index
            ? ff_mov_index_search_timestamp(sti->index_entries,
                                             sti->nb_index_entries, next_ts, flags)
            : av_index_search_timestamp(st, next_ts, flags);
""",
        "HEVC lookback seek lookup",
    )
    mov = mov[:seek_start] + seek_func + mov[seek_end:]

    if helper_path.exists():
        raise RuntimeError(f"Refusing to overwrite existing helper: {helper_path}")
    (root / "libavformat" / "tests" / "mov_seek_index_test_stub.h").write_text(
        TEST_STUB, encoding="utf-8", newline="\n"
    )
    (root / "libavformat" / "tests" / "mov_seek_index_test.c").write_text(
        TEST, encoding="utf-8", newline="\n"
    )
    helper_path.write_text(HEADER, encoding="utf-8", newline="\n")
    mov_path.write_text(mov, encoding="utf-8", newline="\n")
    isom_path.write_text(isom, encoding="utf-8", newline="\n")
    print("FFMPEG_MOV_SEEK_INDEX_PATCH=PASS")
    print(f"FFMPEG_COMMIT={EXPECTED_FFMPEG_COMMIT}")


if __name__ == "__main__":
    main()
