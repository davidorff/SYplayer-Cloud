"""Focused source-contract checks for final 0.2.24 completion fixes.
These checks inspect source contracts; they do not replace MSVC or Windows runtime tests.
"""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
def read(name):
    return (ROOT / name).read_text(encoding="utf-8")

main = read("src/main.cpp")
player = read("src/playerwindow.cpp")
player_h = read("src/playerwindow.h")
playlist = read("src/playlistwindow.cpp")
cmake = read("CMakeLists.txt")

external = player[player.index('QString PlayerWindow::addExternalFileToDefaultAlbum'):player.index('bool PlayerWindow::saveSettings')]
save = player[player.index('bool PlayerWindow::saveSettings'):]
reveal = playlist[playlist.index('static bool activateExistingExplorerFolder'):playlist.index('void PlaylistWindow::revealInExplorer')]
normal_rebuild = playlist[playlist.index('void PlaylistWindow::rebuildPage'):playlist.index('void PlaylistWindow::populateExplorerList')]

checks = {
    "default album ID remains independent from its label": 'syplayer.default.album.v1' in playlist and 'isDefaultAlbum' in playlist,
    "initial default album label is 기본": 'defaultTab.name = QStringLiteral("기본")' in playlist,
    "external success follows durable settings commit": 'if (!saveSettings()) return QStringLiteral("PLAYLIST_ERROR")' in external,
    "settings writer returns commit result": 'bool PlayerWindow::saveSettings()' in save and 'return f.commit();' in save,
    "request cache sync failure does not return success": 'cacheStatus != QSettings::NoError' in main and 'QStringLiteral("INTERNAL_ERROR")' in main,
    "forwarding validates returned request ID": 'response_request_id' in main and 'responseId != requestId' in main,
    "forwarding waits through slow initialization": 'responseTimer.elapsed() < 60000' in main,
    "regular album rows use Shell file-type icons": 'QFileIconProvider fileIcons;' in normal_rebuild and 'fileIcons.icon(info)' in normal_rebuild,
    "regular album rows retain three digit position numbers": 'arg(row + 1, 3, 10, QChar(\'0\'))' in normal_rebuild,
    "Explorer folder windows are enumerated": 'IShellWindows' in reveal and 'get_Count(&windowCount)' in reveal,
    "Explorer folder URL is compared to target folder": 'get_LocationURL' in reveal and 'normalizedExplorerPath(openedFolder) == targetFolder' in reveal,
    "matching Explorer window is activated and reused": 'SetForegroundWindow(hwnd)' in reveal and 'foundExisting = true' in reveal,
    "matching view attempts file selection": 'IShellFolderViewDual' in reveal and 'SelectItem(&selectedItem' in reveal,
    "existing Explorer window returns before opening another": 'if (activateExistingExplorerFolder(folderPath, info.fileName())) return;' in playlist,
    "new Explorer window only used when no match exists": 'SHOpenFolderAndSelectItems(folderPidl, 1, &child, 0)' in playlist,
    "OLE Automation library is linked": 'oleaut32' in cmake,
}

failed = []
for label, ok in checks.items():
    print(("PASS" if ok else "FAIL") + " | " + label)
    if not ok:
        failed.append(label)
if failed:
    raise SystemExit(f"{len(failed)}/{len(checks)} failed: {failed}")
print(f"SYPLAYER_V0224_COMPLETION={len(checks)}/{len(checks)} PASS")
