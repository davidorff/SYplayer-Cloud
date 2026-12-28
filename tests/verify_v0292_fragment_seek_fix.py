from pathlib import Path

repo = Path(__file__).resolve().parents[1]
root = repo / "source" / "SYplayer-0.2.77"
engine = (root / "src" / "mpvengine.cpp").read_text(encoding="utf-8")
engine_header = (root / "src" / "mpvengine.h").read_text(encoding="utf-8")
player = (root / "src" / "playerwindow.cpp").read_text(encoding="utf-8")
cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
main = (root / "src" / "main.cpp").read_text(encoding="utf-8")
patcher = (repo / "scripts" / "patch_ffmpeg_seek_index.py").read_text(encoding="utf-8")
prepare = (repo / "scripts" / "prepare_mpv_seekfix_build.py").read_text(encoding="utf-8")
builder = (repo / "scripts" / "build-syplayer-shared.ps1").read_text(encoding="utf-8")

assert "project(SYplayer VERSION 0.2.92 LANGUAGES CXX)" in cmake
assert 'QCoreApplication::setApplicationVersion("0.2.92");' in main

# Preserve the existing libmpv 0.42.0 app-facing ABI and every playback setting.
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
assert 'QStringLiteral("seek_mode"), QStringLiteral("absolute+exact")' in player
assert "void seekStarted();" in engine_header
assert "MpvEngine::seekStarted" in player
assert "seek_streams_individually" not in engine
assert "linearize-timestamps" not in engine

# The only playback-engine correction is applied to the pinned FFmpeg MOV demuxer.
assert "3166f4523bb7c31e18fdcc498d41fc5c284a21ab" in patcher
assert "has_non_monotonic_index" in patcher
assert "ff_mov_index_search_timestamp" in patcher
assert "AVINDEX_DISCARD_FRAME" in patcher
assert "afd386480c27e8556e9fdef503a9ca82ab754d4f" in prepare
assert "MpvArchivePath" in builder
assert "MpvArchiveSha256" in builder

# Existing MP4 regressions remain enabled.
assert "Mp4EditListTkhdOneTickRegression" in cmake
assert "Mp4TimelineProbeSidxKeyframeRegression" in cmake
assert "mp4_timeline_probe_sidx_keyframe_test.cpp" in cmake

print("SYPLAYER_V0292_FRAGMENT_SEEK_FIX_SOURCE_CONTRACT=PASS")
