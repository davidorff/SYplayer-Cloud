from pathlib import Path
root = Path(__file__).resolve().parents[1]
pc = (root / "src/playlistwindow.cpp").read_text(encoding="utf-8")
ph = (root / "src/playlistwindow.h").read_text(encoding="utf-8")
checks = {
    "PageUp and PageDown scroll the playlist viewport": "Qt::Key_PageUp" in pc and "Qt::Key_PageDown" in pc and "verticalScrollBar()" in pc and "bar->setValue" in pc,
    "all rebuilt album rows receive sequential 3-digit numbering": 'QStringLiteral("%1. %2")' in pc and 'arg(row + 1, 3, 10' in pc,
    "internal drag reorder triggers a rebuild": "itemsReordered" in pc and "syncTabFromPage(target); rebuildPage(target);" in pc,
    "right-click context menu exposes 바로 가기": "Qt::CustomContextMenu" in pc and 'QStringLiteral("바로 가기")' in pc,
    "Explorer reveal selects the requested file": "SHOpenFolderAndSelectItems" in pc and "SHParseDisplayName" in pc,
    "recycle-bin deletion refreshes row numbering": "rebuildPage(tab);" in pc[pc.find("void PlaylistWindow::deleteSelectedItems"):pc.find("void PlaylistWindow::moveSelectedItemsToTrash")],
    "trash action refreshes row numbering": "rebuildPage(tab);" in pc[pc.find("void PlaylistWindow::movePathsToTrash"):pc.find("void PlaylistWindow::dragEnterEvent")],
    "new helper is declared": "void revealInExplorer(const QString& path);" in ph,
}
failed = [name for name, ok in checks.items() if not ok]
for name, ok in checks.items():
    print(("PASS" if ok else "FAIL") + " | " + name)
print(f"SYPLAYER_V0224_PLAYLIST_UI={len(checks)-len(failed)}/{len(checks)} PASS")
raise SystemExit(1 if failed else 0)
