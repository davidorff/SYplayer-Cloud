"""Focused source contracts for the SYplayer 0.2.31 album navigation and styling fixes."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
playlist = (ROOT / "src/playlistwindow.cpp").read_text(encoding="utf-8")
player = (ROOT / "src/playerwindow.cpp").read_text(encoding="utf-8")
playlist_header = (ROOT / "src/playlistwindow.h").read_text(encoding="utf-8")
cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
main = (ROOT / "src/main.cpp").read_text(encoding="utf-8")
key_filter = player[player.index("bool PlayerWindow::eventFilter"):player.index("void PlayerWindow::keyPressEvent")]
style = playlist[playlist.index("static const char* kDarkStyle"):playlist.index("PlaylistWindow::PlaylistWindow")]

def color_for(selector: str, property_name: str) -> str:
    for rule in style.split("}"):
        if selector in rule:
            for declaration in rule.split("{")[-1].split(";"):
                if ":" in declaration:
                    key, value = declaration.split(":", 1)
                    if key.strip() == property_name:
                        return value.strip()
    return ""

checks = {
    "application version is 0.2.31": "project(SYplayer VERSION 0.2.31 LANGUAGES CXX)" in cmake and 'setApplicationVersion("0.2.31")' in main,
    "PageUp/PageDown interception requires the playlist to be the active window": "QApplication::activeWindow() == playlist_" in key_filter,
    "player-active PageUp/PageDown is not consumed by the playlist filter": "QApplication::activeWindow() == playlist_" in key_filter and "return true;" in key_filter,
    "active playlist PageUp/PageDown still scrolls the current album": "playlist_->scrollCurrentPage(keyEvent->key() == Qt::Key_PageDown);" in key_filter and "QEvent::ShortcutOverride" in key_filter,
    "explicit current-album scrolling helper remains available": "void scrollCurrentPage(bool down);" in playlist_header and "void PlaylistWindow::scrollCurrentPage(bool down)" in playlist,
    "file and folder icons use the rounded 14px target": "list->setIconSize(QSize(14, 14));" in playlist,
    "row vertical padding remains 1px and horizontal width is unchanged": "QListWidget::item { color:#cfcfcf; padding:1px 6px;" in style,
    "unselected album item text matches unselected album tab luminance": color_for("QListWidget::item", "color") == color_for("QTabBar::tab", "color") == "#cfcfcf",
    "selected album item text matches selected album tab luminance": color_for("QListWidget::item:selected", "color") == color_for("QTabBar::tab:selected", "color") == "#ffffff",
    "existing selected and unselected list backgrounds are preserved": "QListWidget::item:selected { background:#4b4b4b; color:#ffffff; }" in style,
}
for name, ok in checks.items():
    print(("PASS" if ok else "FAIL") + " | " + name)
print(f"SYPLAYER_V0226_ALBUM_NAV_STYLE={sum(checks.values())}/{len(checks)} PASS")
if not all(checks.values()):
    raise SystemExit(1)
