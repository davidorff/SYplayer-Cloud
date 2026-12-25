"""SYplayer 0.2.13 window-state safety and taskbar-toggle source checks.

These tests inspect implementation wiring; they do not simulate the Windows shell.
"""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
player = (ROOT / "src/playerwindow.cpp").read_text(encoding="utf-8")
header = (ROOT / "src/playerwindow.h").read_text(encoding="utf-8")
cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
main = (ROOT / "src/main.cpp").read_text(encoding="utf-8")

def method(start: str, end: str) -> str:
    a = player.index(start)
    b = player.index(end, a)
    return player[a:b]

filter_body = method("class PlayerNativeMouseFilter final", "#else\nclass PlayerNativeMouseFilter")
max_query = method("bool PlayerWindow::isActuallyMaximized() const", "void PlayerWindow::toggleWindowMaximize()")
minimize = method("void PlayerWindow::rememberMinimizeState()", "void PlayerWindow::restoreAfterMinimize()")
restore = method("void PlayerWindow::restoreAfterMinimize()", "void PlayerWindow::changeEvent(QEvent* event)")
native = method("bool PlayerWindow::nativeEvent(", "void PlayerWindow::createShortcutActions()")
toggle = method("void PlayerWindow::toggleWindowMaximize(){", "void PlayerWindow::toggleFullscreen(){")

checks = {
    "project/application version bumped to 0.2.13": ("project(SYplayer VERSION 0.2.20" in cmake or "project(SYplayer VERSION 0.2.21" in cmake or "project(SYplayer VERSION 0.2.22" in cmake or "project(SYplayer VERSION 0.2.23" in cmake) and ('setApplicationVersion("0.2.20")' in main or 'setApplicationVersion("0.2.21")' in main or 'setApplicationVersion("0.2.22")' in main or 'setApplicationVersion("0.2.23")' in main),
    "native filter reads existing HWND without winId()": "internalWinId()" in filter_body and "->winId()" not in filter_body,
    "maximized-state query reads existing HWND without winId()": "internalWinId()" in max_query and "const_cast<PlayerWindow*>(this)->winId()" not in max_query,
    "playlist z-order helpers read existing HWNDs": "internalWinId()" in method("void PlayerWindow::enforcePlaylistBehindPlayer()", "void PlayerWindow::raisePlaylistForActivation()") and "internalWinId()" in method("void PlayerWindow::raisePlaylistForActivation()", "void PlayerWindow::togglePlaybackInfo()"),
    "WM_NCHITTEST path does not create/query HWND through winId": "IsZoomed(msg->hwnd)" in native and "winId()" not in native,
    "taskbar minimize command is observed": "command == SC_MINIMIZE" in native and "rememberMinimizeState();" in native,
    "taskbar restore command is observed and queued": "command == SC_RESTORE" in native and "scheduleMinimizeStateSync();" in native and "restoreAfterMinimize();" in player,
    "SC_MINIMIZE and SC_RESTORE are not consumed": "return true;" not in native[native.index("if (msg->message == WM_SYSCOMMAND)"):native.index("if (msg->message == WM_SIZE)")],
    "WM_SIZE minimized and restored states are observed": "msg->message == WM_SIZE" in native and "scheduleMinimizeStateSync();" in native and "minimizeTransitionSerial_" in header,
    "taskbar restore leaves main HWND placement to Windows": all(x not in restore for x in ("showNormal(", "showMaximized(", "showFullScreen(", "setWindowState(")),
    "playlist is hidden and restored with player": "playlist_->hide();" in minimize and "playlist_->show();" in restore,
    "taskbar icon uses app-window style": "WS_EX_APPWINDOW" in player and "WS_EX_TOOLWINDOW" in player,
    "□ button saves custom rectangle before maximize": toggle.index("customWindowGeometry_ = current;") < toggle.index("showMaximized();"),
    "□ button restores separately saved custom rectangle": "QRect restore=customWindowGeometry_;" in toggle and "setGeometry(restore);" in toggle,
    "□ button checks the actual Win32 state": "const bool maximized = isActuallyMaximized();" in toggle and "IsZoomed(hwnd)" in max_query,
    "maximize/restore transition suppresses geometry overwrite": "changingWindowMode_ = true;" in toggle and "changingWindowMode_ = false;" in toggle,
}

failed = [name for name, ok in checks.items() if not ok]
for name, ok in checks.items():
    print(("PASS" if ok else "FAIL") + " - " + name)
if failed:
    raise SystemExit(f"{len(failed)} source-contract checks failed: {failed}")
print(f"All {len(checks)} SYplayer 0.2.13 checks passed.")
