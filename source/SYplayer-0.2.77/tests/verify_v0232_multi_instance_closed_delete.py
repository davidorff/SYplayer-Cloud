"""Focused source contracts for SYplayer 0.2.32 multi-instance/LSR/delete changes."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
pl = (ROOT / "src/playlistwindow.cpp").read_text(encoding="utf-8")
pw = (ROOT / "src/playerwindow.cpp").read_text(encoding="utf-8")
pwh = (ROOT / "src/playerwindow.h").read_text(encoding="utf-8")
main = (ROOT / "src/main.cpp").read_text(encoding="utf-8")
cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
rc = (ROOT / "SYplayer.rc").read_text(encoding="utf-8")

end_handler = pw[pw.index("void PlayerWindow::handlePlaybackEnded"):pw.index("void PlayerWindow::closeCurrentMedia")]
close_media = pw[pw.index("void PlayerWindow::closeCurrentMedia"):pw.index("QString PlayerWindow::formatTime")]
update_title = pw[pw.index("void PlayerWindow::updateTitle"):pw.index("void PlayerWindow::updatePlaceholder")]
delete = pl[pl.index("void PlaylistWindow::movePathsToTrash"):pl.index("#ifdef Q_OS_WIN\nstatic QString normalizedExplorerPath")]
shortcut = pw[pw.index('add("deleteToTrash"'):pw.index('add("playbackInfo"')]

checks = {
    "CMake and runtime app version are 0.2.32":
        "project(SYplayer VERSION 0.2.32 LANGUAGES CXX)" in cmake and
        'setApplicationVersion("0.2.32")' in main,
    "taskbar title places the media filename before exact SYplayer spelling":
        'QString("%1 - SYplayer").arg(QFileInfo(currentPath_).fileName())' in update_title and
        'QString("SYplayer - %1")' not in update_title,
    "EOF progression keeps existing close-on-last-item behavior":
        "adjacentMediaPath(true, endedPath)" in end_handler and "closeCurrentMedia();" in end_handler and
        "seekAbsolute(0" not in end_handler and "togglePause" not in end_handler,
    "closeCurrentMedia caches the last path before clearing currentPath":
        "if (!currentPath_.isEmpty()) lastClosedPlaybackPath_ = currentPath_;" in close_media and
        close_media.index("lastClosedPlaybackPath_ = currentPath_") < close_media.index("currentPath_.clear()"),
    "newly loaded media clears the last-closed deletion cache":
        "lastClosedPlaybackPath_.clear();" in pw[pw.index("void PlayerWindow::loadPath"):pw.index("void PlayerWindow::togglePlayPause")],
    "Shift+Delete on player falls back to the existing closed file":
        "lastClosedPlaybackPath_" in shortcut and "QFileInfo::exists(lastClosedPlaybackPath_)" in shortcut and
        "playlist_->movePathToTrash(lastClosedPlaybackPath_)" in shortcut,
    "path deletion bypasses list lookup when recently closed file is absent from all albums":
        "if (!found) {\n            movePathsToTrash({path});\n            return;" in pl,
    "local-only deletion asks for explicit Recycle Bin confirmation":
        '선택한 %1개 파일을 휴지통으로 이동합니다.' in delete,
    "network-only deletion retains permanent-delete warning":
        '네트워크 드라이브는 휴지통을 지원하지 않아 영구 삭제됩니다.' in delete,
    "mixed deletion explains both permanent and Recycle Bin actions":
        "네트워크 드라이브 파일 %2개는 휴지통을 지원하지 않아 영구 삭제되고," in delete and
        "로컬 파일 %3개는 휴지통으로 이동합니다." in delete,
    "No/Esc cancels the entire mixed or local delete operation":
        "if (confirmation.exec() != QMessageBox::Yes)" in delete and
        delete.index("if (confirmation.exec() != QMessageBox::Yes)") < delete.index("emit pathsAboutToBePermanentlyDeleted(remotePaths)"),
    "Yes remains default, Escape remains No and Yes gets focus":
        "confirmation.setDefaultButton(QMessageBox::Yes)" in delete and
        "confirmation.setEscapeButton(QMessageBox::No)" in delete and
        "yesButton->setFocus(Qt::OtherFocusReason)" in delete,
    "local deletion still uses QFile::moveToTrash":
        "QFile::moveToTrash(absolutePath)" in delete,
    "remote deletion still uses QFile::remove":
        "QFile::remove(absolutePath)" in delete,
    "network deletion closes current playback before deletion":
        "pathsAboutToBePermanentlyDeleted(remotePaths)" in delete and
        "pendingDeletedPlaybackPath_ = currentPath_" in pw,
    "failed network deletion can reopen the original media":
        "QFileInfo::exists(pendingPath)" in pw and "loadPath(pendingPath)" in pw,
    "successful deletion clears cached closed path":
        "removed.contains(lastClosedPlaybackPath_, Qt::CaseInsensitive)" in pw and
        "lastClosedPlaybackPath_.clear();" in pw,
    "native mouse events only count actual pointer movement":
        "const QPoint pointer = QCursor::pos();" in pw and
        "pointer != lastPlayerPointerGlobal_" in pw,
    "Qt mouse events compare global pointer coordinates":
        "globalPosition().toPoint()" in pw and "pointer != lastPlayerPointerGlobal_" in pw,
    "cursor tracking preserves the two-second idle hide timeout":
        "cursorIdleTimer_.setInterval(2000)" in pw and "cursorIdleTimer_.start(2000)" in pw,
    "pointer state resets when cursor leaves the player window":
        "hasLastPlayerPointerGlobal_ = false;" in pw,
    "normal launch is no longer redirected to activate an existing process":
        "if (hasExternalAdd && !(ipcLockOwned = ipcLock.tryLock(0)))" in main and
        "QStringLiteral(\"activate\")" not in main[main.index("// Only external list-add launches"):main.index("PlayerWindow player")],
    "LSR command syntax remains compatible":
        'args[i] == QStringLiteral("--lsr-add")' in main and
        'args[i] == QStringLiteral("--request-id")' in main,
    "LSR add requests retain the fixed local-server endpoint":
        'SYplayer.Desktop.Player.v1' in main and "forwardToPrimary(request, &response)" in main,
    "normal launches reserve the IPC broker before slow window initialization":
        "ipcLockOwned = ipcLock.tryLock(0);" in main and main.index("ipcLockOwned = ipcLock.tryLock(0);") < main.index("PlayerWindow player(nullptr, settingsFilePath)"),
    "IPC server ownership is separate from default profile ownership":
        'primary-profile.lock' in main and 'ipc-server.lock' in main,
    "non-primary processes use unique settings files":
        'settings-' in main and 'QUuid::createUuid()' in main and
        'PlayerWindow player(nullptr, settingsFilePath)' in main,
    "an existing instance periodically tries to become the IPC broker":
        "serverPromotionTimer.setInterval(1200)" in main and
        "&QTimer::timeout" in main and "serverPromotionTimer.start();" in main and "startIpcServer();" in main,
    "orphan endpoint removal is protected by explicitly tracked broker lock ownership":
        "bool ipcLockOwned = false;" in main and
        "if (!ipcLockOwned)" in main and
        "if (!ipcLock.tryLock(0)) return false;" in main and
        "ipcLockOwned = true;" in main and
        "QLocalServer::removeServer(kServerName);" in main and
        "isLockedByCurrentProcess" not in main,
    "request completion still follows durable settings save":
        "if (!saveSettings()) return QStringLiteral(\"PLAYLIST_ERROR\");" in pw,
    "Windows executable icon resource remains embedded":
        "assets\\\\syplayer.ico" in rc,
}

for label, ok in checks.items():
    print(("PASS" if ok else "FAIL") + " | " + label)
print(f"SYPLAYER_V0232={sum(checks.values())}/{len(checks)} PASS")
if not all(checks.values()):
    raise SystemExit(1)
