"""Focused source contracts for SYplayer 0.2.31 network deletion, autoplay and tab sizing."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
playlist = (ROOT / "src/playlistwindow.cpp").read_text(encoding="utf-8")
playlist_h = (ROOT / "src/playlistwindow.h").read_text(encoding="utf-8")
player = (ROOT / "src/playerwindow.cpp").read_text(encoding="utf-8")
cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
main = (ROOT / "src/main.cpp").read_text(encoding="utf-8")
widget = playlist[playlist.index("class PlaylistListWidget"):playlist.index("class FullAudioDevicePopupStyle")]
key_handler = widget[widget.index("void keyPressEvent"):widget.index("void dragEnterEvent")]
delete_method = playlist[playlist.index("static bool isRemoteStoragePath"):playlist.index("#ifdef Q_OS_WIN\nstatic QString normalizedExplorerPath")]
end_handler = player[player.index("void PlayerWindow::handlePlaybackEnded"):player.index("void PlayerWindow::closeCurrentMedia")]

checks = {
    "CMake and application version are 0.2.31": (
        "project(SYplayer VERSION 0.2.31 LANGUAGES CXX)" in cmake
        and 'setApplicationVersion("0.2.31")' in main
    ),
    "Shift+Delete is distinguished before ordinary Delete": (
        "e->modifiers().testFlag(Qt::ShiftModifier)" in key_handler
        and key_handler.index("Qt::ShiftModifier") < key_handler.index("emit deleteRequested()")
    ),
    "playlist Shift+Delete routes to real file deletion": (
        "deleteToTrashRequested" in widget
        and "&PlaylistListWidget::deleteToTrashRequested" in playlist
        and "&PlaylistWindow::moveSelectedItemsToTrash" in playlist
    ),
    "network drive detection handles mapped drives and UNC shares": (
        "GetVolumePathNameW" in delete_method
        and "GetDriveTypeW(volumePath) == DRIVE_REMOTE" in delete_method
        and r'nativePath.rfind(L"\\\\", 0) == 0' in delete_method
    ),
    "network file deletion is confirmed as permanent": (
        "네트워크 드라이브는 휴지통을 지원하지 않아 영구 삭제됩니다" in delete_method
        and "QMessageBox::Yes | QMessageBox::No" in delete_method
        and "confirmation.setDefaultButton(QMessageBox::Yes)" in delete_method
        and "QFile::remove(absolutePath)" in delete_method
    ),
    "active network playback is stopped before permanent deletion": (
        "pathsAboutToBePermanentlyDeleted" in playlist_h
        and "emit pathsAboutToBePermanentlyDeleted(remotePaths)" in delete_method
        and "pendingDeletedPlaybackPath_ = currentPath_" in player
        and "closeCurrentMedia();" in player[player.index("pathsAboutToBePermanentlyDeleted"):player.index("connect(playlist_, &PlaylistWindow::itemsRemoved")]
    ),
    "normal local deletion still uses the Recycle Bin": "QFile::moveToTrash(absolutePath)" in delete_method,
    "autoplay loads the next playlist item before clearing current playback": (
        "adjacentMediaPath(true, endedPath)" in end_handler
        and "loadPath(nextPath);" in end_handler
        and end_handler.index("loadPath(nextPath);") < end_handler.index("closeCurrentMedia();")
    ),
    "last item and one-item playlist close the media": (
        "No next item means the last or only playlist item" in end_handler
        and "closeCurrentMedia();" in end_handler
    ),
    "album tab total minimum width is 65px": (
        "min-width:39px" in playlist
        and "padding:5px 12px" in playlist
        and "border:1px solid #3a3a3a" in playlist
        and 39 + 12 + 12 + 1 + 1 == 65
    ),
}
for name, ok in checks.items():
    print(("PASS" if ok else "FAIL") + " | " + name)
print(f"SYPLAYER_V0230={sum(checks.values())}/{len(checks)} PASS")
if not all(checks.values()):
    raise SystemExit(1)
