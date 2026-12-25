from pathlib import Path
root = Path(__file__).resolve().parents[1]
main = (root / "src/main.cpp").read_text(encoding="utf-8")
ph = (root / "src/playerwindow.h").read_text(encoding="utf-8")
pc = (root / "src/playerwindow.cpp").read_text(encoding="utf-8")
cm = (root / "CMakeLists.txt").read_text(encoding="utf-8")
checks = {
    "single-instance lock is used": "QLockFile instanceLock" in main and "tryLock(0)" in main,
    "IPC server has stable name": "SYplayer.Desktop.Player.v1" in main,
    "orphan endpoint cleanup occurs only after lock acquisition": main.find("if (!instanceLock.tryLock(0))") < main.find("QLocalServer::removeServer"),
    "legacy --lsr-add argument is parsed": 'args[i] == QStringLiteral("--lsr-add")' in main,
    "optional request ID is accepted": 'args[i] == QStringLiteral("--request-id")' in main,
    "secondary process forwards to existing instance": "forwardToPrimary(request, &response)" in main,
    "startup initializes server before player": main.find("server.listen(kServerName)") < main.find("PlayerWindow player"),
    "response includes final result and target album": '"result"' in main and '"album_id"' in main and '"album_name"' in main,
    "request IDs are cached for idempotency": "external-request-cache.ini" in main and 'DUPLICATE_REQUEST' in main,
    "file add is routed to stable default album": "addExternalFileToDefaultAlbum" in main and "addFilesToDefaultAlbum" in pc,
    "active album is not switched by external API": "tabWidget_->setCurrentIndex" not in pc[pc.find("int PlaylistWindow::addFilesToDefaultAlbum"):pc.find("void PlaylistWindow::selectPath")],
    "Qt Network module is linked": "COMPONENTS Widgets Network" in cm and "Qt6::Network" in cm,
    "JSON Lines diagnostic logger exists": "void logIpc(" in main and 'external-ipc.log' in main and 'Qt::ISODateWithMs' in main,
    "diagnostic log rotates at a bounded size": "5 * 1024 * 1024" in main and 'QStringLiteral(".1")' in main,
    "secondary forwarding failures are logged": "ipc_forward_connect_failed" in main and "ipc_forward_write_failed" in main and "ipc_forward_timeout" in main,
    "primary server startup and failures are logged": "ipc_server_listening" in main and "ipc_server_listen_failed" in main,
    "request ID, file path, validation and final result are logged": "request_received" in main and "request_path_validation" in main and "request_completed" in main,
    "oversized IPC request is rejected": "1024 * 1024" in main and "request_too_large" in main,
}
failed = [name for name, ok in checks.items() if not ok]
for name, ok in checks.items():
    print(("PASS" if ok else "FAIL") + " | " + name)
print(f"SYPLAYER_V0224_IPC={len(checks)-len(failed)}/{len(checks)} PASS")
raise SystemExit(1 if failed else 0)
