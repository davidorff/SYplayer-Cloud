from pathlib import Path

root = Path(__file__).resolve().parents[1] / "source" / "SYplayer-0.2.77"
engine = (root / "src" / "mpvengine.cpp").read_text(encoding="utf-8")
cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
main = (root / "src" / "main.cpp").read_text(encoding="utf-8")
player = (root / "src" / "playerwindow.cpp").read_text(encoding="utf-8")

assert "project(SYplayer VERSION 0.2.88 LANGUAGES CXX)" in cmake
assert 'QCoreApplication::setApplicationVersion("0.2.88");' in main

# Retain the AMD D3D11 rendering + software-decoding profile from 0.2.86/0.2.87.
assert "bool isPrimaryDisplayAmdAdapter()" in engine
assert "CreateDXGIFactory1" in engine
assert "adapterDescription.VendorId == 0x1002" in engine
assert "MONITORINFOF_PRIMARY" in engine
assert "DXGI_ADAPTER_FLAG_SOFTWARE" in engine
assert 'setOption("vo", "gpu", attemptError)' in engine
assert 'setOption("gpu-context", "d3d11", attemptError)' in engine
assert 'setOption("gpu-api", "vulkan", attemptError)' not in engine
assert 'setOption("vo", "gpu-next", attemptError)' not in engine
assert 'QStringLiteral("no") : QStringLiteral("d3d11va,dxva2,auto-safe")' in engine

def body(source: str, start: str, end: str) -> str:
    a = source.index(start)
    b = source.index(end, a + len(start))
    return source[a:b]

seek_absolute = body(engine, "void MpvEngine::seekAbsolute(double seconds) {",
                     "void MpvEngine::seekAbsoluteKeyframes(double seconds) {")
assert "if (!timestampModeResolved_) return;" in seek_absolute
assert "timestampOffsetSeconds_" in seek_absolute
assert 'command({"seek", QString::number(target, \'f\', 3), "absolute", "exact"});' in seek_absolute

preview = body(player, "void PlayerWindow::seekPreviewMoved(int value) {",
               "void PlayerWindow::setVolumeFromSlider(int value){")
release = body(player, "void PlayerWindow::seekReleased(){",
               "void PlayerWindow::seekPreviewMoved(int value) {")
assert "mpv_.seek" not in preview
assert release.count("mpv_.seekAbsolute(target);") == 1
assert "mpv_.seekAbsoluteKeyframes(target);" not in release
assert 'QStringLiteral("seek_mode"), QStringLiteral("absolute+exact")' in release
assert 'QStringLiteral("absolute+keyframes")' not in release

# Preserve audio, cache and other playback policies.
assert 'setOption("ao", "wasapi", attemptError)' in engine
assert 'setOption("cache", "yes", attemptError)' in engine
assert 'setOption("demuxer-max-bytes", "24MiB", attemptError)' in engine
assert 'setOption("demuxer-max-back-bytes", "8MiB", attemptError)' in engine

print("SYPLAYER_V0288_EXACT_MOUSE_SEEK_RECOVERY=PASS")
