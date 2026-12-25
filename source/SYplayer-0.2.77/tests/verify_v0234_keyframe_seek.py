"""Source contracts for SYplayer 0.2.34 explicit keyframe-priority 5s/10s seeking."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
main = (ROOT / "src/main.cpp").read_text(encoding="utf-8")
mpv = (ROOT / "src/mpvengine.cpp").read_text(encoding="utf-8")
player = (ROOT / "src/playerwindow.cpp").read_text(encoding="utf-8")

shortcuts = player[player.index("void PlayerWindow::createShortcutActions"):
                   player.index("bool PlayerWindow::playbackShortcutAllowed")]
offset = player[player.index("void PlayerWindow::seekByOffset"):
                player.index("void PlayerWindow::updateTitle")]

checks = {
    "CMake and app version are 0.2.34":
        "project(SYplayer VERSION 0.2.34 LANGUAGES CXX)" in cmake
        and 'setApplicationVersion("0.2.34")' in main,

    "relative seeking explicitly combines relative and keyframes":
        '''void MpvEngine::seekRelative(double seconds) { command({"seek", QString::number(seconds, 'f', 3), "relative+keyframes"}); }''' in mpv,

    "the old implicit relative-only seek is absent":
        '''void MpvEngine::seekRelative(double seconds) { command({"seek", QString::number(seconds, 'f', 3), "relative"}); }''' not in mpv,

    "absolute seeking remains exact and unchanged":
        '''void MpvEngine::seekAbsolute(double seconds) { command({"seek", QString::number(seconds, 'f', 3), "absolute", "exact"}); }''' in mpv,

    "5-second backward shortcut uses the shared offset path":
        'add("seekBack","5초 뒤로",QKeySequence(Qt::Key_Left),[this]{seekByOffset(-5);});' in shortcuts,

    "5-second forward shortcut uses the shared offset path":
        'add("seekForward","5초 앞으로",QKeySequence(Qt::Key_Right),[this]{seekByOffset(5);});' in shortcuts,

    "10-second backward shortcut uses the shared offset path":
        'add("seekBack10","10초 뒤로",QKeySequence(QStringLiteral("Shift+Left")),[this]{seekByOffset(-10);});' in shortcuts,

    "10-second forward shortcut uses the shared offset path":
        'add("seekForward10","10초 앞으로",QKeySequence(QStringLiteral("Shift+Right")),[this]{seekByOffset(10);});' in shortcuts,

    "all four shortcuts reach the shared MPV relative-seek call":
        offset.count("mpv_.seekRelative(seconds);") == 1
        and player.count("mpv_.seekRelative(") == 1,
}

for label, ok in checks.items():
    print(("PASS" if ok else "FAIL") + " | " + label)
print(f"SYPLAYER_V0234_KEYFRAME_SEEK={sum(checks.values())}/{len(checks)} PASS")
if not all(checks.values()):
    raise SystemExit(1)
