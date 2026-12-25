#!/usr/bin/env python3
from pathlib import Path
import sys

root = Path(sys.argv[1])
main = (root / "src" / "main.cpp").read_text(encoding="utf-8")
player = (root / "src" / "playerwindow.cpp").read_text(encoding="utf-8")
header = (root / "src" / "playerwindow.h").read_text(encoding="utf-8")
cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")

assert "project(SYplayer VERSION 0.2.77 LANGUAGES CXX)" in cmake
assert 'QCoreApplication::setApplicationVersion("0.2.77");' in main
assert 'QFile file(logPath);' in main and "QIODevice::Append" in main
assert "void resetIpcLog()" in main and "QIODevice::Truncate" in main
assert "if (isPrimaryProfile)" in main and "resetIpcLog();" in main
assert 'QStringLiteral("PlaybackCache")' in main and "removeRecursively()" in main
assert "prepareFragmentedMp4PlaybackPath(" not in player
assert "prepareFragmentedMp4TimestampPlaybackPath(" not in player
assert "prepareMp4EditListOriginPlaybackPath(" not in player
assert "QStringLiteral(\"PlaybackCache\")" not in player
assert "probeFragmentedMp4Timeline(sourcePath)" in player
assert "logPlaybackTimelineDiagnostic" in player
assert 'QStringLiteral("playback_start_nonzero")' in player
assert 'QStringLiteral("playback_duration_invalid")' in player
assert 'QStringLiteral("mp4_duration_probe_missing")' in player
assert "playbackStartDiagnosticLogged_" in header
assert "playbackDurationDiagnosticLogged_" in header
print("SYPLAYER_V0277_NO_PLAYBACKCACHE_TIMELINE_DIAGNOSTICS=PASS")
