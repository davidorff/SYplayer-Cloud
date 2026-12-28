#!/usr/bin/env python3
"""Regression contracts for single-commit mouse seekbar dragging in SYplayer 0.2.78."""
from pathlib import Path
import sys

root = Path(sys.argv[1])
player = (root / "src" / "playerwindow.cpp").read_text(encoding="utf-8")
header = (root / "src" / "playerwindow.h").read_text(encoding="utf-8")
engine = (root / "src" / "mpvengine.cpp").read_text(encoding="utf-8")
cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
main = (root / "src" / "main.cpp").read_text(encoding="utf-8")


def body(source: str, start: str, end: str) -> str:
    first = source.find(start)
    last = source.find(end, first + len(start))
    assert first >= 0 and last > first, f"function boundaries missing: {start}"
    return source[first:last]


assert "project(SYplayer VERSION 0.2.78 LANGUAGES CXX)" in cmake
assert 'QCoreApplication::setApplicationVersion("0.2.78");' in main

preview = body(
    player,
    "void PlayerWindow::seekPreviewMoved(int value) {",
    "void PlayerWindow::setVolumeFromSlider(int value){",
)
release = body(
    player,
    "void PlayerWindow::seekReleased(){",
    "void PlayerWindow::seekPreviewMoved(int value) {",
)

assert "mpv_.seek" not in preview, "drag preview must not dispatch MPV seek commands"
assert "seekPreviewTimer_" not in player and "seekPreviewTimer_" not in header
assert "pendingSeekPreviewTarget_" not in player and "pendingSeekPreviewTarget_" not in header
assert "lastSeekPreviewCommandTarget_" not in player and "lastSeekPreviewCommandTarget_" not in header
assert "sendPendingSeekPreview" not in player and "sendPendingSeekPreview" not in header
assert "previewTarget" in preview and 'QStringLiteral("미리보기")' in preview
assert release.count("mpv_.seekAbsoluteKeyframes(target)") == 1
assert release.count("mpv_.seekAbsolute(target)") == 1
assert "if (seekSliderMoved_)" in release

# Preserve accurate seek behavior and the existing MPV seek-mode distinction.
assert 'const char* mode = audioDelay() > 0.000001 ? "absolute+exact" : "absolute+keyframes";' in engine
assert 'file-local-options/hr-seek-demuxer-offset' in engine
assert 'file-local-options/initial-audio-sync' in engine
assert 'file-local-options/audio-delay' in engine
assert "demuxer-start-time" in engine
assert "timestampOffsetSeconds_" in engine and "timestampsRebased_" in engine

print("SYPLAYER_V0278_SINGLE_SEEKBAR_COMMIT=PASS")
