#!/usr/bin/env python3
"""Regression contracts for exact seekbar commits and seek restart diagnostics (SYplayer 0.2.79)."""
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


assert "project(SYplayer VERSION 0.2.79 LANGUAGES CXX)" in cmake
assert 'QCoreApplication::setApplicationVersion("0.2.79");' in main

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

# Preview remains visual-only; both click and drag release use one precise seek.
assert "mpv_.seek" not in preview, "drag preview must not dispatch MPV seek commands"
assert release.count("mpv_.seekAbsolute(target);") == 1
assert "seekAbsoluteKeyframes" not in release
assert "absolute+exact" in release
assert "seekbar_commit" in release
assert "seekbar_playback_restart" in player
assert "seekPreviewMoveCount_" in preview
assert "seekCommitDiagnosticClock_" in header
assert "seekCommitDiagnosticPending_" in header

# The engine's precise-seek implementation explicitly passes absolute + exact.
exact_seek = body(
    engine,
    "void MpvEngine::seekAbsolute(double seconds) {",
    "void MpvEngine::seekAbsoluteKeyframes(double seconds) {",
)
assert '"absolute", "exact"' in exact_seek
assert 'file-local-options/hr-seek-demuxer-offset' in engine
assert 'file-local-options/initial-audio-sync' in engine
assert 'file-local-options/audio-delay' in engine
assert "demuxer-start-time" in engine
assert "timestampOffsetSeconds_" in engine and "timestampsRebased_" in engine

print("SYPLAYER_V0279_EXACT_SEEKBAR_CONTRACTS=PASS")
