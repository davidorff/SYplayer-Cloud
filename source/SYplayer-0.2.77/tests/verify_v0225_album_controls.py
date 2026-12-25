"""Focused source contracts for the SYplayer 0.2.31 album/audio UI fixes."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
playlist = (ROOT / "src/playlistwindow.cpp").read_text(encoding="utf-8")
player = (ROOT / "src/playerwindow.cpp").read_text(encoding="utf-8")
playlist_header = (ROOT / "src/playlistwindow.h").read_text(encoding="utf-8")
cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
main = (ROOT / "src/main.cpp").read_text(encoding="utf-8")

key_filter = player[player.index("bool PlayerWindow::eventFilter"):player.index("void PlayerWindow::keyPressEvent")]
checks = {
    "application version is 0.2.31": "project(SYplayer VERSION 0.2.31 LANGUAGES CXX)" in cmake and 'setApplicationVersion("0.2.31")' in main,
    "playlist PageUp/PageDown ShortcutOverride is accepted before app shortcuts": "QEvent::ShortcutOverride" in key_filter and "keyEvent->accept();" in key_filter,
    "playlist PageUp/PageDown keypress scrolls only the active album and is consumed": "playlist_->scrollCurrentPage(keyEvent->key() == Qt::Key_PageDown);" in key_filter and "keyEvent->accept();" in key_filter and "return true;" in key_filter,
    "playlist exposes an explicit active-page scroll helper": "void scrollCurrentPage(bool down);" in playlist_header and "void PlaylistWindow::scrollCurrentPage(bool down)" in playlist,
    "playlist key ownership is detected through focus ancestry": "current == playlist_" in key_filter,
    "album row vertical padding is reduced to 1px": "QListWidget::item { color:#cfcfcf; padding:1px 6px;" in playlist,
    "album file/folder icons are scaled to the rounded 14px target": "list->setIconSize(QSize(14, 14));" in playlist,
    "audio popup shows all current output devices": "setMaxVisibleItems(qMax(1, audioDeviceBox_->count()))" in playlist,
    "audio popup has no frame or line width": "setFrameShape(QFrame::NoFrame)" in playlist and "setLineWidth(0)" in playlist and "setMidLineWidth(0)" in playlist,
    "audio popup removes borders and outline from view and container": 'QAbstractItemView { background:#303030; border:0px; outline:0px; }' in playlist and 'QFrame { background:#303030; border:0px; }' in playlist,
}
for name, ok in checks.items():
    print(("PASS" if ok else "FAIL") + " | " + name)
print(f"SYPLAYER_V0226_ALBUM_CONTROLS={sum(checks.values())}/{len(checks)} PASS")
if not all(checks.values()):
    raise SystemExit(1)
