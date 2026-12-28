#!/usr/bin/env python3
"""Source-contract checks for SYplayer 0.2.85 AMD Vulkan renderer/software decode isolation."""
from pathlib import Path
import sys

root = Path(sys.argv[1])
engine = (root / "src" / "mpvengine.cpp").read_text(encoding="utf-8")
cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
main = (root / "src" / "main.cpp").read_text(encoding="utf-8")
player = (root / "src" / "playerwindow.cpp").read_text(encoding="utf-8")

assert "project(SYplayer VERSION 0.2.85 LANGUAGES CXX)" in cmake
assert 'QCoreApplication::setApplicationVersion("0.2.85");' in main
assert "dxgi" in cmake.lower()
assert "bool isPrimaryDisplayAmdAdapter()" in engine
assert "CreateDXGIFactory1" in engine
assert "adapterDescription.VendorId == 0x1002" in engine
assert "MONITORINFOF_PRIMARY" in engine
assert "DXGI_ADAPTER_FLAG_SOFTWARE" in engine

# Keep the Vulkan renderer but disable hardware decoding for AMD.
assert 'setOption("vo", "gpu-next", attemptError)' in engine
assert 'setOption("gpu-api", "vulkan", attemptError)' in engine
assert 'setOption("gpu-context", "winvk", attemptError)' in engine
assert 'setOption("hwdec", forceSoftwareDecode' in engine
assert 'QStringLiteral("no") : QStringLiteral("vulkan")' in engine
assert "initializeProfile(true, true, &vulkanError)" in engine

# Both AMD primary paths use software decode; non-AMD retains HW decode.
assert "initializeProfile(false, true, &fallbackError)" in engine
assert 'QStringLiteral("no") : QStringLiteral("d3d11va,dxva2,auto-safe")' in engine
assert "initializeProfile(false, false, &standardError)" in engine
assert '{"current-vo", "video_output_driver", MPV_FORMAT_STRING}' in engine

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

assert 'setOption("ao", "wasapi", attemptError)' in engine
assert 'setOption("cache", "yes", attemptError)' in engine
assert 'setOption("demuxer-max-bytes", "24MiB", attemptError)' in engine
assert 'setOption("demuxer-max-back-bytes", "8MiB", attemptError)' in engine

print("SYPLAYER_V0285_AMD_VULKAN_RENDER_SOFTWARE_DECODE_ISOLATION=PASS")
