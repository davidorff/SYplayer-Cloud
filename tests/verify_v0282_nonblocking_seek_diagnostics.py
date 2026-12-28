#!/usr/bin/env python3
"""Source contracts for SYplayer 0.2.82 non-blocking seek diagnostics."""
from pathlib import Path
import sys

root = Path(sys.argv[1])
player = (root / "src" / "playerwindow.cpp").read_text(encoding="utf-8")
engine = (root / "src" / "mpvengine.cpp").read_text(encoding="utf-8")
engine_header = (root / "src" / "mpvengine.h").read_text(encoding="utf-8")
cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
main = (root / "src" / "main.cpp").read_text(encoding="utf-8")

def body(source: str, start: str, end: str) -> str:
    first = source.find(start)
    last = source.find(end, first + len(start))
    assert first >= 0 and last > first, f"function boundaries missing: {start}"
    return source[first:last]

assert "project(SYplayer VERSION 0.2.82 LANGUAGES CXX)" in cmake
assert 'QCoreApplication::setApplicationVersion("0.2.82");' in main

# Preserve the established preview-only behavior and exactly one precise seek.
preview = body(player, "void PlayerWindow::seekPreviewMoved(int value) {",
               "void PlayerWindow::setVolumeFromSlider(int value){")
release = body(player, "void PlayerWindow::seekReleased(){",
               "void PlayerWindow::seekPreviewMoved(int value) {")
assert "mpv_.seek" not in preview
assert release.count("mpv_.seekAbsolute(target);") == 1
assert '"absolute+exact"' in release

# Sampling is bounded to 10 seconds at 250 ms intervals (40 samples).
timer_setup = body(player, "seekSyncDiagnosticTimer_.setTimerType(Qt::PreciseTimer);",
                   "connect(&osdTimer_, &QTimer::timeout")
assert "seekSyncDiagnosticTimer_.setInterval(250);" in timer_setup
assert "seekSyncDiagnosticSamplesRemaining_ = 40;" in release
assert "seekSyncDiagnosticTimer_.start();" in release

# Property values are delivered by MPV events and copied into a GUI-thread cache.
assert '"mpv_observe_property"' in engine
assert "observeProperty_(handle_, 0, property.property, property.format)" in engine
assert "MPV_EVENT_PROPERTY_CHANGE" in engine
assert "updateSyncDiagnosticProperty(property->name" in engine
assert "ObservePropertyFn observeProperty_ = nullptr;" in engine_header
assert "QJsonObject syncDiagnosticSnapshotCache_;" in engine_header

# The diagnostic snapshot accessor is cache-only: no synchronous MPV property reads.
snapshot = body(engine, "QJsonObject MpvEngine::syncDiagnosticSnapshot() const {",
                "QString MpvEngine::playbackInfo(const QString& filePath) const {")
assert "return syncDiagnosticSnapshotCache_;" in snapshot
for blocking_call in ("getDouble(", "getInt64(", "getFlag(", "getString(", "getProperty_(", "getPropertyString_("):
    assert blocking_call not in snapshot, f"blocking getter remains in snapshot: {blocking_call}"

# Restart diagnostic and OSD positions are read from the cached observer snapshot.
restart = body(player, "connect(&mpv_, &MpvEngine::playbackRestarted, this, [this] {",
               "connect(playlist_, &PlaylistWindow::pathsAboutToBePermanentlyDeleted")
assert "diagnosticSnapshot.value(QStringLiteral(\"time_pos_sec\"))" in restart
assert "actualPositionValue.toDouble(-1.0)" in restart
assert "mpv_.timePosition()" not in restart

# Existing MPV playback configuration remains unchanged and the snapshot is read-only.
assert "setProperty_(" not in snapshot
assert 'setOption("vo", "gpu", error)' in engine
assert 'setOption("hwdec", "d3d11va,dxva2,auto-safe", error)' in engine
assert 'setOption("ao", "wasapi", error)' in engine

for prop in (
    "time-pos", "audio-pts", "avsync", "demuxer-cache-duration",
    "current-tracks/video/codec", "current-tracks/video/decoder",
    "current-tracks/audio/codec", "seeking", "paused-for-cache",
    "demuxer-cache-idle", "stream-pos", "frame-drop-count",
):
    assert f'"{prop}"' in engine, f"missing observed MPV property: {prop}"

print("SYPLAYER_V0282_NONBLOCKING_SEEK_DIAGNOSTICS=PASS")
