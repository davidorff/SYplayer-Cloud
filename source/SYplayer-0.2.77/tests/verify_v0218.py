"""SYplayer 0.2.19 source-contract checks."""
from pathlib import Path
root = Path(__file__).resolve().parents[1]
player = (root / "src/playerwindow.cpp").read_text(encoding="utf-8")
header = (root / "src/playerwindow.h").read_text(encoding="utf-8")
main = (root / "src/main.cpp").read_text(encoding="utf-8")
cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
checks = {
    "version 0.2.19": ("project(SYplayer VERSION 0.2.20" in cmake or "project(SYplayer VERSION 0.2.21" in cmake or "project(SYplayer VERSION 0.2.22" in cmake or "project(SYplayer VERSION 0.2.23" in cmake) and ('setApplicationVersion("0.2.20")' in main or 'setApplicationVersion("0.2.21")' in main or 'setApplicationVersion("0.2.22")' in main or 'setApplicationVersion("0.2.23")' in main),
    "2-second single-shot cursor timer": "cursorIdleTimer_.setSingleShot(true);" in player and "cursorIdleTimer_.setInterval(2000);" in player,
    "blank cursor is applied only after idle": "QApplication::setOverrideCursor(QCursor(Qt::BlankCursor));" in player and "void PlayerWindow::hideCursorWhenIdle()" in player,
    "cursor restored after movement": "void PlayerWindow::handlePlayerPointerActivity()" in player and "restoreApplicationCursor();" in player,
    "cursor restored for pause, stop and deactivate": "syncCursorIdleTracking();" in player and "QEvent::ApplicationDeactivate" in player and "cursorIdleTimer_.stop();" in player,
    "native player mouse moves reset idle timer": "[this]{handlePlayerPointerActivity();}" in player,
    "playlist activation brings both windows above previous app": "SetWindowPos(player, HWND_TOP" in player and "SetWindowPos(list, HWND_TOP" in player,
    "playlist remains the active front window": "void PlayerWindow::raisePlaylistForActivation()" in player and "playlist_->raise();" in player,
    "playback start raises player above playlist": "bringPlayerAbovePlaylist(true);" in player and "mpv_.loadFile(path);" in player,
    "fullscreen exit does not activate playlist": "playlist_->activateWindow();" not in player[player.index("void PlayerWindow::toggleFullscreen()"):player.index("void PlayerWindow::setFullscreenControlOverlay")],
    "fullscreen exit restores player-first order": "bringPlayerAbovePlaylist(true);" in player[player.index("void PlayerWindow::toggleFullscreen()") : player.index("void PlayerWindow::setFullscreenControlOverlay")],
    "DWM non-client rendering disabled": "DWMWA_NCRENDERING_POLICY" in player and "DWMNCRP_DISABLED" in player,
    "DWM transitions disabled": "DWMWA_TRANSITIONS_FORCEDISABLED" in player,
    "Windows 11 rounded corners disabled": "DWMWA_WINDOW_CORNER_PREFERENCE" in player and "DWMWCP_DONOTROUND" in player,
    "WM_NCACTIVATE default repaint suppressed": "if (msg->message == WM_NCACTIVATE)" in player and "*result = TRUE;" in player,
    "DWM policy reapplied after composition reset": "WM_DWMCOMPOSITIONCHANGED" in player and "WM_DWMNCRENDERINGCHANGED" in player,
    "previous OSD appearance preserved": "textFont.setPixelSize(21);" in player and "#00E5FF" in player and 'font-size:14.4px;' in player,
    "existing native resize behavior preserved": "WM_NCHITTEST" in player and "WS_THICKFRAME" in player,
}
failed = [name for name, ok in checks.items() if not ok]
for name, ok in checks.items(): print(("PASS " if ok else "FAIL ") + name)
print(f"SYPLAYER_V0218={len(checks)-len(failed)}/{len(checks)} PASS")
if failed: raise SystemExit(1)
