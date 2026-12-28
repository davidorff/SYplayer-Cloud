#!/usr/bin/env python3
"""Source contracts for SYplayer 0.2.83 timeline-aware seek diagnostics."""
from pathlib import Path
import sys

root = Path(sys.argv[1])
player = (root / "src" / "playerwindow.cpp").read_text(encoding="utf-8")
engine = (root / "src" / "mpvengine.cpp").read_text(encoding="utf-8")
engine_header = (root / "src" / "mpvengine.h").read_text(encoding="utf-8")
player_header = (root / "src" / "playerwindow.h").read_text(encoding="utf-8")
cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
main = (root / "src" / "main.cpp").read_text(encoding="utf-8")

def body(source: str, start: str, end: str) -> str:
    first = source.find(start)
    last = source.find(end, first + len(start))
    assert first >= 0 and last > first, f"function boundaries missing: {start}"
    return source[first:last]

assert "project(SYplayer VERSION 0.2.83 LANGUAGES CXX)" in cmake
assert 'QCoreApplication::setApplicationVersion("0.2.83");' in main

# Preserve preview-only behavior and exactly one precise absolute seek.
preview = body(player, "void PlayerWindow::seekPreviewMoved(int value) {",
               "void PlayerWindow::setVolumeFromSlider(int value){")
release = body(player, "void PlayerWindow::seekReleased(){",
               "void PlayerWindow::seekPreviewMoved(int value) {")
assert "mpv_.seek" not in preview
assert release.count("mpv_.seekAbsolute(target);") == 1
assert '"absolute+exact"' in release
assert "seekSyncDiagnosticTarget_ = target;" in release
assert "seekSyncDiagnosticTargetReached_ = false;" in release
assert "timestamp_context" in release

# The cached raw MPV PTS is translated to the player timeline without MPV getters.
snapshot = body(engine, "QJsonObject MpvEngine::syncDiagnosticSnapshot() const {",
                "QString MpvEngine::playbackInfo(const QString& filePath) const {")
assert "QJsonObject snapshot = syncDiagnosticSnapshotCache_;" in snapshot
assert 'snapshot.insert(QStringLiteral("raw_time_pos_sec"), rawPositionValue);' in snapshot
assert "timestampOffsetSeconds_" in snapshot
assert "timestampsRebased_" in snapshot
assert "timestampModeResolved_" in snapshot
assert "rawPosition - timestampOffsetSeconds_" in snapshot
assert 'snapshot.insert(QStringLiteral("time_pos_sec"), timelinePosition);' in snapshot
for blocking_call in ("getDouble(", "getInt64(", "getFlag(", "getString(",
                      "getProperty_(", "getPropertyString_("):
    assert blocking_call not in snapshot, f"blocking getter remains in snapshot: {blocking_call}"

# Restart logging distinguishes raw PTS from normalized timeline position.
restart = body(player, "connect(&mpv_, &MpvEngine::playbackRestarted, this, [this] {",
               "connect(playlist_, &PlaylistWindow::pathsAboutToBePermanentlyDeleted")
assert 'diagnosticSnapshot.value(QStringLiteral("time_pos_sec"))' in restart
assert 'diagnosticSnapshot.value(QStringLiteral("raw_time_pos_sec"))' in restart
assert 'QStringLiteral("raw_actual_position_sec")' in restart
assert 'QStringLiteral("position_error_sec")' in restart

# The completion observation requires a restart, seeking=false and a bounded target error.
timer = body(player, "connect(&seekSyncDiagnosticTimer_, &QTimer::timeout, this, [this] {",
             "connect(&osdTimer_, &QTimer::timeout")
assert "seekSyncDiagnosticRestartSeen_ &&" in timer
assert "seekingKnown && !isSeeking" in timer
assert "kTargetToleranceSeconds = 0.5" in timer
assert "seekbar_target_reached" in timer
assert "seekbar_target_not_reached_timeout" in timer
assert "commit_to_target_ms" in timer
assert "restart_to_target_ms" in timer
assert "setInterval(250)" in player
assert "seekSyncDiagnosticSamplesRemaining_ = 40;" in release

# No playback tuning is introduced; existing decoder/output settings remain fixed.
assert 'setOption("vo", "gpu", error)' in engine
assert 'setOption("hwdec", "d3d11va,dxva2,auto-safe", error)' in engine
assert 'setOption("ao", "wasapi", error)' in engine
assert "mpv_.seekAbsolute(target);" in release

assert "double seekSyncDiagnosticTarget_ = -1.0;" in player_header
assert "bool seekSyncDiagnosticTargetReached_ = false;" in player_header
assert "ObservePropertyFn observeProperty_ = nullptr;" in engine_header
assert "QJsonObject syncDiagnosticSnapshotCache_;" in engine_header

print("SYPLAYER_V0283_TIMELINE_AWARE_SEEK_DIAGNOSTICS=PASS")
