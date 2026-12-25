"""SYplayer 0.2.13 visual/window-state regression contract checks."""
from pathlib import Path
root = Path(__file__).resolve().parents[1]
player = (root / "src/playerwindow.cpp").read_text(encoding="utf-8")
header = (root / "src/playerwindow.h").read_text(encoding="utf-8")
main = (root / "src/main.cpp").read_text(encoding="utf-8")
cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
checks = {
    "version 0.2.14 baseline contract remains": ("project(SYplayer VERSION 0.2.20" in cmake or "project(SYplayer VERSION 0.2.21" in cmake or "project(SYplayer VERSION 0.2.22" in cmake or "project(SYplayer VERSION 0.2.23" in cmake) and ('setApplicationVersion("0.2.20")' in main or 'setApplicationVersion("0.2.21")' in main or 'setApplicationVersion("0.2.22")' in main or 'setApplicationVersion("0.2.23")' in main),
    "logo tagline removed": "SIMPLE" not in player and "YOUR PLAYER" not in player,
    "wordmark typography retained": 'QFont wordmark(QStringLiteral("Segoe UI"), 35, QFont::DemiBold)' in player,
    "emblem reduced another 10 percent": "QRectF(19.6, 19.6, 64.8, 64.8)" in player,
    "runtime icon uses exact #A580C0 accent": "QColor iconPurple(0xA5, 0x80, 0xC0)" in player,
    "wordmark uses subdued neutral tone": "const QColor wordmarkColor(68, 68, 72)" in player,
    "runtime application icon set": "setWindowIcon(syplayerIcon)" in player and "qApp->setWindowIcon(syplayerIcon)" in player,
    "native EXE icon resource included": "SYplayer.rc" in cmake and (root / "assets/syplayer.ico").exists(),
    "OSD text color restored with transparent glyph-only paint": 'QColor(QStringLiteral("#00E5FF"))' in player and 'QColor(0, 0, 0, 245)' in player and "Qt::WA_TranslucentBackground, true" in player and "constexpr int supersample = 4;" in player,
    "OSD position moved upward": "videoGlobalOrigin+QPoint(18,10)" in player,
    "black resize gutter reserved around client area": ("setContentsMargins(10,10,10,10)" in player or "setContentsMargins(2,2,2,2)" in player) and "background-color: #000000" in player,
    "DWM border suppressed with legacy fallback": "DWMWA_BORDER_COLOR" in player and "0xFFFFFFFEu" in player and "RGB(0, 0, 0)" in player,
    "snapping uses DWM visible frame bounds and physical work area": "DWMWA_EXTENDED_FRAME_BOUNDS" in player and "MonitorFromRect" in player and "monitorInfo.rcWork" in player,
    "playlist activation raises playlist": "raisePlaylistForActivation" in player and "SetWindowPos(list, HWND_TOP" in player,
    "active playlist is not pushed behind player": "QApplication::activeWindow() == playlist_" in player,
    "rapid taskbar transitions coalesced": "scheduleMinimizeStateSync" in player and "minimizeTransitionSerial_" in header,
}
failed = [name for name, ok in checks.items() if not ok]
for name, ok in checks.items():
    print(("PASS" if ok else "FAIL") + " - " + name)
if failed:
    raise SystemExit(f"{len(failed)} of {len(checks)} SYplayer 0.2.13 checks failed")
print(f"All {len(checks)} SYplayer 0.2.13 source-contract checks passed.")
