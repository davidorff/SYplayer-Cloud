"""Static source contracts for SYplayer 0.2.35 seek OSD and multi-file LSR IPC."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
main = (ROOT / "src/main.cpp").read_text(encoding="utf-8")
mpv_h = (ROOT / "src/mpvengine.h").read_text(encoding="utf-8")
mpv = (ROOT / "src/mpvengine.cpp").read_text(encoding="utf-8")
player_h = (ROOT / "src/playerwindow.h").read_text(encoding="utf-8")
player = (ROOT / "src/playerwindow.cpp").read_text(encoding="utf-8")

shortcuts = player[player.index("void PlayerWindow::createShortcutActions"):
                   player.index("bool PlayerWindow::playbackShortcutAllowed")]
offset = player[player.index("void PlayerWindow::seekByOffset"):
                player.index("void PlayerWindow::updateTitle")]
actual_osd = player[player.index("void PlayerWindow::updateSeekOsdActual"):
                    player.index("void PlayerWindow::seekByOffset")]
batch_start = player.index("QString PlayerWindow::addExternalFilesToDefaultAlbum")
batch_open = player.index("{", batch_start)
batch_depth = 0
batch_end = batch_open
for batch_end in range(batch_open, len(player)):
    if player[batch_end] == "{":
        batch_depth += 1
    elif player[batch_end] == "}":
        batch_depth -= 1
        if batch_depth == 0:
            batch_end += 1
            break
batch_add = player[batch_start:batch_end]
request_handler = main[main.index("auto handleRequest"):
                       main.index("QLocalServer server")]
cli_parser = main[main.index("QStringList addPaths;"):
                  main.index("const QString appLocalDir")]

checks = {
    "CMake and application version are 0.2.35":
        "project(SYplayer VERSION 0.2.35 LANGUAGES CXX)" in cmake
        and 'setApplicationVersion("0.2.35")' in main,

    "relative seek remains explicit relative+keyframes":
        '''void MpvEngine::seekRelative(double seconds) { command({"seek", QString::number(seconds, 'f', 3), "relative+keyframes"}); }''' in mpv,

    "absolute seek remains absolute exact":
        '''void MpvEngine::seekAbsolute(double seconds) { command({"seek", QString::number(seconds, 'f', 3), "absolute", "exact"}); }''' in mpv,

    "all four 5s/10s shortcuts retain shared keyframe route":
        'seekByOffset(-5);' in shortcuts
        and 'seekByOffset(5);' in shortcuts
        and 'seekByOffset(-10);' in shortcuts
        and 'seekByOffset(10);' in shortcuts
        and offset.count("mpv_.seekRelative(seconds);") == 1,

    "MPV playback restart event is surfaced through MpvEngine":
        "constexpr int MPV_EVENT_PLAYBACK_RESTART = 21;" in mpv
        and "event->eventId == MPV_EVENT_PLAYBACK_RESTART" in mpv
        and "emit playbackRestarted();" in mpv
        and "void playbackRestarted();" in mpv_h,

    "actual OSD update is guarded by relative-seek state and reads MPV time-pos":
        "seekOsdAwaitingActual_" in player_h
        and "seekOsdDirection_" in player_h
        and "MpvEngine::playbackRestarted" in player
        and "const double actualPosition = mpv_.timePosition();" in player
        and "updateSeekOsdActual(actualPosition);" in player,

    "actual OSD formatter does not change the logical coalescing target":
        "formatTime(actual)" in actual_osd
        and "pendingSeekTarget_ =" not in actual_osd,

    "rapid relative seeks retain pending target accumulation":
        "const double base = pendingSeekTarget_ >= 0.0 ? pendingSeekTarget_ : mpv_.timePosition();" in offset
        and "pendingSeekTarget_ = clamped;" in player,

    "OSD waits for seek completion and then shows the actual landing time":
        "osdTimer_.start(seekOsdAwaitingActual_ ? 5000 : 1300);" in player
        and "osd_->show();" in actual_osd
        and "seekOsdAwaitingActual_ = false;" in actual_osd
        and "osdTimer_.start(1300);" in actual_osd,

    "OSD timeout clears seek-completion state and hides the overlay":
        "seekOsdAwaitingActual_ = false;" in player
        and "osd_->hide();" in player,

    "absolute seek bar remains on exact seek and clears relative OSD wait":
        "mpv_.seekAbsolute(target);" in player[player.index("void PlayerWindow::seekReleased"):player.index("void PlayerWindow::setVolumeFromSlider")]
        and "seekOsdAwaitingActual_ = false;" in player[player.index("void PlayerWindow::seekReleased"):player.index("void PlayerWindow::setVolumeFromSlider")],

    "resume position remains absolute exact and clears relative OSD wait":
        "mpv_.seekAbsolute(target);" in player[player.index("void PlayerWindow::applyPendingResumePosition"):player.index("void PlayerWindow::handlePlaybackEnded")]
        and "seekOsdAwaitingActual_ = false;" in player[player.index("void PlayerWindow::applyPendingResumePosition"):player.index("void PlayerWindow::handlePlaybackEnded")],

    "command line accumulates repeated --lsr-add paths and following paths":
        "QStringList addPaths;" in cli_parser
        and 'args[i] == QStringLiteral("--lsr-add")' in cli_parser
        and "addPaths << args[++i];" in cli_parser
        and "while (i + 1 < args.size()" in cli_parser,

    "request idempotency is scoped to the whole path batch, not only request ID":
        "requestCacheKey(const QString& requestId, const QStringList& paths)" in main
        and "requestCacheKey(requestId, paths)" in main,

    "one JSON IPC batch contains the full paths array":
        "QJsonArray requestPaths;" in main
        and 'QStringLiteral("paths"), requestPaths' in main
        and "forwardToPrimary(request, &response)" in main,

    "primary-startup path uses the same batch payload":
        "primary_startup_add" in main
        and main.count('QStringLiteral("paths"), requestPaths') >= 2,

    "IPC server reads paths array and preserves legacy scalar path":
        'request.value(QStringLiteral("paths")).toArray()' in request_handler
        and 'request.value(QStringLiteral("path")).toString()' in request_handler
        and "paths.value(0)" in request_handler,

    "plural playlist API accepts all validated paths in one call":
        "addExternalFilesToDefaultAlbum(const QStringList& paths" in player_h
        and "playlist_->addFilesToDefaultAlbum(validPaths);" in batch_add
        and batch_add.count("playlist_->addFilesToDefaultAlbum(") == 1,

    "singular playlist API remains backward compatible":
        "return addExternalFilesToDefaultAlbum({path}, nullptr, nullptr, albumId, albumName);" in player,

    "batch normalizes, validates, de-duplicates, and reports rejected inputs":
        "QFileInfo info(normalized);" in batch_add
        and "seenPaths.contains(comparisonKey)" in batch_add
        and "PARTIAL_SUCCESS" in batch_add
        and 'QStringLiteral("rejected_paths")' in request_handler,

    "batch settings are saved once after the complete playlist add":
        "playlist_->addFilesToDefaultAlbum(validPaths);" in player
        and 'if (!saveSettings()) return QStringLiteral("PLAYLIST_ERROR");' in player,

    "partial batches are treated as successful and cached":
        'QStringLiteral("PARTIAL_SUCCESS")' in request_handler
        and 'QStringLiteral("SUCCESS")' in request_handler,

    "responses expose accepted and rejected counts":
        'QStringLiteral("accepted_paths")' in request_handler
        and 'QStringLiteral("rejected_paths")' in request_handler
        and 'QStringLiteral("accepted_count")' in request_handler
        and 'QStringLiteral("rejected_count")' in request_handler,
}

for label, ok in checks.items():
    print(("PASS" if ok else "FAIL") + " | " + label)
print(f"SYPLAYER_V0235_SEEK_OSD_MULTI_ADD={sum(checks.values())}/{len(checks)} PASS")
if not all(checks.values()):
    raise SystemExit(1)
