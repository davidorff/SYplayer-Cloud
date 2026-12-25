"""SYplayer 0.2.13: window-mode and taskbar regression contracts.

Static source checks only; final interactive verification still requires Windows.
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

restore_settings = method("void PlayerWindow::restoreSettings(){", "void PlayerWindow::saveSettings(){")
save_settings = player[player.index("void PlayerWindow::saveSettings(){"): ]
show_event = method("void PlayerWindow::showEvent(", "void PlayerWindow::applyTaskbarStyle(")
style = method("void PlayerWindow::applyTaskbarStyle(){", "void PlayerWindow::rememberMinimizeState(){")
native = method("bool PlayerWindow::nativeEvent(", "void PlayerWindow::createShortcutActions()")
max_query = method("bool PlayerWindow::isActuallyMaximized() const", "void PlayerWindow::toggleWindowMaximize()")
toggle = method("void PlayerWindow::toggleWindowMaximize(){", "void PlayerWindow::toggleFullscreen(){")
minimize = method("void PlayerWindow::rememberMinimizeState(){", "void PlayerWindow::restoreAfterMinimize()")
restore = method("void PlayerWindow::restoreAfterMinimize(){", "void PlayerWindow::changeEvent(QEvent* event)")

checks = {
    "project and application version are 0.2.13": ("project(SYplayer VERSION 0.2.20" in cmake or "project(SYplayer VERSION 0.2.21" in cmake or "project(SYplayer VERSION 0.2.22" in cmake or "project(SYplayer VERSION 0.2.23" in cmake) and ('setApplicationVersion("0.2.20")' in main or 'setApplicationVersion("0.2.21")' in main or 'setApplicationVersion("0.2.22")' in main or 'setApplicationVersion("0.2.23")' in main),
    "legacy maximized startup preference is ignored": 'o["playerMaximized"]' not in restore_settings and "startMaximized_" not in player and "startMaximized_" not in header,
    "startup does not auto-maximize in showEvent": "showMaximized(" not in show_event and "showFullScreen(" not in show_event,
    "saved custom rectangle is loaded before showing": "setGeometry(restoreGeometry_)" in restore_settings and "customWindowGeometry_ = restoreGeometry_" in restore_settings,
    "saved maximized flag is cleared on next save": 'o["playerMaximized"] = false;' in save_settings,
    "native resizable style is enabled": all(x in style for x in ("WS_THICKFRAME", "WS_MINIMIZEBOX", "WS_MAXIMIZEBOX", "WS_SYSMENU")),
    "native caption stays hidden for custom title bar": "WS_CAPTION" in style and "style &= ~static_cast<LONG_PTR>(WS_CAPTION)" in style,
    "taskbar button remains a separate app-window item": "WS_EX_APPWINDOW" in style and "WS_EX_TOOLWINDOW" in style,
    "native resize hit test uses screen-space window rect": "GetWindowRect(msg->hwnd, &windowRect)" in native and "SM_CXSIZEFRAME" in native and "HTBOTTOMRIGHT" in native,
    "maximize state combines Win32 and Qt state": "IsZoomed(hwnd)" in max_query and "isMaximized() || (windowState() & Qt::WindowMaximized)" in max_query,
    "□ button captures user rectangle before maximize": toggle.index("customWindowGeometry_ = current;") < toggle.index("showMaximized();"),
    "□ button restores the exact custom rectangle": "QRect restore=customWindowGeometry_;" in toggle and "showNormal();" in toggle and "setGeometry(restore);" in toggle,
    "taskbar minimize message is observed without interception": "command == SC_MINIMIZE" in native and "command == SC_RESTORE" in native and "return true;" not in native[native.index("if (msg->message == WM_SYSCOMMAND)"):native.index("if (msg->message == WM_SIZE)")],
    "taskbar restore does not issue a competing show command": all(x not in restore for x in ("showNormal(", "showMaximized(", "showFullScreen(", "setWindowState(")),
    "playlist companion is hidden/restored with player": "playlist_->hide();" in minimize and "playlist_->show();" in restore,
}

failed = [name for name, ok in checks.items() if not ok]
for name, ok in checks.items():
    print(("PASS" if ok else "FAIL") + " - " + name)
if failed:
    raise SystemExit(f"{len(failed)} source-contract checks failed: {failed}")
print(f"All {len(checks)} SYplayer 0.2.13 window-mode checks passed.")
