#!/usr/bin/env python3
"""Source contracts for SYplayer 0.2.80 seek A/V-output diagnostics."""
from pathlib import Path
import sys

root = Path(sys.argv[1])
player = (root / "src" / "playerwindow.cpp").read_text(encoding="utf-8")
header = (root / "src" / "playerwindow.h").read_text(encoding="utf-8")
engine = (root / "src" / "mpvengine.cpp").read_text(encoding="utf-8")
engine_header = (root / "src" / "mpvengine.h").read_text(encoding="utf-8")
cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
main = (root / "src" / "main.cpp").read_text(encoding="utf-8")

def body(source: str, start: str, end: str) -> str:
    first = source.find(start)
    last = source.find(end, first + len(start))
    assert first >= 0 and last > first, f"function boundaries missing: {start}"
    return source[first:last]

assert "project(SYplayer VERSION 0.2.80 LANGUAGES CXX)" in cmake
assert 'QCoreApplication::setApplicationVersion("0.2.80");' in main

# The actual seek path remains the 0.2.79 single absolute-exact operation.
preview = body(player, "void PlayerWindow::seekPreviewMoved(int value) {",
               "void PlayerWindow::setVolumeFromSlider(int value){")
release = body(player, "void PlayerWindow::seekReleased(){",
               "void PlayerWindow::seekPreviewMoved(int value) {")
assert "mpv_.seek" not in preview
assert release.count("mpv_.seekAbsolute(target);") == 1
assert '"absolute+exact"' in release

# Bounded sampling: 100 ms interval, 80 records, restricted to the same media item.
assert "seekSyncDiagnosticTimer_.setInterval(100);" in player
assert "seekSyncDiagnosticSamplesRemaining_ = 80;" in player
assert 'QStringLiteral("seekbar_sync_sample")' in player
assert 'QStringLiteral("seek_sequence")' in player
assert "seekSyncDiagnosticPath_" in header
assert "seekDiagnosticSequence_" in header
assert "QJsonObject syncDiagnosticSnapshot() const;" in engine_header

snapshot = body(engine, "QJsonObject MpvEngine::syncDiagnosticSnapshot() const {",
                "QString MpvEngine::playbackInfo(const QString& filePath) const {")
for property_name in (
    "time-pos", "audio-pts", "avsync", "total-avsync-change",
    "vo-presentation-delay", "decoder-frame-drop-count", "frame-drop-count",
    "vo-delayed-frame-count", "hwdec-current", "hwdec-interop",
    "video-codec-name", "audio-codec-name", "current-ao", "video-sync",
):
    assert f'"{property_name}"' in snapshot, f"missing diagnostic property: {property_name}"

# Diagnostic-only snapshot must not change mpv runtime options.
assert "setProperty_(" not in snapshot

print("SYPLAYER_V0280_SEEK_SYNC_DIAGNOSTICS=PASS")
