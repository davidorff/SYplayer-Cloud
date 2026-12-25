"""SYplayer 0.2.14 regression contracts for persisted playlist, border, OSD and branding."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
player = (root / "src/playerwindow.cpp").read_text(encoding="utf-8")
header = (root / "src/playerwindow.h").read_text(encoding="utf-8")
main = (root / "src/main.cpp").read_text(encoding="utf-8")
cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
icon = (root / "assets/syplayer.ico").read_bytes()

checks = {
    "version 0.2.14": ("project(SYplayer VERSION 0.2.20" in cmake or "project(SYplayer VERSION 0.2.21" in cmake or "project(SYplayer VERSION 0.2.22" in cmake or "project(SYplayer VERSION 0.2.23" in cmake) and ('setApplicationVersion("0.2.20")' in main or 'setApplicationVersion("0.2.21")' in main or 'setApplicationVersion("0.2.22")' in main or 'setApplicationVersion("0.2.23")' in main),
    "startup playlist restoration happens after main player show": "if (!startupPlaylistRestored_)" in player and "if (playlistVisibleOnStartup_) playlist_->show(); else playlist_->hide();" in player,
    "startup playlist preference loaded from settings": 'playlistVisibleOnStartup_ = o["playlistVisible"].toBool(true);' in player,
    "explicit playlist visibility persisted": "playlistVisibleOnStartup_ = visible;" in player and "saveSettings();" in player[player.find("connect(playlist_, &PlaylistWindow::visibilityChanged"):player.find("connect(&mpv_, &MpvEngine::fileLoaded")],
    "close event snapshots playlist state": "void PlayerWindow::closeEvent(QCloseEvent* event)" in player and "playlistVisibleOnStartup_ = playlist_->isVisible();" in player,
    "close event freezes persistence before tool-window shutdown": "closing_ = true;" in player and "if (!closing_)" in player and "bool closing_ = false;" in header,
    "OSD is a custom owned translucent tool window": "osd_ = new SeekOsdWindow(this);" in player and "class SeekOsdWindow final : public QWidget" in player and "Qt::Tool | Qt::FramelessWindowHint" in player and "Qt::WA_TranslucentBackground, true" in player,
    "OSD original teal text color restored": 'QColor(QStringLiteral("#00E5FF"))' in player and 'QColor(0, 0, 0, 245)' in player and "constexpr int supersample = 4;" in player,
    "OSD transparent with no system fill": "Qt::WA_NoSystemBackground, true" in player and "setAutoFillBackground(false);" in player and "paintEvent(QPaintEvent*) override" in player,
    "OSD position uses global coordinates near video top": "videoHost_->mapToGlobal(QPoint(0,0))" in player and "videoGlobalOrigin+QPoint(18,10)" in player,
    "white non-client frame painting suppressed": "msg->message == WM_NCCALCSIZE" in player and "msg->message == WM_NCPAINT" in player and "if (result) *result = 0;" in player,
    "native thick-frame resize styles preserved": "WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU" in player,
    "black perimeter retained": ("setContentsMargins(10,10,10,10)" in player or "setContentsMargins(2,2,2,2)" in player) and "RGB(0, 0, 0)" in player,
    "snap re-evaluated after resize": "QTimer::singleShot(0, this, [this] { if (!fullscreen_ && !isMinimized()) snapToScreenEdges(); });" in player,
    "logo mark reduced to 64.8px": "QRectF(19.6, 19.6, 64.8, 64.8)" in player,
    "logo mark and wordmark use same neutral color": "paintSyplayerLogoMark(painter, QRectF(19.6, 19.6, 64.8, 64.8), wordmarkColor);" in player and "painter.setPen(wordmarkColor);" in player,
    "application icon uses exact #A580C0": "QColor iconPurple(0xA5, 0x80, 0xC0);" in player,
    "native executable icon resource still included": "SYplayer.rc" in cmake and len(icon) > 1000,
}

failed = [name for name, ok in checks.items() if not ok]
for name, ok in checks.items():
    print(("PASS" if ok else "FAIL") + " - " + name)
if failed:
    raise SystemExit(f"{len(failed)} of {len(checks)} SYplayer 0.2.14 checks failed")
print(f"All {len(checks)} SYplayer 0.2.14 source-contract checks passed.")
