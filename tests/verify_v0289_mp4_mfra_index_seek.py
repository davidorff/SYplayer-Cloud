from pathlib import Path

root = Path(__file__).resolve().parents[1] / "source" / "SYplayer-0.2.77"
engine = (root / "src" / "mpvengine.cpp").read_text(encoding="utf-8")
probe = (root / "src" / "mp4timelineprobe.cpp").read_text(encoding="utf-8")
probe_header = (root / "src" / "mp4timelineprobe.h").read_text(encoding="utf-8")
cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
main = (root / "src" / "main.cpp").read_text(encoding="utf-8")
player = (root / "src" / "playerwindow.cpp").read_text(encoding="utf-8")

assert "project(SYplayer VERSION 0.2.89 LANGUAGES CXX)" in cmake
assert 'QCoreApplication::setApplicationVersion("0.2.89");' in main

# AMD D3D11 rendering and software decoding are preserved.
assert 'setOption("vo", "gpu", attemptError)' in engine
assert 'setOption("gpu-context", "d3d11", attemptError)' in engine
assert 'QStringLiteral("no") : QStringLiteral("d3d11va,dxva2,auto-safe")' in engine

# Apply the FFmpeg MOV random-access index hint only to MP4/M4V/MOV containers.
assert 'QStringLiteral("demuxer-lavf-o=use_mfra_for=pts")' in engine
assert 'suffix.compare(QStringLiteral("mp4"), Qt::CaseInsensitive)' in engine
assert 'suffix.compare(QStringLiteral("m4v"), Qt::CaseInsensitive)' in engine
assert 'suffix.compare(QStringLiteral("mov"), Qt::CaseInsensitive)' in engine

# Probe read-only container metadata, including mfra/tfra presence and counts.
assert "int fragmentCount = 0;" in probe_header
assert "bool mfraPresent = false;" in probe_header
assert "int tfraTrackCount = 0;" in probe_header
assert "int tfraEntryCount = 0;" in probe_header
assert 'box.type == QByteArrayLiteral("mfra")' in probe
assert 'child.type != QByteArrayLiteral("tfra")' in probe
assert "parseMovieRandomAccessBox" in probe
assert 'QStringLiteral("fragmented_mp4_index_probe")' in player
assert 'QStringLiteral("tfra_entry_count")' in player

def body(source: str, start: str, end: str) -> str:
    a = source.index(start)
    b = source.index(end, a + len(start))
    return source[a:b]

seek_absolute = body(engine, "void MpvEngine::seekAbsolute(double seconds) {",
                     "void MpvEngine::seekAbsoluteKeyframes(double seconds) {")
assert 'command({"seek", QString::number(target, \'f\', 3), "absolute", "exact"});' in seek_absolute
release = body(player, "void PlayerWindow::seekReleased(){",
               "void PlayerWindow::seekPreviewMoved(int value) {")
assert release.count("mpv_.seekAbsolute(target);") == 1
assert "mpv_.seekAbsoluteKeyframes(target);" not in release

# Preserve sync, decoder, cache and original-file playback policies.
assert 'setOption("ao", "wasapi", attemptError)' in engine
assert 'setOption("cache", "yes", attemptError)' in engine
assert 'setOption("demuxer-max-bytes", "24MiB", attemptError)' in engine
assert 'setOption("demuxer-max-back-bytes", "8MiB", attemptError)' in engine
assert "result.playbackPath = sourcePath;" in player
assert "prepareFragmentedMp4PlaybackPath(" not in player

print("SYPLAYER_V0289_MP4_MFRA_INDEX_SEEK=PASS")
