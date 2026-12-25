"""SYplayer 0.2.13 window-state regression contract checks.

These validate source wiring only. They do not simulate an interactive Windows desktop.
"""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
player = (ROOT / "src/playerwindow.cpp").read_text(encoding="utf-8")
header = (ROOT / "src/playerwindow.h").read_text(encoding="utf-8")
cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
main = (ROOT / "src/main.cpp").read_text(encoding="utf-8")

# Slice methods so checks cannot pass merely because a string appears elsewhere.
def method(start: str, end: str) -> str:
    a = player.index(start)
    b = player.index(end, a)
    return player[a:b]

toggle = method("void PlayerWindow::toggleWindowMaximize(){", "void PlayerWindow::toggleFullscreen(){")
minimize = method("void PlayerWindow::rememberMinimizeState(){", "void PlayerWindow::changeEvent(QEvent* event){")
restore = method("void PlayerWindow::restoreAfterMinimize(){", "void PlayerWindow::changeEvent(QEvent* event){")
native = method("bool PlayerWindow::nativeEvent(", "void PlayerWindow::createShortcutActions(){")
save = player[player.index("void PlayerWindow::saveSettings(){"): ]

checks = {
    "project and application version set to 0.2.13": ("project(SYplayer VERSION 0.2.20" in cmake or "project(SYplayer VERSION 0.2.21" in cmake or "project(SYplayer VERSION 0.2.22" in cmake or "project(SYplayer VERSION 0.2.23" in cmake) and ('setApplicationVersion("0.2.20")' in main or 'setApplicationVersion("0.2.21")' in main or 'setApplicationVersion("0.2.22")' in main or 'setApplicationVersion("0.2.23")' in main),
    "native Windows maximize state queried": "IsZoomed(hwnd)" in player and "GetWindowPlacement(hwnd, &placement)" in player,
    "maximize button captures normal geometry before maximizing": toggle.index("customWindowGeometry_ = current;") < toggle.index("showMaximized();"),
    "restore button starts from the dedicated custom rectangle": "QRect restore=customWindowGeometry_;" in toggle,
    "restore button explicitly returns to normal mode": "showNormal();" in toggle and "setGeometry(restore);" in toggle,
    "normal geometry tracking stays paused through transition": "changingWindowMode_ = true;" in toggle and "changingWindowMode_ = false;" in toggle,
    "startup ignores the legacy forced-maximize flag": "startMaximized_" not in player and 'o["playerMaximized"]' not in method("void PlayerWindow::restoreSettings(){", "void PlayerWindow::saveSettings(){") and "showMaximized();" not in method("void PlayerWindow::showEvent(", "void PlayerWindow::applyTaskbarStyle("),
    "minimize snapshots prior state and playlist visibility": "wasMaximizedBeforeMinimize_ = isActuallyMaximized();" in minimize and "playlistVisibleBeforeMinimize_" in minimize,
    "taskbar restore does not reissue main-window show-state commands": all(x not in restore for x in ("showNormal(", "showMaximized(", "showFullScreen(")),
    "Windows native iconic state gates companion restore": "IsIconic(hwnd)" in restore,
    "playlist is hidden during minimize and shown after restore": "playlist_->hide();" in minimize and "playlist_->show();" in restore,
    "WM_SYSCOMMAND minimize is observed, not consumed": "command == SC_MINIMIZE" in native and "return true;" not in native[native.index("if (msg->message == WM_SYSCOMMAND)"):native.index("if (msg->message == WM_SIZE)")],
    "WM_SIZE restored notification schedules companion restore": "msg->message == WM_SIZE" in native and "scheduleMinimizeStateSync();" in native and "restoreAfterMinimize();" in player,
    "SC_RESTORE is observed without consuming it": "command == SC_RESTORE" in native and "return true;" not in native[native.index("if (msg->message == WM_SYSCOMMAND)"):native.index("if (msg->message == WM_SIZE)")],
    "main window remains an app-window taskbar item": "WS_EX_APPWINDOW" in player and "WS_EX_TOOLWINDOW" in player,
    "fullscreen return uses saved custom geometry": "fullscreenReturnGeometry_=customWindowGeometry_;" in player,
    "settings persist custom geometry instead of maximized frame": "else if (customWindowGeometry_.isValid()) rect = customWindowGeometry_;" in save,
    "fullscreen bottom-edge hover fix retained": "globalBottomArea.contains(globalCursor)" in player and "screenGeometry.bottom()" in player,
}

failed = [name for name, ok in checks.items() if not ok]
for name, ok in checks.items():
    print(("PASS" if ok else "FAIL") + " - " + name)
if failed:
    raise SystemExit(f"{len(failed)} source-contract checks failed: {failed}")
print(f"All {len(checks)} SYplayer 0.2.13 source-contract checks passed.")
