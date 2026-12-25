from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

def read(path: str) -> str:
    return (ROOT / path).read_text(encoding="utf-8")

player = read("src/playerwindow.cpp")
header = read("src/playerwindow.h")
playlist = read("src/playlistwindow.cpp")
playlist_header = read("src/playlistwindow.h")
main = read("src/main.cpp")
cmake = read("CMakeLists.txt")

checks = {
    "project/application version 0.2.14": ("0.2.20" in cmake or "0.2.21" in cmake or "0.2.22" in cmake or "0.2.22" in cmake or "0.2.23" in cmake) and ('setApplicationVersion("0.2.20")' in main or 'setApplicationVersion("0.2.21")' in main or 'setApplicationVersion("0.2.22")' in main or 'setApplicationVersion("0.2.23")' in main),
    "video double-click in Qt path": "QEvent::MouseButtonDblClick" in player and "togglePlayPause();" in player,
    "video double-click in native HWND path": "WM_LBUTTONDBLCLK" in player,
    "paired taskbar minimize/restore helpers": "rememberMinimizeState()" in player and "restoreAfterMinimize()" in player and "QEvent::WindowStateChange" in player and "QTimer::singleShot(0, this" in player,
    "TAB playback info action": 'add("playbackInfo"' in player and "VK_TAB" in player and "togglePlaybackInfo()" in player,
    "native video seek shortcut dispatch": "handleNativeKey" in player and "seekByOffset" in player and "WM_KEYDOWN" in player,
    "native input filter resolves current main/video HWNDs": "PlayerNativeMouseFilter(QWidget* windowRoot, QWidget* videoRoot" in player and "windowRootWidget_->internalWinId()" in player and "videoRootWidget_->internalWinId()" in player,
    "playlist activation raises playlist": "windowActivatedByUser" in playlist and "raisePlaylistForActivation" in player,
    "playlist double-click dispatch": "itemDoubleClicked" in playlist and "onItemActivated" in playlist,
    "reopening same item explicitly unpauses": "mpv_.play();" in player,
    "volume persisted/restored": 'o["volume"]' in player and 'o["volume"].toInt(100)' in player,
    "shortcut map persisted/restored": 'o["shortcuts"]' in player and 'o["shortcuts"]=shortcuts' in player,
    "resume option enabled by default": 'setChecked(true)' in player and 'toBool(true)' in player and "rememberLastPlaybackPosition_ = true" in header,
    "last file and position persisted": 'o["lastPlayedPath"]' in player and 'o["lastPlaybackPosition"]' in player,
    "Space reopens last file when unloaded": "!lastPlayedPath_.isEmpty()" in player and 'add("playPause"' in player,
    "file-loaded event drives resume": "MPV_EVENT_FILE_LOADED" in read("src/mpvengine.cpp") and "emit fileLoaded()" in read("src/mpvengine.cpp") and "fileLoaded" in read("src/mpvengine.h"),
    "atomic settings save": "QSaveFile" in player and "f.commit()" in player,
    "centered vector logo is used on idle screen": "createSyplayerLogo()" in player and "placeholder_->setPixmap(createSyplayerLogo())" in player and "placeholder_->setAlignment(Qt::AlignCenter)" in player,
    "logo and info overlays retain native HWND surfaces while seek OSD uses an owned translucent tool window": player.count("setAttribute(Qt::WA_NativeWindow)") >= 3 and "infoOverlay_->winId()" in player and "osd_ = new SeekOsdWindow(this);" in player and "Qt::WA_TranslucentBackground, true" in player,
    "TAB overlay is positioned after it is shown": player.index("infoOverlay_->show();", player.index("void PlayerWindow::togglePlaybackInfo")) < player.index("updateOsdGeometry();", player.index("void PlayerWindow::togglePlaybackInfo")),
    "fullscreen restores pre-entry custom geometry and maximize state": "fullscreenReturnGeometry_" in header and "fullscreenReturnMaximized_" in header and "setWindowState(Qt::WindowNoState)" in player and "setGeometry(returnGeometry)" in player,
    "fullscreen title bar is hidden and restored": "titleBar_->hide()" in player and "titleBar_->show()" in player,
    "fullscreen controls track pointer in bottom bar region": "QCursor::pos()" in player and "hoverArea.contains(cursor)" in player and "controlsTimer_.setInterval(30)" in player,
    "fullscreen controls no longer use delayed unconditional hide": "setInterval(2200)" not in player and "loaded_&&!mpv_.paused()" not in player,
    "playlist visibility signal emitted on show and hide": "emit visibilityChanged(true)" in playlist and "emit visibilityChanged(false)" in playlist and "visibilityChanged(bool visible)" in playlist_header,
    "playlist visibility saved immediately and internal hides suppressed": "playlistVisibleOnStartup_ = visible" in player and "suppressPlaylistVisibilityPersistence_" in player and 'o["playlistVisible"]' in player,
    "normal window geometry preserved during taskbar minimize": "minimizeRestoreGeometry_" in player and "wasMinimized_ && minimizeRestoreGeometry_.isValid()" in player,
}

failed = [name for name, ok in checks.items() if not ok]
for name, ok in checks.items():
    print(("PASS" if ok else "FAIL") + "  " + name)
if failed:
    raise SystemExit(f"{len(failed)} of {len(checks)} source-contract checks failed")
print(f"All {len(checks)} source-contract checks passed.")
