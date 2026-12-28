#!/usr/bin/env python3
"""Source-contract checks for SYplayer 0.2.84 AMD Vulkan Video seek route."""
from pathlib import Path
import sys

root = Path(sys.argv[1])
engine = (root / "src" / "mpvengine.cpp").read_text(encoding="utf-8")
cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
main = (root / "src" / "main.cpp").read_text(encoding="utf-8")
player = (root / "src" / "playerwindow.cpp").read_text(encoding="utf-8")

assert "project(SYplayer VERSION 0.2.84 LANGUAGES CXX)" in cmake
assert 'QCoreApplication::setApplicationVersion("0.2.84");' in main
assert "dxgi" in cmake.lower()

# AMD is selected only when the DXGI adapter driving the primary monitor is AMD.
assert "bool isPrimaryDisplayAmdAdapter()" in engine
assert "CreateDXGIFactory1" in engine
assert "adapterDescription.VendorId == 0x1002" in engine
assert "MONITORINFOF_PRIMARY" in engine
assert "DXGI_ADAPTER_FLAG_SOFTWARE" in engine

# AMD first tries the documented Windows Vulkan Video configuration.
assert 'setOption("vo", "gpu-next", attemptError)' in engine
assert 'setOption("gpu-api", "vulkan", attemptError)' in engine
assert 'setOption("gpu-context", "winvk", attemptError)' in engine
assert 'setOption("hwdec", "vulkan", attemptError)' in engine

# If Vulkan rendering cannot initialize, AMD falls back to D3D11 presentation
# with hardware decode disabled, never back to the problematic D3D11VA path.
assert "initializeProfile(false, true, &fallbackError)" in engine
assert 'setOption("hwdec", forceSoftwareDecode' in engine
assert 'QStringLiteral("no") : QStringLiteral("d3d11va,dxva2,auto-safe")' in engine

# Non-AMD devices retain the existing D3D11VA/DXVA2 path.
assert "initializeProfile(false, false, &standardError)" in engine
assert 'video_output_driver' in engine
assert '{"current-vo", "video_output_driver", MPV_FORMAT_STRING}' in engine

# Do not change seek semantics: preview is display-only, release commits one exact seek.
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

# Do not change existing audio, cache, or media-file behavior.
assert 'setOption("ao", "wasapi", attemptError)' in engine
assert 'setOption("cache", "yes", attemptError)' in engine
assert 'setOption("demuxer-max-bytes", "24MiB", attemptError)' in engine
assert 'setOption("demuxer-max-back-bytes", "8MiB", attemptError)' in engine

print("SYPLAYER_V0284_AMD_H264_VULKAN_SEEK_ROUTE=PASS")
