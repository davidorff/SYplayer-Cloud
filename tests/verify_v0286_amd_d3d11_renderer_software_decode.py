from pathlib import Path

root = Path(__file__).resolve().parents[1] / "source" / "SYplayer-0.2.77"
engine = (root / "src" / "mpvengine.cpp").read_text(encoding="utf-8")
cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
main = (root / "src" / "main.cpp").read_text(encoding="utf-8")
player = (root / "src" / "playerwindow.cpp").read_text(encoding="utf-8")

assert "project(SYplayer VERSION 0.2.86 LANGUAGES CXX)" in cmake
assert 'QCoreApplication::setApplicationVersion("0.2.86");' in main
assert "bool isPrimaryDisplayAmdAdapter()" in engine
assert "CreateDXGIFactory1" in engine
assert "adapterDescription.VendorId == 0x1002" in engine
assert "MONITORINFOF_PRIMARY" in engine
assert "DXGI_ADAPTER_FLAG_SOFTWARE" in engine

# All profiles now use the established D3D11 video output.
assert 'setOption("vo", "gpu", attemptError)' in engine
assert 'setOption("gpu-context", "d3d11", attemptError)' in engine
assert 'setOption("gpu-api", "vulkan", attemptError)' not in engine
assert 'setOption("vo", "gpu-next", attemptError)' not in engine
assert "bool forceSoftwareDecode, QString* attemptError" in engine
assert 'setOption("hwdec", forceSoftwareDecode' in engine
assert 'QStringLiteral("no") : QStringLiteral("d3d11va,dxva2,auto-safe")' in engine

# AMD primary displays must use D3D11 plus software decode directly.
amd_start = engine.index("if (amdPrimaryDisplay) {")
amd_end = engine.index("} else {", amd_start)
amd_block = engine[amd_start:amd_end]
assert "initializeProfile(true, &amdError)" in amd_block
assert "initializeProfile(false, true" not in amd_block
assert "D3D11 renderer + software decode (hwdec=no)" in amd_block

# Non-AMD path retains the original D3D11VA/DXVA2 hardware decoder profile.
assert "initializeProfile(false, &standardError)" in engine
assert "D3D11 rendering + D3D11VA/DXVA2 decode" in engine

def body(source: str, start: str, end: str) -> str:
    a = source.index(start)
    b = source.index(end, a + len(start))
    return source[a:b]

preview = body(player, "void PlayerWindow::seekPreviewMoved(int value) {",
               "void PlayerWindow::setVolumeFromSlider(int value){")
release = body(player, "void PlayerWindow::seekReleased(){",
               "void PlayerWindow::seekPreviewMoved(int value) {")
assert "mpv_.seek" not in preview
assert release.count("mpv_.seekAbsolute(target);") == 1
assert '"absolute+exact"' in release

# Keep audio, cache and seek-adjacent playback policies unchanged.
assert 'setOption("ao", "wasapi", attemptError)' in engine
assert 'setOption("cache", "yes", attemptError)' in engine
assert 'setOption("demuxer-max-bytes", "24MiB", attemptError)' in engine
assert 'setOption("demuxer-max-back-bytes", "8MiB", attemptError)' in engine

print("SYPLAYER_V0286_AMD_D3D11_RENDERER_SOFTWARE_DECODE=PASS")
