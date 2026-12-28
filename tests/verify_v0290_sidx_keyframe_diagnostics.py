from pathlib import Path

root = Path(__file__).resolve().parents[1] / "source" / "SYplayer-0.2.77"
engine = (root / "src" / "mpvengine.cpp").read_text(encoding="utf-8")
probe = (root / "src" / "mp4timelineprobe.cpp").read_text(encoding="utf-8")
probe_header = (root / "src" / "mp4timelineprobe.h").read_text(encoding="utf-8")
cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
main = (root / "src" / "main.cpp").read_text(encoding="utf-8")
player = (root / "src" / "playerwindow.cpp").read_text(encoding="utf-8")

assert "project(SYplayer VERSION 0.2.90 LANGUAGES CXX)" in cmake
assert 'QCoreApplication::setApplicationVersion("0.2.90");' in main

# Playback behavior is unchanged: AMD D3D11, software decode and exact mouse seek.
assert 'setOption("vo", "gpu", attemptError)' in engine
assert 'setOption("gpu-context", "d3d11", attemptError)' in engine
assert 'QStringLiteral("no") : QStringLiteral("d3d11va,dxva2,auto-safe")' in engine
seek_absolute = engine[engine.index("void MpvEngine::seekAbsolute(double seconds) {"):
                       engine.index("void MpvEngine::seekAbsoluteKeyframes(double seconds) {")]
assert 'command({"seek", QString::number(target, \'f\', 3), "absolute", "exact"});' in seek_absolute
release = player[player.index("void PlayerWindow::seekReleased(){"):
                 player.index("void PlayerWindow::seekPreviewMoved(int value) {")]
assert release.count("mpv_.seekAbsolute(target);") == 1
assert "mpv_.seekAbsoluteKeyframes(target);" not in release

# Preserve current FFmpeg mfra option and add SIDX/sample sync diagnostics only.
assert 'setOption("demuxer-lavf-o", "use_mfra_for=pts", attemptError)' in engine
assert "parseSegmentIndexBox" in probe
assert 'box.type == QByteArrayLiteral("sidx")' in probe
assert 'child.type != QByteArrayLiteral("tfra")' in probe
assert "sampleFlags & 0x00010000u" in probe
assert "videoSyncPresentationTimes" in probe
assert "std::sort(syncTimes.begin(), syncTimes.end())" in probe
for field in (
    "sidxBoxCount", "sidxReferenceCount", "sidxIndirectReferenceCount",
    "videoSampleCountFirstEpoch", "videoSampleFlagsKnownCountFirstEpoch", "videoSyncSampleCountFirstEpoch",
    "maxVideoSyncGapSeconds"
):
    assert field in probe_header
for field in (
    "sidx_box_count", "sidx_reference_count", "sidx_indirect_reference_count",
    "video_sample_count_first_epoch", "video_sample_flags_known_count_first_epoch",
    "video_sync_sample_count_first_epoch", "max_video_sync_gap_first_epoch_sec"
):
    assert f'QStringLiteral("{field}")' in player

for fieldCamel in (
    "videoSampleCountFirstEpoch",
    "videoSampleFlagsKnownCountFirstEpoch",
    "videoSyncSampleCountFirstEpoch",
    "maxVideoSyncGapSeconds"
):
    assert f"mp4Timeline.{fieldCamel}" in player

# Keep WASAPI, cache, timestamp correction and original-source-only playback.
assert 'setOption("ao", "wasapi", attemptError)' in engine
assert 'setOption("cache", "yes", attemptError)' in engine
assert 'setOption("demuxer-max-bytes", "24MiB", attemptError)' in engine
assert 'setOption("demuxer-max-back-bytes", "8MiB", attemptError)' in engine
assert "result.playbackPath = sourcePath;" in player
assert "prepareFragmentedMp4PlaybackPath(" not in player

assert "Mp4TimelineProbeSidxKeyframeRegression" in cmake
assert "mp4_timeline_probe_sidx_keyframe_test.cpp" in cmake

print("SYPLAYER_V0290_SIDX_KEYFRAME_DIAGNOSTICS=PASS")
