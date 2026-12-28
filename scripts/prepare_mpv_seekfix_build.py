#!/usr/bin/env python3
"""Inject the pinned, tested FFmpeg patch step into zhongfly's build script."""
from __future__ import annotations

import argparse
from pathlib import Path

FFMPEG_COMMIT = "3166f4523bb7c31e18fdcc498d41fc5c284a21ab"
MPV_COMMIT = "afd386480c27e8556e9fdef503a9ca82ab754d4f"

INJECTION = f'''    # Invalidate any cached FFmpeg build before patching its exact pinned source.
    ninja -C "$buildroot/build$bit" ffmpeg-fullclean
    # Pin the source pair used by SYplayer's existing libmpv 0.42.0 build.
    ffmpeg_src="$srcdir/ffmpeg"
    mpv_src="$srcdir/mpv"
    test -d "$ffmpeg_src/.git" || {{ echo "FFmpeg source checkout missing: $ffmpeg_src" >&2; exit 1; }}
    test -d "$mpv_src/.git" || {{ echo "mpv source checkout missing: $mpv_src" >&2; exit 1; }}
    git -C "$ffmpeg_src" fetch --filter=tree:0 origin {FFMPEG_COMMIT}
    git -C "$ffmpeg_src" checkout --detach {FFMPEG_COMMIT}
    git -C "$mpv_src" fetch --filter=tree:0 origin {MPV_COMMIT}
    git -C "$mpv_src" checkout --detach {MPV_COMMIT}
    test "$(git -C "$ffmpeg_src" rev-parse HEAD)" = "{FFMPEG_COMMIT}"
    test "$(git -C "$mpv_src" rev-parse HEAD)" = "{MPV_COMMIT}"
    python3 "$GITHUB_WORKSPACE/scripts/patch_ffmpeg_seek_index.py" --ffmpeg-root "$ffmpeg_src"
    gcc -std=c11 -O2 -Wall -Wextra -Werror \\
        -o "$buildroot/mov-seek-index-test" \\
        "$ffmpeg_src/libavformat/tests/mov_seek_index_test.c"
    "$buildroot/mov-seek-index-test"
'''


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--build-script", required=True, type=Path)
    args = ap.parse_args()
    p = args.build_script.resolve()
    text = p.read_text(encoding="utf-8")
    anchor = "    ninja -C $buildroot/build$bit mpv-fullclean\n"
    count = text.count(anchor)
    if count != 1:
        raise RuntimeError(f"Expected one mpv-fullclean insertion point, found {count}")
    if "FFmpeg source checkout missing" in text or "mov-seek-index-test" in text:
        raise RuntimeError("Seek-fix hook already exists; refusing a second injection")
    p.write_text(text.replace(anchor, anchor + INJECTION, 1), encoding="utf-8", newline="\n")
    print(f"MPV_SEEKFIX_BUILD_HOOK=PASS FFMPEG={FFMPEG_COMMIT} MPV={MPV_COMMIT}")


if __name__ == "__main__":
    main()
