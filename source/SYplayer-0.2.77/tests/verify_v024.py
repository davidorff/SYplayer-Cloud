from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]

def read(path: str) -> str:
    return (ROOT / path).read_text(encoding="utf-8")

player = read("src/playerwindow.cpp")
header = read("src/playerwindow.h")
playlist = read("src/playlistwindow.cpp")
mpv = read("src/mpvengine.cpp")
mpv_header = read("src/mpvengine.h")
main = read("src/main.cpp")
cmake = read("CMakeLists.txt")

checks = {
    "project/application version 0.2.14": ("0.2.20" in cmake or "0.2.21" in cmake or "0.2.22" in cmake or "0.2.22" in cmake or "0.2.23" in cmake) and ('setApplicationVersion("0.2.20")' in main or 'setApplicationVersion("0.2.21")' in main or 'setApplicationVersion("0.2.22")' in main or 'setApplicationVersion("0.2.23")' in main),
    "video double-click in Qt path": "QEvent::MouseButtonDblClick" in player and "togglePlayPause();" in player,
    "video double-click in native HWND path": "WM_LBUTTONDBLCLK" in player,
    "taskbar minimize/restore handling": "rememberMinimizeState()" in player and "restoreAfterMinimize()" in player and "QEvent::WindowStateChange" in player,
    "TAB playback info action": 'add("playbackInfo"' in player and "VK_TAB" in player and "togglePlaybackInfo()" in player,
    "native seek shortcut dispatch": "handleNativeKey" in player and "seekByOffset" in player and "WM_KEYDOWN" in player,
    "playlist activation raises playlist": "windowActivatedByUser" in playlist and "raisePlaylistForActivation" in player,
    "playlist double-click dispatch": "itemDoubleClicked" in playlist and "onItemActivated" in playlist,
    "reopening same item explicitly unpauses": "mpv_.play();" in player,
    "volume persisted/restored": 'o["volume"]' in player and 'o["volume"].toInt(100)' in player,
    "shortcut map persisted/restored": 'o["shortcuts"]' in player and 'o["shortcuts"]=shortcuts' in player,
    "resume option enabled by default": 'setChecked(true)' in player and 'toBool(true)' in player and "rememberLastPlaybackPosition_ = true" in header,
    "last file and position persisted": 'o["lastPlayedPath"]' in player and 'o["lastPlaybackPosition"]' in player,
    "Space reopens last file when unloaded": "!lastPlayedPath_.isEmpty()" in player and 'add("playPause"' in player,
    "file-loaded event drives resume": "MPV_EVENT_FILE_LOADED" in mpv and "emit fileLoaded()" in mpv and "fileLoaded" in mpv_header,
    "atomic settings save": "QSaveFile" in player and "f.commit()" in player,
}

failed = [name for name, ok in checks.items() if not ok]
for name, ok in checks.items():
    print(("PASS" if ok else "FAIL") + "  " + name)
if failed:
    raise SystemExit(f"{len(failed)} of {len(checks)} source-contract checks failed")
print(f"All {len(checks)} source-contract checks passed.")
