#!/usr/bin/env python3
"""Static source-contract checks for SYplayer 0.2.38."""
from pathlib import Path
import sys

ROOT = Path(sys.argv[1] if len(sys.argv) > 1 else ".")

def source(path):
    p = ROOT / path
    if not p.is_file():
        raise SystemExit(f"FAIL: missing source file: {path}")
    return p.read_text(encoding="utf-8")

def require(condition, message):
    if not condition:
        raise SystemExit("FAIL: " + message)

cmake = source("CMakeLists.txt")
main = source("src/main.cpp")
player_h = source("src/playerwindow.h")
player_cpp = source("src/playerwindow.cpp")
playlist_h = source("src/playlistwindow.h")
playlist_cpp = source("src/playlistwindow.cpp")
mpv_h = source("src/mpvengine.h")
mpv_cpp = source("src/mpvengine.cpp")
diag_h = source("src/memorydiagnostics.h")
diag_cpp = source("src/memorydiagnostics.cpp")

# Version and dependency.
require("project(SYplayer VERSION 0.2.38 LANGUAGES CXX)" in cmake,
        "CMake project version must be 0.2.38")
require("psapi dxgi)" in cmake, "DXGI must be linked for GPU memory budget queries")
require('QCoreApplication::setApplicationVersion("0.2.38");' in main,
        "application version must be 0.2.38")

# A normal launch must remain idle. Explicit file arguments and LSR add-only
# requests keep their prior semantics.
require("player.resumeLastPlaybackOnStartup()" not in main,
        "normal application startup must not resume/play the previous file")
require("resumeLastPlaybackOnStartup" not in player_h + player_cpp,
        "startup auto-resume API must be removed")
require("player.playExternalFileNow(startupPlayPath)" in main,
        "explicit command-line file playback must remain available")
require("hasExternalAdd" in main and "--lsr-add" in main,
        "LSR add-only entry point must remain available")

# Current playback location must be sampled before player/MPV teardown.
require("bool MpvEngine::tryTimePosition(double* seconds) const" in mpv_cpp,
        "MPV must expose a checked time-pos getter")
capture_start = player_cpp.find("void PlayerWindow::captureLastPlaybackPosition()")
capture_end = player_cpp.find("void PlayerWindow::applyPendingResumePosition()", capture_start)
require(capture_start >= 0 and capture_end > capture_start,
        "position capture implementation must exist")
capture = player_cpp[capture_start:capture_end]
require("mpv_.tryTimePosition(&pos)" in capture,
        "shutdown checkpoint must query current MPV time-pos")
require("!mpvFileReady_" not in capture.split("const QString positionKey")[0],
        "position checkpoint must not be blocked solely by FILE_LOADED state")
require("pendingResumePosition_" in capture and "resumeSeekGuardTarget_" in capture,
        "pending resume/seek guard positions must be preserved")
close_start = player_cpp.find("void PlayerWindow::closeEvent(QCloseEvent* event)")
close_end = player_cpp.find("PlayerWindow::~PlayerWindow()", close_start)
close_body = player_cpp[close_start:close_end]
require("captureLastPlaybackPosition();" in close_body,
        "closeEvent must capture before shutdown")
require(close_body.find("captureLastPlaybackPosition();") < close_body.find("closing_ = true;"),
        "closeEvent must capture before marking closing")
destructor_start = player_cpp.find("PlayerWindow::~PlayerWindow()")
destructor_end = player_cpp.find("QString PlayerWindow::mpvPath()", destructor_start)
destructor = player_cpp[destructor_start:destructor_end]
require("if (loaded_ && !currentPath_.isEmpty()) captureLastPlaybackPosition();" in destructor,
        "destructor must capture position before MPV object teardown")
require("aboutToQuit" in player_cpp and "saveSettings();" in player_cpp,
        "application shutdown must checkpoint settings")
require("QSaveFile" in player_cpp,
        "settings continue using atomic QSaveFile persistence")

# Previous/next should anchor to the currently loaded file, not list selection.
nav_start = player_cpp.find("void PlayerWindow::playAdjacentFile(bool next)")
nav_end = player_cpp.find("void PlayerWindow::closeCurrentMedia()", nav_start)
require(nav_start >= 0 and nav_end > nav_start,
        "current-playback navigation helper must exist")
nav = player_cpp[nav_start:nav_end]
require("playlist_->adjacentMediaPath(next, currentPath_)" in nav,
        "adjacent selection must use currentPath_ as reference")
require('add("previous"' in player_cpp and 'add("next"' in player_cpp,
        "previous/next shortcuts must remain configurable")
require("playAdjacentFile(false)" in player_cpp and "playAdjacentFile(true)" in player_cpp,
        "previous/next controls and shortcuts must use active-playback navigation")
require("previousFileRequested" in player_h + playlist_h + playlist_cpp and
        "nextFileRequested" in player_h + playlist_h + playlist_cpp,
        "playlist must forward PageUp/PageDown navigation requests")
require("VK_PRIOR" in player_cpp and "VK_NEXT" in player_cpp,
        "native Windows PageUp/PageDown must be handled")
require("playAdjacentFile(keyEvent->key() == Qt::Key_PageDown)" in player_cpp,
        "playlist-focused PageUp/PageDown must play previous/next instead of scrolling")
require("emit previousRequested();" in playlist_cpp and "emit nextRequested();" in playlist_cpp,
        "playlist list must emit previous/next requests")
require("QKeySequence(key)" in player_cpp and "Qt::Key_PageUp" in player_cpp and
        "Qt::Key_PageDown" in player_cpp,
        "player PageUp/PageDown shortcuts must be registered")

# Session-safe diagnostics, default OFF, and no logging/buffering while disabled.
require("MemoryDiagnostics(MpvEngine* mpv" in diag_h and "logging_ = false" in diag_h,
        "diagnostics must retain a disabled default")
require("if (!logging_) return;" in diag_cpp,
        "events must not buffer or write while diagnostics are disabled")
require("beginPlaybackSession" in player_cpp and "setPlaybackState" in player_cpp,
        "player lifecycle must notify the diagnostics session/state model")
require("quint64 activeSessionId_" in diag_h and "quint64 lastClosedSessionId_" in diag_h and
        "quint64 loggingGeneration_" in diag_h,
        "diagnostics must track active/closed session IDs and log generations")
require("activeSessionId_ != 0" in diag_cpp and "lastClosedSessionId_ != endedSession" in diag_cpp and
        "loggingGeneration_ != generation" in diag_cpp and
        'playbackState_ != QStringLiteral("idle")' in diag_cpp,
        "delayed post-close samples must be invalidated by new playback or logging changes")
require("after_close_%1s" in diag_cpp and "5000, 15000, 30000, 60000" in diag_cpp,
        "5/15/30/60 second close samples must remain")
require("QueryWorkingSet(" in diag_cpp and "VirtualQueryEx(" in diag_cpp,
        "Private Working Set and Virtual Bytes must be sampled")
require("QueryVideoMemoryInfo(" in diag_cpp and "DXGI_MEMORY_SEGMENT_GROUP_LOCAL" in diag_cpp and
        "DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL" in diag_cpp,
        "dedicated/shared GPU usage and budgets must be sampled")
require("mpv_->diagnosticSnapshot()" in diag_cpp and "demuxer_cache_duration" in mpv_cpp,
        "read-only MPV cache/decoder/output diagnostics must be captured")
require("memory_%1.csv" in diag_cpp and "gpu_memory_%1.csv" in diag_cpp and
        "mpv_state_%1.csv" in diag_cpp and "memory_events_%1.log" in diag_cpp,
        "process/GPU/MPV CSV and event log must remain separate")
require('QStringLiteral("Diagnostics")' in diag_cpp,
        "diagnostic logs must remain in the local Diagnostics folder")

# Distinguish real playback restarts from repeated MPV playback-restart notifications.
require("mpv_playback_restart" in player_cpp and
        'QStringLiteral("playback_restart")' not in player_cpp,
        "MPV playback_restart must not masquerade as a new playback session")

print("SYPLAYER_0.2.38_SOURCE_CONTRACTS=PASS")
