"""SYplayer 0.2.21 regressions: menu cursor lock, edge resize, OSD contour, stable controls."""
from pathlib import Path
root = Path(__file__).resolve().parents[1]
player = (root / "src/playerwindow.cpp").read_text(encoding="utf-8")
header = (root / "src/playerwindow.h").read_text(encoding="utf-8")
main = (root / "src/main.cpp").read_text(encoding="utf-8")
cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
checks = {
    "project and application version 0.2.21": ("project(SYplayer VERSION 0.2.21" in cmake or "project(SYplayer VERSION 0.2.22" in cmake or "project(SYplayer VERSION 0.2.23" in cmake) and ('setApplicationVersion("0.2.21")' in main or 'setApplicationVersion("0.2.22")' in main or 'setApplicationVersion("0.2.23")' in main),
    "menu-open counter exists": "int visibleMenuCount_ = 0;" in header,
    "playback refresh does not restart cursor timer while menu is visible": "!activelyPlaying || visibleMenuCount_ > 0" in player,
    "menu show increments counter once and menu hide decrements": "syplayerCursorMenuTracked" in player and "++visibleMenuCount_" in player and "visibleMenuCount_ = qMax(0, visibleMenuCount_ - 1)" in player,
    "menu activity keeps cursor visible until every nested menu closes": "if (visibleMenuCount_ == 0) handlePlayerPointerActivity();" in player,
    "blank cursor override is removed even if tracking flag drifted": "QApplication::overrideCursor()->shape() == Qt::BlankCursor" in player and "QApplication::restoreOverrideCursor();" in player,
    "idle hide refuses to hide cursor while menu is visible": "visibleMenuCount_ > 0 || !loaded_" in player,
    "OSD black contour raised to 1.80": "QColor(0, 0, 0, 245), 1.80," in player,
    "native child HWND resize hit-testing handles edges": "msg->message == WM_NCHITTEST" in player and "*result = static_cast<qintptr>(hit);" in player,
    "native child non-client resize press is relayed to parent": "msg->message == WM_NCLBUTTONDOWN" in player and "SendMessageW(windowRoot, WM_NCLBUTTONDOWN" in player,
    "resize hit-testing excluded for fullscreen/maximized window": "!windowRootWidget_->isMaximized()" in player and "!windowRootWidget_->isFullScreen()" in player,
    "native thick-frame styles are restored after maximize/restore transitions": player.count("applyTaskbarStyle();") >= 5 and "QTimer::singleShot(0, this, [this, restore]" in player,
    "play/pause button has constant fixed width": "playButton_->setFixedWidth(42);" in player,
}
failed = [name for name, ok in checks.items() if not ok]
for name, ok in checks.items():
    print(("PASS " if ok else "FAIL ") + name)
print(f"SYPLAYER_V0221={len(checks)-len(failed)}/{len(checks)} PASS")
if failed:
    raise SystemExit(1)
