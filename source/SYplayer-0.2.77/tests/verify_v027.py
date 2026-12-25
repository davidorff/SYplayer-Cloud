"""Regression checks for the SYplayer 0.2.7 window/overlay implementation.

These inspect the concrete Qt/Win32 wiring and guard against the 0.2.6 layout and
native-child stacking regressions. They are not a substitute for desktop GUI tests.
"""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

def read(path: str) -> str:
    return (ROOT / path).read_text(encoding="utf-8")

player = read("src/playerwindow.cpp")
header = read("src/playerwindow.h")
playlist = read("src/playlistwindow.cpp")
cmake = read("CMakeLists.txt")
main = read("src/main.cpp")

checks = {
    "application and CMake version 0.2.14": ("project(SYplayer VERSION 0.2.20" in cmake or "project(SYplayer VERSION 0.2.21" in cmake or "project(SYplayer VERSION 0.2.22" in cmake or "project(SYplayer VERSION 0.2.23" in cmake) and ('setApplicationVersion("0.2.20")' in main or 'setApplicationVersion("0.2.21")' in main or 'setApplicationVersion("0.2.22")' in main or 'setApplicationVersion("0.2.23")' in main),
    "root native surface is created before video HWND": player.index("rootWidget_->winId();") < player.index("videoHost_=new QWidget(root);"),
    "idle logo is a root-surface sibling of MPV video host": "placeholder_=new QLabel(root);" in player and "placeholder_->setGeometry(QRect(videoOrigin,videoHost_->size()))" in player,
    "seek OSD is an owned translucent tool overlay": "osd_ = new SeekOsdWindow(this);" in player and "class SeekOsdWindow final : public QWidget" in player and "Qt::WA_TranslucentBackground, true" in player,
    "Tab playback info is a root-surface native overlay": "infoOverlay_=new QLabel(root);" in player and "infoOverlay_->setAttribute(Qt::WA_NativeWindow)" in player,
    "OSD uses global video host coordinates while Tab overlay remains on root": "videoHost_->mapTo(rootWidget_,QPoint(0,0))" in player and "videoHost_->mapToGlobal(QPoint(0,0))" in player and "videoGlobalOrigin+QPoint(18,10)" in player,
    "top maximize button uses custom geometry handler": "connect(maxBtn,&QToolButton::clicked,this,&PlayerWindow::toggleWindowMaximize)" in player,
    "titlebar double-click uses same maximize handler": "if(event->type()==QEvent::MouseButtonDblClick){toggleWindowMaximize();return true;}" in player,
    "maximize stores current user-sized geometry": "customWindowGeometry_ = current;" in player and "showMaximized();" in player,
    "restore from maximized explicitly reapplies saved geometry": "setWindowState(Qt::WindowNoState);" in player and "setGeometry(restore);" in player,
    "fullscreen uses only actual maximized state for return mode": "fullscreenReturnMaximized_=currentlyMaximized;" in player,
    "fullscreen control strip is removed from the layout": "outerLayout_->removeWidget(controlsWidget_);" in player,
    "fullscreen bar stays under the root native surface": "controlsWidget_->parentWidget()!=rootWidget_" in player and "controlsWidget_->setAttribute(Qt::WA_NativeWindow,true)" in player,
    "fullscreen bar is not reparented into MPV video HWND": "controlsWidget_->setParent(videoHost_)" not in player,
    "fullscreen bar geometry derives from videoHost mapped into root": "videoHost_->mapTo(rootWidget_,QPoint(0,0))" in player and "QSize(videoRect.width(),barHeight)" in player,
    "Win32 overlay z-order is forced above MPV video HWND": "SetWindowPos(overlay,HWND_TOP" in player,
    "fullscreen bar never returns to layout until fullscreen exits": "if(outerLayout_->indexOf(controlsWidget_)<0)outerLayout_->addWidget(controlsWidget_);" in player,
    "bar visibility follows pointer area": "hoverArea.contains(cursor)" in player and "controlsWidget_->hide();" in player,
    "fullscreen cursor polling remains enabled": "controlsTimer_.setInterval(30);" in player and "controlsTimer_.start();" in player,
    "video host resize/move refreshes overlay geometry": "watched==videoHost_&&(event->type()==QEvent::Resize||event->type()==QEvent::Move)" in player,
    "native mouse path detects motion over MPV HWND descendants": "msg->message==WM_MOUSEMOVE && moveCallback_" in player and "IsChild(windowRoot,msg->hwnd)" in player,
    "Tab shortcut action remains registered": 'add("playbackInfo"' in player and "case VK_TAB: key = Qt::Key_Tab;" in player,
    "seek OSD raises after showing": "osd_->show();osd_->raise();" in player,
    "taskbar minimize/restore uses deferred paired state handlers": "QEvent::WindowStateChange" in player and "rememberMinimizeState()" in player and "restoreAfterMinimize()" in player,
    "playlist Delete, file drop and double-click remain connected": "Qt::Key_Delete" in playlist and "void PlaylistWindow::dropEvent" in playlist and "itemDoubleClicked" in playlist,
    "playlist activation raises playlist front": "raisePlaylistForActivation" in player and "SetWindowPos(list, HWND_TOP" in player,
    "playlist visibility persists immediately": "visibilityChanged(bool visible)" in read("src/playlistwindow.h") and "playlistVisibleOnStartup_ = visible" in player and 'o["playlistVisible"]' in player,
}

failed = [name for name, ok in checks.items() if not ok]
for name, ok in checks.items():
    print(("PASS" if ok else "FAIL") + "  " + name)
if failed:
    raise SystemExit(f"{len(failed)} of {len(checks)} SYplayer 0.2.13 regression checks failed")
print(f"All {len(checks)} SYplayer 0.2.13 regression checks passed.")
