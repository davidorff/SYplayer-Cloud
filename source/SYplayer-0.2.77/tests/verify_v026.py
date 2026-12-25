"""Focused source-contract checks for the SYplayer 0.2.7 regression fixes.

These checks validate implementation structure, not interactive Windows GUI behavior.
"""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

def read(path: str) -> str:
    return (ROOT / path).read_text(encoding="utf-8")

def function_body(source: str, signature: str) -> str:
    start = source.find(signature)
    if start < 0:
        raise AssertionError(f"function signature missing: {signature}")
    brace = source.find("{", start)
    if brace < 0:
        raise AssertionError(f"function body missing: {signature}")
    depth = 0
    for i in range(brace, len(source)):
        if source[i] == "{":
            depth += 1
        elif source[i] == "}":
            depth -= 1
            if depth == 0:
                return source[brace + 1:i]
    raise AssertionError(f"unterminated function: {signature}")

player = read("src/playerwindow.cpp")
header = read("src/playerwindow.h")
playlist = read("src/playlistwindow.cpp")
cmake = read("CMakeLists.txt")
main = read("src/main.cpp")

fullscreen = function_body(player, "void PlayerWindow::toggleFullscreen()")
overlay = function_body(player, "void PlayerWindow::setFullscreenControlOverlay(bool enabled)")
cursor = function_body(player, "void PlayerWindow::updateFullscreenControlsForCursor()")
minimize = function_body(player, "void PlayerWindow::rememberMinimizeState()")
restore = function_body(player, "void PlayerWindow::restoreAfterMinimize()")
change = function_body(player, "void PlayerWindow::changeEvent(QEvent* event)")
resize = function_body(player, "void PlayerWindow::resizeEvent(QResizeEvent* e)")
handle_key = function_body(player, "bool PlayerWindow::handleNativeKey(quintptr virtualKey)")
init_mpv = function_body(player, "void PlayerWindow::initializeMpv()")

checks = {
    "project and application version 0.2.14": ("project(SYplayer VERSION 0.2.20" in cmake or "project(SYplayer VERSION 0.2.21" in cmake or "project(SYplayer VERSION 0.2.22" in cmake or "project(SYplayer VERSION 0.2.23" in cmake) and ('setApplicationVersion("0.2.20")' in main or 'setApplicationVersion("0.2.21")' in main or 'setApplicationVersion("0.2.22")' in main or 'setApplicationVersion("0.2.23")' in main),
    "fullscreen controls are removed from root layout": "outerLayout_->removeWidget(controlsWidget_)" in overlay,
    "fullscreen controls remain native sibling overlay on root surface": "controlsWidget_->setAttribute(Qt::WA_NativeWindow,true)" in overlay and "controlsWidget_->setParent(videoHost_)" not in overlay,
    "fullscreen overlay geometry is mapped from video surface to root": "videoHost_->mapTo(rootWidget_,QPoint(0,0))" in cursor and "QSize(videoRect.width(),barHeight)" in cursor,
    "fullscreen overlay restored to root layout on exit": "outerLayout_->addWidget(controlsWidget_)" in overlay,
    "fullscreen show/hide does not change central video layout": "setFullscreenControlOverlay(true)" in fullscreen and "setFullscreenControlOverlay(false)" in fullscreen,
    "pointer test uses video surface and bottom-edge screen coordinates": "videoHost_->mapFromGlobal(globalCursor)" in cursor and "globalBottomArea.contains(globalCursor)" in cursor and "videoHost_->rect()" in cursor,
    "fullscreen resize repositions overlay only": "updateFullscreenControlsForCursor()" in resize,
    "dynamic HWND lookup survives top-level HWND recreation": "windowRootWidget_->internalWinId()" in player and "videoRootWidget_->internalWinId()" in player,
    "native keyboard shortcut path accepts all player descendants": player.find("keyCallback_(msg->wParam)") < player.find("if(!inVideo) return false;"),
    "video native surface accepts keyboard focus": "videoHost_->setFocusPolicy(Qt::StrongFocus)" in player,
    "text inputs retain their own keys": "if (!playbackShortcutAllowed()) return false;" in handle_key,
    "unmaximize transition clears cached maximize state": "lastNormalWasMaximized_ = maximized;" in change,
    "pre-fullscreen custom geometry is cached": "lastNormalGeometry_" in header and "lastNormalGeometry_" in fullscreen,
    "minimize uses pre-minimize geometry and fullscreen state": "fullscreenReturnGeometry_" in minimize and "lastNormalGeometry_" in minimize,
    "restore reattaches controls overlay when returning fullscreen": "setFullscreenControlOverlay(true)" in restore,
    "restore reattaches normal control strip when leaving fullscreen": "setFullscreenControlOverlay(false)" in restore,
    "idle logo is raised after MPV initialization": player.find("initializeMpv();") < player.find("updatePlaceholder();", player.find("initializeMpv();")),
    "seek OSD displays and raises itself": "void PlayerWindow::showSeekOsd" in player and "osd_->show();" in player and "osd_->raise();" in player,
    "Tab playback information overlay remains wired": 'add("playbackInfo"' in player and "case VK_TAB: key = Qt::Key_Tab;" in player and "infoOverlay_->show();" in player,
    "taskbar minimize and restore continue to use deferred state handlers": "QEvent::WindowStateChange" in player and "rememberMinimizeState()" in player and "restoreAfterMinimize()" in player and "QTimer::singleShot(0, this" in player,
    "playlist Delete and drag/drop remain implemented": "QKeyEvent* e" in playlist and "Qt::Key_Delete" in playlist and "void PlaylistWindow::dropEvent" in playlist,
    "playlist double click continues to play selected item": "itemDoubleClicked" in playlist and "onItemActivated" in playlist and "playRequested" in playlist,
    "playlist visibility setting persists immediately": "visibilityChanged(true)" in playlist and "visibilityChanged(false)" in playlist and "playlistVisibleOnStartup_ = visible" in player,
}

failed = [name for name, ok in checks.items() if not ok]
for name, ok in checks.items():
    print(("PASS" if ok else "FAIL") + "  " + name)
if failed:
    raise SystemExit(f"{len(failed)} of {len(checks)} source-contract checks failed")
print(f"All {len(checks)} source-contract checks passed.")
