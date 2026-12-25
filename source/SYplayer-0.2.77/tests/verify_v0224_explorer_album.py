from pathlib import Path

root = Path(__file__).resolve().parents[1]
pc = (root / "src/playlistwindow.cpp").read_text(encoding="utf-8")
ph = (root / "src/playlistwindow.h").read_text(encoding="utf-8")
pw = (root / "src/playerwindow.cpp").read_text(encoding="utf-8")
cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
checks = {
    "album model persists explorer mode and current path": "bool explorerMode = false;" in ph and "QString explorerPath;" in ph and '["explorerMode"].toBool(false)' in pw and '["explorerPath"].toString()' in pw,
    "new album dialog has Explorer-format checkbox": "탐색기 형식으로" in pc and "QCheckBox" in pc,
    "Explorer checkbox is aligned to the right": "row->addWidget(explorerCheck, 0, Qt::AlignRight)" in pc,
    "folder chooser supports drive and network navigation": "QFileDialog::getExistingDirectory" in pc and "QDir::homePath()" in pc,
    "current folder enumeration runs asynchronously": "QtConcurrent::run([path]()" in pc and "QFutureWatcher<QFileInfoList>" in pc,
    "only current directory is enumerated, without recursive traversal": "dir.entryInfoList(QDir::AllEntries" in pc and "QDirIterator::Subdirectories" not in pc[pc.find("void PlaylistWindow::scanExplorerFolder"):pc.find("void PlaylistWindow::addTab")],
    "visited folder contents are cached": "explorerFolderCache_.contains(cacheKey)" in pc and "explorerFolderCache_.insert(cacheKey, entries)" in pc,
    "folder and media file icons are provided": "QFileIconProvider icons;" in pc and "icons.icon(info)" in pc,
    "parent folder is displayed only when available": "if (current.cdUp())" in pc and 'QStringLiteral("%1. ..")' in pc,
    "parent item uses the same positional numbering sequence": "list->count() + 1, 3, 10" in pc and "001. .." not in pc,
    "folders and supported media files are displayed": "if (!info.isDir() && !isSupportedMediaPath" in pc,
    "double click navigates into folders": 'kind == QStringLiteral("directory")' in pc and "tabs_[tab].explorerPath = QFileInfo(path).absoluteFilePath()" in pc,
    "double click plays media files": 'kind == QStringLiteral("file")' in pc and "emit playRequested(path)" in pc,
    "Qt Concurrent module is linked": "COMPONENTS Widgets Network Concurrent" in cmake and "Qt6::Concurrent" in cmake,
    "F5 requests an Explorer folder refresh": "Qt::Key_F5" in pc and "refreshRequested" in pc,
    "F5 invalidates the current folder cache before rebuilding": "explorerFolderCache_.remove(cacheKey)" in pc and "refreshRequested" in pc,
    "duplicate in-flight scans for the same album folder are suppressed": "explorerScanPendingPath_" in pc and "explorerScanPendingGeneration_" in pc,
    "scan completion is generation-checked before updating the view": "explorerScanGeneration_.value(albumId) != generation" in pc,
    "inactive Explorer scans do not overwrite the active status label": "if (tabIndex == currentTabIndex())" in pc,
}
failed = [name for name, ok in checks.items() if not ok]
for name, ok in checks.items():
    print(("PASS" if ok else "FAIL") + " | " + name)
print(f"SYPLAYER_V0224_EXPLORER={len(checks)-len(failed)}/{len(checks)} PASS")
raise SystemExit(1 if failed else 0)
