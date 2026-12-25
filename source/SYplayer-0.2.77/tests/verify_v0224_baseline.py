"""SYplayer 0.2.24 playlist density, time label and Recycle Bin hotkey contracts."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
playlist = (root / "src" / "playlistwindow.cpp").read_text(encoding="utf-8")
playlist_h = (root / "src" / "playlistwindow.h").read_text(encoding="utf-8")
player = (root / "src" / "playerwindow.cpp").read_text(encoding="utf-8")
cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
main = (root / "src" / "main.cpp").read_text(encoding="utf-8")
checks = {
    "project and application version 0.2.31": "project(SYplayer VERSION 0.2.31 LANGUAGES CXX)" in cmake and 'setApplicationVersion("0.2.31")' in main,
    "playlist horizontal scrollbar always hidden": "setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff)" in playlist,
    "long filenames are elided instead of forcing horizontal scrolling": "setTextElideMode(Qt::ElideRight)" in playlist,
    "playlist viewport row padding reduced to 1px": "QListWidget::item { color:#cfcfcf; padding:1px 6px;" in playlist and "QListWidget::item { padding:5px 6px;" not in playlist,
    "playback time text increased from 11px to 13px": 'timeLabel_->setStyleSheet("color:#eeeeee;font-size:13px;")' in player,
    "time label width scaled with larger font": "timeLabel_->setMinimumWidth(180)" in player,
    "Shift+Delete registered as an application shortcut": 'QKeySequence(QStringLiteral("Shift+Delete"))' in player and 'add("deleteToTrash"' in player,
    "playlist-active shortcut targets selected entries": "playlist_->moveSelectedItemsToTrash();" in player,
    "player-active shortcut targets current loaded file": "playerActive && loaded_ && !currentPath_.isEmpty()" in player and "playlist_->movePathToTrash(currentPath_)" in player,
    "native Windows key dispatch recognizes Delete": "case VK_DELETE: key = Qt::Key_Delete; break;" in player,
    "trash action calls QFile::moveToTrash": "QFile::moveToTrash(absolutePath)" in playlist,
    "failed file deletion does not remove playlist item": "if (moved.isEmpty())" in playlist and "if (!deleted) {" in playlist and "++failed;" in playlist,
    "playlist exposes separate selected and current-path trash operations": "void moveSelectedItemsToTrash();" in playlist_h and "void movePathToTrash(const QString& path);" in playlist_h,
    "existing 2px player inset stays intact": "outer->setContentsMargins(2,2,2,2); outer->setSpacing(0);" in player,
}
for name, ok in checks.items():
    print(("PASS" if ok else "FAIL") + " | " + name)
print(f"SYPLAYER_V0224_BASELINE={sum(checks.values())}/{len(checks)} PASS")
if not all(checks.values()):
    raise SystemExit(1)
