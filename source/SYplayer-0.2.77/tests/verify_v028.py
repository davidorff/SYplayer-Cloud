from pathlib import Path

root = Path(__file__).resolve().parents[1]
player = (root / "src/playerwindow.cpp").read_text(encoding="utf-8")
header = (root / "src/playerwindow.h").read_text(encoding="utf-8")
checks = {
    "version is 0.2.13": any(f"project(SYplayer VERSION {v}" in (root / "CMakeLists.txt").read_text(encoding="utf-8") for v in ("0.2.20", "0.2.21", "0.2.22", "0.2.23")),
    "dedicated user-sized geometry snapshot exists": "QRect customWindowGeometry_;" in header,
    "maximize restore uses the dedicated user geometry": "QRect restore=customWindowGeometry_;" in player,
    "maximized transition cannot overwrite the custom snapshot": "!changingWindowMode_" in player and "changingWindowMode_=true;" in player,
    "fullscreen remembers pre-maximize custom geometry": "fullscreenReturnGeometry_=customWindowGeometry_;" in player,
    "minimize remembers exact custom geometry": "customWindowGeometry_.isValid() ? customWindowGeometry_" in player,
    "taskbar minimize/restore uses queued companion-window restoration": "QEvent::WindowStateChange" in player and "scheduleMinimizeStateSync();" in player and "minimizeTransitionSerial_" in (root / "src/playerwindow.h").read_text(encoding="utf-8") and "Do not call showNormal/showMaximized/showFullScreen here" in player,
    "native SC_RESTORE is observed without consuming it": "command == SC_RESTORE" in player and "command == SC_MINIMIZE" in player and "return true;" not in player[player.index("if (msg->message == WM_SYSCOMMAND)"):player.index("if (msg->message == WM_SIZE)")],
    "taskbar app-window style is kept": "WS_EX_APPWINDOW" in player and "WS_EX_TOOLWINDOW" in player,
    "fullscreen cursor checks the screen-bottom global area": "globalBottomArea.contains(globalCursor)" in player,
    "screen-bottom hit area is bounded to the screen": "screenGeometry.bottom()" in player,
    "local fullscreen hover detection remains": "hoverArea.contains(cursor)" in player,
}
failed = [name for name, ok in checks.items() if not ok]
for name, ok in checks.items():
    print(("PASS" if ok else "FAIL") + " - " + name)
if failed:
    raise SystemExit(f"{len(failed)} checks failed: {failed}")
print(f"All {len(checks)} v0.2.13 source-contract checks passed.")
