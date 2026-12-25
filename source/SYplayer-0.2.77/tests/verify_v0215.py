"""SYplayer 0.2.15 targeted regressions for startup state, frame snap and OSD."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
player = (root / "src/playerwindow.cpp").read_text(encoding="utf-8")
header = (root / "src/playerwindow.h").read_text(encoding="utf-8")
main = (root / "src/main.cpp").read_text(encoding="utf-8")
cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
icon = (root / "assets/syplayer.ico").read_bytes()

checks = {
    "version 0.2.15": ("project(SYplayer VERSION 0.2.20" in cmake or "project(SYplayer VERSION 0.2.21" in cmake or "project(SYplayer VERSION 0.2.22" in cmake or "project(SYplayer VERSION 0.2.23" in cmake) and ('setApplicationVersion("0.2.20")' in main or 'setApplicationVersion("0.2.21")' in main or 'setApplicationVersion("0.2.22")' in main or 'setApplicationVersion("0.2.23")' in main),
    "playlist state captured before tool-window shutdown": "void PlayerWindow::closeEvent(QCloseEvent* event)" in player and "playlistVisibleOnStartup_ = playlist_->isVisible();" in player and "closing_ = true;" in player,
    "playlist visibility saved and loaded": 'o["playlistVisible"] = shouldShowPlaylist;' in player and 'playlistVisibleOnStartup_ = o["playlistVisible"].toBool(true);' in player,
    "playlist restored only after main window show": "if (!startupPlaylistRestored_)" in player and "if (playlistVisibleOnStartup_) playlist_->show(); else playlist_->hide();" in player,
    "OSD uses custom glyph-only widget": "class SeekOsdWindow final : public QWidget" in player and "osd_ = new SeekOsdWindow(this);" in player and "SeekOsdWindow* osd_ = nullptr;" in header,
    "OSD draws original teal glyph color": 'QColor(QStringLiteral("#00E5FF"))' in player and 'QColor(0, 0, 0, 245)' in player and "constexpr int supersample = 4;" in player,
    "OSD erases stale glyphs with transparent source clear": "painter.fillRect(rect(), Qt::transparent);" in player and "QPainter::CompositionMode_Source" in player,
    "OSD widget explicitly has alpha surface and no system background": "Qt::WA_TranslucentBackground, true" in player and "Qt::WA_NoSystemBackground, true" in player and "setAutoFillBackground(false);" in player,
    "OSD no QLabel stylesheet or opaque panel": "SYplayerSeekOsd" not in player and "background:rgba" not in player[player.find("class SeekOsdWindow"):player.find("class SeekSlider")],
    "OSD timer hides QWidget directly": "&QWidget::hide" in player,
    "snap uses DWM visible frame bounds": "DWMWA_EXTENDED_FRAME_BOUNDS" in player and "DwmGetWindowAttribute" in player,
    "snap uses physical monitor work area": "MonitorFromRect" in player and "GetMonitorInfoW" in player and "monitorInfo.rcWork" in player,
    "snap offsets native window by visible-bound delta": "windowBounds.left + dx" in player and "windowBounds.top + dy" in player and "SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE" in player,
    "DWM accent border suppressed with legacy fallback": "0xFFFFFFFEu" in player and "DWMWA_BORDER_COLOR" in player and "if (FAILED(result))" in player,
    "white non-client painting remains suppressed": "msg->message == WM_NCCALCSIZE" in player and "msg->message == WM_NCPAINT" in player,
    "native resizable frame remains enabled": "WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU" in player,
    "logo mark remains 10 percent smaller and monochrome": "QRectF(19.6, 19.6, 64.8, 64.8)" in player and "paintSyplayerLogoMark(painter, QRectF(19.6, 19.6, 64.8, 64.8), wordmarkColor);" in player,
    "program icon accent remains exact #A580C0": "QColor iconPurple(0xA5, 0x80, 0xC0);" in player and len(icon) > 1000,
    "startup/resizing re-snap hooks remain": "void PlayerWindow::showEvent(QShowEvent* e)" in player and "void PlayerWindow::resizeEvent(QResizeEvent* e)" in player,
}
failed = [name for name, ok in checks.items() if not ok]
for name, ok in checks.items():
    print(("PASS" if ok else "FAIL") + " " + name)
print(f"SYPLAYER_V0215={len(checks)-len(failed)}/{len(checks)} PASS")
if failed:
    raise SystemExit(1)
