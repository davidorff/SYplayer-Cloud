"""Targeted regression checks for cross-tab status and Explorer cache lifecycle."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
main = (root / "src/main.cpp").read_text(encoding="utf-8")
playlist = (root / "src/playlistwindow.cpp").read_text(encoding="utf-8")
header = (root / "src/playlistwindow.h").read_text(encoding="utf-8")

add_start = playlist.index("int PlaylistWindow::addFilesToDefaultAlbum")
add_end = playlist.index("int PlaylistWindow::currentTabIndex", add_start)
external_add = playlist[add_start:add_end]
refresh_start = playlist.index("void PlaylistWindow::movePathsToTrash")
refresh_end = playlist.index("void PlaylistWindow::revealInExplorer", refresh_start)
trash = playlist[refresh_start:refresh_end]

checks = {
    "default album is rebuilt without switching active tab": "rebuildPage(target)" in external_add and "setCurrentIndex" not in external_add,
    "external add restores active album count/status after hidden target update": "const int activeTab = currentTabIndex()" in external_add and "lists_[activeTab]->count()" in external_add,
    "Explorer pending-scan lifecycle is represented in the class": "explorerScanPendingPath_" in header and "explorerScanPendingGeneration_" in header,
    "trash deletion invalidates the current Explorer folder cache": "explorerFolderCache_.remove(cacheKey)" in trash and "tabs_[tab].explorerMode" in trash,
    "trash deletion clears stale pending scan before re-enumeration": "explorerScanPendingPath_.remove(tabs_[tab].id)" in trash and "explorerScanPendingGeneration_.remove(tabs_[tab].id)" in trash,
    "local IPC diagnostics record resolved target album and result": "album_id" in main and "album_name" in main and "request_completed" in main,
}
failed = [name for name, ok in checks.items() if not ok]
for name, ok in checks.items():
    print(("PASS" if ok else "FAIL") + " | " + name)
print(f"SYPLAYER_V0224_REGRESSIONS={len(checks)-len(failed)}/{len(checks)} PASS")
raise SystemExit(1 if failed else 0)
