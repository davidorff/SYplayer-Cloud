#!/usr/bin/env python3
"""Inject the pinned FFmpeg MOV seek fix into the upstream Windows libmpv build."""
from __future__ import annotations

import argparse
from pathlib import Path

FFMPEG_COMMIT = "3166f4523bb7c31e18fdcc498d41fc5c284a21ab"
MPV_COMMIT = "afd386480c27e8556e9fdef503a9ca82ab754d4f"
GME_REPOSITORY = "https://github.com/libgme/game-music-emu.git"
GME_COMMIT = "e76bdc0cb916e79aa540290e6edd0c445879d3ba"

DOWNLOAD_GUARD = '''    # build.sh's first download command is intentionally non-fatal; retry it
    # before update/fullclean so a missing source checkout cannot fail later.
    # SYPLAYER_SOURCE_DOWNLOAD_RETRY
    download_ok=0
    for attempt in 1 2 3 4 5; do
        if ninja -C "$buildroot/build$bit" download; then
            download_ok=1
            break
        fi
        echo "Source download incomplete (attempt $attempt/5); retrying in 8 seconds." >&2
        sleep 8
    done
    if [ "$download_ok" -ne 1 ]; then
        echo "Source download failed after five attempts; stopping before update." >&2
        exit 1
    fi
'''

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


def patch_game_music_emu_recipe(toolchain_root: Path) -> None:
    recipe = toolchain_root / "packages" / "game-music-emu.cmake"
    if not recipe.is_file():
        raise RuntimeError(f"Expected upstream dependency recipe is missing: {recipe}")

    content = recipe.read_text(encoding="utf-8")
    old = "    GIT_REPOSITORY https://bitbucket.org/mpyne/game-music-emu.git\n"
    new = (
        f"    GIT_REPOSITORY {GME_REPOSITORY}\n"
        f"    GIT_TAG {GME_COMMIT}\n"
    )

    if old in content:
        if content.count(old) != 1:
            raise RuntimeError("Expected exactly one legacy Game Music Emu repository URL")
        content = content.replace(old, new, 1)
        recipe.write_text(content, encoding="utf-8", newline="\n")
    elif content.count(new) == 1:
        pass
    else:
        raise RuntimeError("Game Music Emu recipe did not match the expected legacy or patched form")

    print(f"GAME_MUSIC_EMU_SOURCE=PASS REPOSITORY={GME_REPOSITORY} COMMIT={GME_COMMIT}")


def patch_ffmpeg_cleanup(toolchain_root: Path) -> None:
    recipe = toolchain_root / "cmake" / "custom_steps.cmake"
    if not recipe.is_file():
        raise RuntimeError(f"Expected upstream cleanup helper is missing: {recipe}")

    content = recipe.read_text(encoding="utf-8")
    old = '''        set(COMMAND_FORCE_UPDATE COMMAND bash -c "git -C <SOURCE_DIR> am --abort 2> /dev/null || true"
                                 COMMAND ${stamp_dir}/reset_head.sh
                                 COMMAND bash -c "git -C <SOURCE_DIR> restore .")'''
    new = '''        if("${_name}" STREQUAL "ffmpeg")
            # FFmpeg is checked out at a pinned detached commit and patched in-place.
            # Do not reset it to @{u} or clean its generated patch files after install.
            set(remove_cmd "find <BINARY_DIR> -mindepth 1 -delete")
            set(COMMAND_FORCE_UPDATE "")
        else()
            set(COMMAND_FORCE_UPDATE COMMAND bash -c "git -C <SOURCE_DIR> am --abort 2> /dev/null || true"
                                     COMMAND ${stamp_dir}/reset_head.sh
                                     COMMAND bash -c "git -C <SOURCE_DIR> restore .")
        endif()'''

    if old in content:
        if content.count(old) != 1:
            raise RuntimeError("Expected exactly one upstream cleanup command block")
        content = content.replace(old, new, 1)
        recipe.write_text(content, encoding="utf-8", newline="\n")
    elif content.count(new) == 1:
        pass
    else:
        raise RuntimeError("FFmpeg cleanup block did not match the known upstream recipe")

    print("FFMPEG_PINNED_SOURCE_CLEANUP=PASS")


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--build-script", required=True, type=Path)
    ap.add_argument("--toolchain-root", required=True, type=Path)
    args = ap.parse_args()

    p = args.build_script.resolve()
    toolchain_root = args.toolchain_root.resolve()
    patch_game_music_emu_recipe(toolchain_root)
    patch_ffmpeg_cleanup(toolchain_root)

    text = p.read_text(encoding="utf-8")
    download_anchor = "    ninja -C $buildroot/build$bit update\n"
    download_count = text.count(download_anchor)
    if download_count != 1:
        raise RuntimeError(
            f"Expected one upstream update insertion point, found {download_count}"
        )
    if "SYPLAYER_SOURCE_DOWNLOAD_RETRY" in text:
        raise RuntimeError("Source download retry hook already exists; refusing duplicate injection")
    text = text.replace(download_anchor, DOWNLOAD_GUARD + download_anchor, 1)

    mpv_anchor = "    ninja -C $buildroot/build$bit mpv-fullclean\n"
    mpv_count = text.count(mpv_anchor)
    if mpv_count != 1:
        raise RuntimeError(f"Expected one mpv-fullclean insertion point, found {mpv_count}")
    if "FFmpeg source checkout missing" in text or "mov-seek-index-test" in text:
        raise RuntimeError("Seek-fix hook already exists; refusing a second injection")
    text = text.replace(mpv_anchor, mpv_anchor + INJECTION, 1)

    p.write_text(text, encoding="utf-8", newline="\n")
    print(
        "MPV_SEEKFIX_BUILD_HOOK=PASS "
        f"FFMPEG={FFMPEG_COMMIT} MPV={MPV_COMMIT}"
    )


if __name__ == "__main__":
    main()
