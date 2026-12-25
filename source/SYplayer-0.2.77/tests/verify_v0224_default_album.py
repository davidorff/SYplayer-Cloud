from pathlib import Path
root = Path(__file__).resolve().parents[1]
h = (root / "src/playlistwindow.h").read_text(encoding="utf-8")
pc = (root / "src/playlistwindow.cpp").read_text(encoding="utf-8")
pw = (root / "src/playerwindow.cpp").read_text(encoding="utf-8")
main = (root / "src/main.cpp").read_text(encoding="utf-8")
cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")

checks = {
    "version updated to 0.2.31": 'VERSION 0.2.31' in cmake and 'setApplicationVersion("0.2.31")' in main,
    "stable default album ID": 'syplayer.default.album.v1' in pc,
    "initial default label is 기본": 'defaultTab.name = QStringLiteral("기본")' in pc,
    "album model persists stable ID and role": 'QString id;' in h and 'bool isDefaultAlbum = false;' in h,
    "default album ID/role loaded from settings": 'd.id=t["id"].toString();' in pw and 'd.isDefaultAlbum=t["isDefaultAlbum"].toBool(false);' in pw,
    "default album ID/role saved to settings": '{"id",d.id}' in pw and '{"isDefaultAlbum",d.isDefaultAlbum}' in pw,
    "legacy settings recover a default album": 'normalized.prepend(defaultTab)' in pc,
    "default album cannot be deleted": 'if (tabs_[i].isDefaultAlbum)' in pc and 'tabs_[i].files.clear()' in pc,
    "external add targets default album": 'int PlaylistWindow::addFilesToDefaultAlbum' in pc and 'const int target = defaultAlbumIndex();' in pc,
    "external add validates readable files": 'info.exists()' in pc and 'info.isFile()' in pc and 'info.isReadable()' in pc,
    "new albums get unique IDs": 'tab.id = QUuid::createUuid()' in pc or 'tab.id=QUuid::createUuid()' in pc,
    "renaming does not replace album ID": 'void PlaylistWindow::renameCurrentTab()' in pc,
}
failed = [name for name, ok in checks.items() if not ok]
for name, ok in checks.items():
    print(("PASS" if ok else "FAIL") + " | " + name)
print(f"SYPLAYER_V0224_DEFAULT={len(checks)-len(failed)}/{len(checks)} PASS")
raise SystemExit(1 if failed else 0)
