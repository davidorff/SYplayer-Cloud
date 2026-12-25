"""Static source contracts for SYplayer 0.2.36 per-file resume positions."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
main = (ROOT / "src/main.cpp").read_text(encoding="utf-8")
header = (ROOT / "src/playerwindow.h").read_text(encoding="utf-8")
player = (ROOT / "src/playerwindow.cpp").read_text(encoding="utf-8")

def function_body(source: str, marker: str) -> str:
    pos = source.index(marker)
    brace = source.index("{", pos)
    depth = 0
    for end in range(brace, len(source)):
        if source[end] == "{":
            depth += 1
        elif source[end] == "}":
            depth -= 1
            if depth == 0:
                return source[pos:end + 1]
    raise AssertionError(f"unclosed function: {marker}")

load = function_body(player, "void PlayerWindow::loadPath(")
capture = function_body(player, "void PlayerWindow::captureLastPlaybackPosition(")
key = function_body(player, "QString PlayerWindow::playbackPositionKey(")
save = function_body(player, "PlayerWindow::saveSettings(")
restore = function_body(player, "PlayerWindow::restoreSettings(")
close = function_body(player, "PlayerWindow::closeCurrentMedia(")
toggle_start = player.index('rememberPositionAction_ = optionsMenu->addAction')
toggle_end = player.index('auto* alwaysOnTopAction', toggle_start)
toggle = player[toggle_start:toggle_end]

checks = {
    "CMake and application version are 0.2.36":
        "project(SYplayer VERSION 0.2.36 LANGUAGES CXX)" in cmake
        and 'setApplicationVersion("0.2.36")' in main,
    "per-file map is stored in PlayerWindow":
        "QMap<QString, double> playbackPositions_;" in header,
    "path keys are absolute, separator-normalized and case-insensitive":
        "QFileInfo(path).absoluteFilePath()" in key
        and "QDir::fromNativeSeparators" in key
        and "toCaseFolded()" in key,
    "capture writes guarded resume target into the matching file entry":
        "resumeSeekGuardTarget_ >= 0.0" in capture
        and "playbackPositions_.insert(positionKey, lastPlaybackPosition_);" in capture,
    "capture writes actual current time and resets nearly finished files to zero":
        "mpv_.timePosition()" in capture
        and "pos >= duration - 3.0" in capture
        and "playbackPositions_.insert(positionKey, lastPlaybackPosition_);" in capture,
    "switching files checkpoints the outgoing item before current path changes":
        load.index("captureLastPlaybackPosition();") < load.index("currentPath_=path;")
        and "if (loaded_ && !currentPath_.isEmpty()) captureLastPlaybackPosition();" in load,
    "incoming media resumes from its own map entry":
        "playbackPositions_.contains(positionKey)" in load
        and "playbackPositions_.value(positionKey)" in load
        and "pendingResumePosition_" in load,
    "legacy single-file last position remains a fallback":
        "hasLegacyLastPosition = sameAsLast" in load
        and "lastPlaybackPosition_" in load,
    "switching to a file without a saved position does not clear other entries":
        "lastPlaybackPosition_ = pendingResumePosition_ >= 0.0 ? pendingResumePosition_ : 0.0;" in load
        and "playbackPositions_.clear()" not in load,
    "close still captures before stopping and clearing media":
        close.index("captureLastPlaybackPosition();") < close.index("mpv_.stop()")
        and close.index("captureLastPlaybackPosition();") < close.index("currentPath_.clear();"),
    "settings save serializes the complete per-file map":
        'o["playbackPositions"] = savedPlaybackPositions;' in save
        and "playbackPositions_.cbegin()" in save
        and "playbackPositions_.cend()" in save,
    "settings restore loads and validates saved positions":
        'o["playbackPositions"].toObject()' in restore
        and "std::isfinite(position)" in restore
        and "playbackPositions_.insert(it.key().toCaseFolded(), position);" in restore,
    "legacy setting pair migrates when no per-file key exists":
        "legacyKey = playbackPositionKey(lastPlayedPath_)" in restore
        and "playbackPositions_.insert(legacyKey, lastPlaybackPosition_);" in restore,
    "disabling remember option clears saved map":
        "playbackPositions_.clear();" in toggle,
    "0.2.35 position restore and exact resume seek path remain":
        "mpv_.seekAbsolute(target);" in player
        and "resumePositionReady_" in player
        and "applyPendingResumePosition();" in player,
}

for label, ok in checks.items():
    print(("PASS" if ok else "FAIL") + " | " + label)
print(f"SYPLAYER_V0236_PER_FILE_RESUME={sum(checks.values())}/{len(checks)} PASS")
if not all(checks.values()):
    raise SystemExit(1)
