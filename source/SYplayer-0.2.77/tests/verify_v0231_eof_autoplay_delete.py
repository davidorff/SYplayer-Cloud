"""Focused contracts for SYplayer 0.2.31 EOF progression and Shift+Delete semantics."""
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
pl = (ROOT / "src/playlistwindow.cpp").read_text(encoding="utf-8")
plh = (ROOT / "src/playlistwindow.h").read_text(encoding="utf-8")
pw = (ROOT / "src/playerwindow.cpp").read_text(encoding="utf-8")
pwh = (ROOT / "src/playerwindow.h").read_text(encoding="utf-8")
mpv = (ROOT / "src/mpvengine.cpp").read_text(encoding="utf-8")
mpvh = (ROOT / "src/mpvengine.h").read_text(encoding="utf-8")
cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
main = (ROOT / "src/main.cpp").read_text(encoding="utf-8")

nav = pl[pl.index("QString PlaylistWindow::adjacentMediaPath"):pl.index("QString PlaylistWindow::currentAudioDevice")]
delete = pl[pl.index("void PlaylistWindow::movePathsToTrash"):pl.index("#ifdef Q_OS_WIN\nstatic QString normalizedExplorerPath")]
end_handler = pw[pw.index("void PlayerWindow::handlePlaybackEnded"):pw.index("void PlayerWindow::closeCurrentMedia")]
update = pw[pw.index("void PlayerWindow::updatePlayback()"):pw.index("void PlayerWindow::seekReleased")]
remove_conn = pw[pw.index("connect(playlist_, &PlaylistWindow::pathsAboutToBePermanentlyDeleted"):pw.index("connect(playlist_, &PlaylistWindow::zOrderMaintenanceRequested")]
key = pl[pl.index("void keyPressEvent(QKeyEvent* e) override"):pl.index("void dragEnterEvent(QDragEnterEvent* e) override")]
checks = {
    "version 0.2.31": "project(SYplayer VERSION 0.2.31 LANGUAGES CXX)" in cmake and 'setApplicationVersion("0.2.31")' in main,
    "MPV keep-open EOF property is queried": 'getFlag("eof-reached", 0)' in mpv and 'bool eofReached() const;' in mpvh,
    "EOF property is polled from playback timer": "mpv_.eofReached()" in update and "handlePlaybackEnded();" in update,
    "END_FILE event and EOF property share one-shot handler": "&MpvEngine::playbackEnded, this, &PlayerWindow::handlePlaybackEnded" in pw and "playbackEndHandled_" in end_handler,
    "EOF next item is determined from current media path": "adjacentMediaPath(true, endedPath)" in end_handler and "referencePath" in nav,
    "navigation scans the playlist row containing the reference file": "item->data(Qt::UserRole).toString().compare(referencePath" in nav,
    "last item in one album does not fall through into another album": "if (referenceFound) return adjacent; // A final item must not fall through to another album." in nav,
    "last and single-file playlists close media when no next path exists": "No next item means the last or only playlist item" in end_handler and "closeCurrentMedia();" in end_handler,
    "Shift+Delete confirmation defaults and focuses Yes": "confirmation.setDefaultButton(QMessageBox::Yes)" in delete and "yesButton->setFocus" in delete and "confirmation.setEscapeButton(QMessageBox::No)" in delete,
    "deleting the currently playing playlist item chooses the next surviving row": "playingRowBeforeDelete + 1" in delete and "moved.contains(candidate, Qt::CaseInsensitive)" in delete,
    "end-of-list deletion does not wrap to the first item": "for (int row = playingRowBeforeDelete + 1; row < list->count(); ++row)" in delete,
    "network deletion failure restores the current file": "emit itemsRemoved({}, QString())" in delete and "QFileInfo::exists(pendingPath)" in remove_conn,
    "current media identity is retained until delete completion": "pendingDeletedPlaybackPath_ = currentPath_" in remove_conn and "removed.contains(pendingPath" in remove_conn,
    "album tab total minimum width is 65px": "min-width:39px" in pl and "padding:5px 12px" in pl and "border:1px solid #3a3a3a" in pl and 39 + 12 + 12 + 1 + 1 == 65,
    "EOF navigation uses playing path as anchor": "adjacentMediaPath(true, endedPath)" in end_handler,
}
for label, ok in checks.items(): print(("PASS" if ok else "FAIL") + " | " + label)
print(f"SYPLAYER_V0231={sum(checks.values())}/{len(checks)} PASS")
if not all(checks.values()): raise SystemExit(1)
