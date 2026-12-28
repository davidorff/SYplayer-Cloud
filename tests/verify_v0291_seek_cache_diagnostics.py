from pathlib import Path

root = Path(__file__).resolve().parents[1] / "source" / "SYplayer-0.2.77"
engine = (root / "src" / "mpvengine.cpp").read_text(encoding="utf-8")
engine_header = (root / "src" / "mpvengine.h").read_text(encoding="utf-8")
player = (root / "src" / "playerwindow.cpp").read_text(encoding="utf-8")
cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
main = (root / "src" / "main.cpp").read_text(encoding="utf-8")

assert "project(SYplayer VERSION 0.2.91 LANGUAGES CXX)" in cmake
assert 'QCoreApplication::setApplicationVersion("0.2.91");' in main

# Strict scope: keep the same libmpv build, renderer, decoder, audio, cache and seek command.
assert "MPV_CLIENT_API_VERSION == MPV_MAKE_VERSION(2, 6)" in engine
assert 'setOption("vo", "gpu", attemptError)' in engine
assert 'setOption("gpu-context", "d3d11", attemptError)' in engine
assert 'QStringLiteral("no") : QStringLiteral("d3d11va,dxva2,auto-safe")' in engine
assert 'setOption("ao", "wasapi", attemptError)' in engine
assert 'setOption("cache", "yes", attemptError)' in engine
assert 'setOption("demuxer-max-bytes", "24MiB", attemptError)' in engine
assert 'setOption("demuxer-max-back-bytes", "8MiB", attemptError)' in engine
assert 'setOption("demuxer-lavf-o", "use_mfra_for=pts", attemptError)' in engine
seek_absolute = engine[engine.index("void MpvEngine::seekAbsolute(double seconds) {"):
                       engine.index("void MpvEngine::seekAbsoluteKeyframes(double seconds) {")]
assert 'command({"seek", QString::number(target, \'f\', 3), "absolute", "exact"});' in seek_absolute

# Do not activate timestamp linearization or any alternate seek strategy.
assert "linearize-timestamps" not in engine
assert "seek_streams_individually" not in engine
assert "absolute+keyframes" not in seek_absolute

# Read-only observations: actual seekable cache ranges and estimated frame progress.
for required in (
    '"demuxer-cache-state", "demuxer_cache_state", MPV_FORMAT_NODE',
    '"estimated-frame-number", "estimated_frame_number", MPV_FORMAT_INT64',
    '"current-demuxer", "demuxer_name", MPV_FORMAT_STRING',
    '"stream-end", "stream_end_bytes", MPV_FORMAT_INT64',
    "MPV_FORMAT_NODE_MAP", "MPV_FORMAT_NODE_ARRAY",
    "MPV_EVENT_SEEK", "emit seekStarted();"
):
    assert required in engine, required
assert "void seekStarted();" in engine_header
assert "MpvEngine::seekStarted" in player
assert 'QStringLiteral("seekbar_demuxer_seek_started")' in player
assert 'QStringLiteral("demuxer_cache_state")' in engine
assert 'QStringLiteral("estimated_frame_number")' in engine

# Existing mouse seeking remains exact and the prior MP4 regressions remain enabled.
assert 'QStringLiteral("seek_mode"), QStringLiteral("absolute+exact")' in player
assert "Mp4EditListTkhdOneTickRegression" in cmake
assert "Mp4TimelineProbeSidxKeyframeRegression" in cmake
assert "mp4_timeline_probe_sidx_keyframe_test.cpp" in cmake

print("SYPLAYER_V0291_SEEK_CACHE_DIAGNOSTICS=PASS")
