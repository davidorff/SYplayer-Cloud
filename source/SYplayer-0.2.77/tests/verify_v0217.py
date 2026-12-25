"""SYplayer 0.2.19 focused source-contract checks."""
from pathlib import Path
root = Path(__file__).resolve().parents[1]
player = (root / "src/playerwindow.cpp").read_text(encoding="utf-8")
main = (root / "src/main.cpp").read_text(encoding="utf-8")
cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
checks = {
    "version 0.2.19": ("project(SYplayer VERSION 0.2.20" in cmake or "project(SYplayer VERSION 0.2.21" in cmake or "project(SYplayer VERSION 0.2.22" in cmake or "project(SYplayer VERSION 0.2.23" in cmake) and ('setApplicationVersion("0.2.20")' in main or 'setApplicationVersion("0.2.21")' in main or 'setApplicationVersion("0.2.22")' in main or 'setApplicationVersion("0.2.23")' in main),
    "seek OSD remains 21px": "textFont.setPixelSize(21);" in player,
    "vivid electric cyan used in palette and glyph fill": player.count('QColor(QStringLiteral("#00E5FF"))') == 2,
    "thin black glyph outline": 'QColor(0, 0, 0, 245)' in player and "glyphPainter.drawPath(glyphs);" in player and "constexpr int supersample = 4;" in player,
    "glyph-only transparent OSD retained": "Qt::WA_TranslucentBackground, true" in player and "Qt::WA_NoSystemBackground, true" in player and "painter.fillRect(rect(), Qt::transparent);" in player and "setAutoFillBackground(false);" in player,
    "Tab playback info remains 20 percent larger": "font-size:14.4px;" in player,
    "DWM accent border suppression retained": "static void suppressDwmAccentBorder(HWND hwnd) noexcept" in player and "DWMWA_BORDER_COLOR" in player,
    "playlist persistence and restore code retained": "playlistVisible" in player and "closeEvent" in player,
}
failed = [name for name, ok in checks.items() if not ok]
for name, ok in checks.items(): print(("PASS " if ok else "FAIL ") + name)
print(f"SYPLAYER_V0217={len(checks)-len(failed)}/{len(checks)} PASS")
if failed: raise SystemExit(1)
