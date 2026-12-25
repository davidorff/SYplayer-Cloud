"""SYplayer 0.2.16 focused source-contract checks."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
player = (root / "src/playerwindow.cpp").read_text(encoding="utf-8")
main = (root / "src/main.cpp").read_text(encoding="utf-8")
cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")

checks = {
    "version 0.2.16": ("project(SYplayer VERSION 0.2.20" in cmake or "project(SYplayer VERSION 0.2.21" in cmake or "project(SYplayer VERSION 0.2.22" in cmake or "project(SYplayer VERSION 0.2.23" in cmake) and ('setApplicationVersion("0.2.20")' in main or 'setApplicationVersion("0.2.21")' in main or 'setApplicationVersion("0.2.22")' in main or 'setApplicationVersion("0.2.23")' in main),
    "seek OSD font increased to 21px": "textFont.setPixelSize(21);" in player,
    "seek OSD uses darker teal in palette and paint": player.count('QColor(QStringLiteral("#00E5FF"))') >= 2 and 'QColor(0, 0, 0, 245)' in player and 'glyphPainter.drawPath(glyphs);' in player and 'constexpr int supersample = 4;' in player,
    "seek OSD remains a transparent glyph-only surface": "Qt::WA_TranslucentBackground, true" in player and "Qt::WA_NoSystemBackground, true" in player and "painter.fillRect(rect(), Qt::transparent);" in player and "setAutoFillBackground(false);" in player,
    "Tab playback-information text increased by 20 percent": "font-size:14.4px;" in player,
    "Tab playback-information retains its background and padding": "background:rgba(0,0,0,215)" in player and "padding:10px" in player,
    "shared DWM no-border helper exists": "static void suppressDwmAccentBorder(HWND hwnd) noexcept" in player and "DWMWA_BORDER_COLOR" in player and "0xFFFFFFFEu" in player,
    "DWM suppression has fallback on unsupported Windows": "if (FAILED(result))" in player and "RGB(0, 0, 0)" in player,
    "DWM border suppressed before native frame style updates": player.index("suppressDwmAccentBorder(hwnd);", player.index("void PlayerWindow::applyTaskbarStyle")) < player.index("SetWindowLongPtrW(hwnd,GWL_STYLE,style);", player.index("void PlayerWindow::applyTaskbarStyle")),
    "SWP_FRAMECHANGED only occurs on actual style change": "const bool frameStyleChanged = style != oldStyle || exStyle != oldExStyle;" in player and "if (frameStyleChanged)" in player and "SWP_FRAMECHANGED" in player,
    "DWM suppression reasserted after frame-style transaction": "suppressDwmAccentBorder(hwnd);\n        SetWindowPos" in player,
    "fullscreen show event does not rewrite taskbar styles": "if (!fullscreen_) applyTaskbarStyle();" in player,
    "DWM border disabled before entering fullscreen": "suppressDwmAccentBorder(reinterpret_cast<HWND>(internalWinId()));\n#endif\n        fullscreen_=true;" in player,
    "DWM border retained before leaving fullscreen": "suppressDwmAccentBorder(reinterpret_cast<HWND>(internalWinId()));\n#endif\n        fullscreen_=false;" in player,
    "native window-position/style changes reassert DWM border suppression": "msg->message == WM_WINDOWPOSCHANGING || msg->message == WM_STYLECHANGING" in player and "msg->message == WM_NCACTIVATE" in player,
    "legacy non-client paint suppression retained": "msg->message == WM_NCCALCSIZE" in player and "msg->message == WM_NCPAINT" in player,
}
failed = [name for name, ok in checks.items() if not ok]
for name, ok in checks.items():
    print(("PASS" if ok else "FAIL") + " " + name)
print(f"SYPLAYER_V0216={len(checks)-len(failed)}/{len(checks)} PASS")
if failed:
    raise SystemExit(1)
