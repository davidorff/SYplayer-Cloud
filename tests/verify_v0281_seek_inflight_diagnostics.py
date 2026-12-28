#!/usr/bin/env python3
"""Source contracts for SYplayer 0.2.81 seek-in-flight diagnostics."""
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

assert "project(SYplayer VERSION 0.2.81 LANGUAGES CXX)" in cmake
assert 'QCoreApplication::setApplicationVersion("0.2.81");' in main

# Preserve the exact same single seek operation from 0.2.79/0.2.80.
preview = body(player, "void PlayerWindow::seekPreviewMoved(int value) {",
               "void PlayerWindow::setVolumeFromSlider(int value){")
release = body(player, "void PlayerWindow::seekReleased(){",
               "void PlayerWindow::seekPreviewMoved(int value) {")
assert "mpv_.seek" not in preview
assert release.count("mpv_.seekAbsolute(target);") == 1
assert '"absolute+exact"' in release

# Sampling starts before seek dispatch and is bounded to 10 seconds.
assert "seekSyncDiagnosticSamplesRemaining_ = 100;" in release
assert "seekSyncDiagnosticTimer_.start();" in release
assert "seekCommandClock.start();" in release
assert 'QStringLiteral("seekbar_command_return")' in release
assert 'QStringLiteral("waiting_for_playback_restart")' in player
assert 'QStringLiteral("after_playback_restart")' in player
assert "seekSyncDiagnosticRestartSeen_" in header

# Use supported mpv track and demux/cache properties, not the old invalid video codec name.
for prop in (
    "current-tracks/video/codec", "current-tracks/video/decoder",
    "current-tracks/video/format-name", "seeking", "paused-for-cache",
    "demuxer-cache-duration", "demuxer-cache-time", "stream-pos",
    "audio-pts", "avsync", "vo-presentation-delay",
):
    assert f'"{prop}"' in engine, f"missing MPV diagnostic property: {prop}"

# Check the snapshot specifically; legacy playback-info code still references its older display field.
snapshot = body(engine, "QJsonObject MpvEngine::syncDiagnosticSnapshot() const {",
                "QString MpvEngine::playbackInfo(const QString& filePath) const {")
assert '"video-codec-name"' not in snapshot

# No MPV option mutation was added by this diagnostic-only update.
assert "setProperty_(" not in snapshot

print("SYPLAYER_V0281_SEEK_INFLIGHT_DIAGNOSTICS=PASS")
