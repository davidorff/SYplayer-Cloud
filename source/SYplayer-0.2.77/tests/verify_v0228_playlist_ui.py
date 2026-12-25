"""Focused source contracts for SYplayer 0.2.31 playlist/player bar changes.

These source contracts verify the intended wiring. They do not replace an
interactive Windows desktop test of drag/drop, focus, or rendering.
"""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
playlist = (ROOT / "src/playlistwindow.cpp").read_text(encoding="utf-8")
playlist_header = (ROOT / "src/playlistwindow.h").read_text(encoding="utf-8")
player = (ROOT / "src/playerwindow.cpp").read_text(encoding="utf-8")
player_header = (ROOT / "src/playerwindow.h").read_text(encoding="utf-8")
cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
main = (ROOT / "src/main.cpp").read_text(encoding="utf-8")

style = playlist[playlist.index("static const char* kDarkStyle"):playlist.index("PlaylistWindow::PlaylistWindow")]
create_page = playlist[playlist.index("QWidget* PlaylistWindow::createPage"):playlist.index("void PlaylistWindow::syncTabFromPage")]
add_files = playlist[playlist.index("void PlaylistWindow::addFiles"):playlist.index("void PlaylistWindow::selectPath")]
menu_block = player[player.index('auto* menu=new QToolButton(titleBar_)'):player.index('outer->addWidget(titleBar_)')]
controls_block = player[player.index('controlsWidget_=new QWidget(root)'):player.index('auto* menuPopup=new QMenu(menu)')]
options_block = player[player.index('auto* optionsMenu = menuPopup->addMenu("옵션")'):player.index('menuPopup->addSeparator();menuPopup->addAction("단축키 설정"')]

checks = {
    "CMake and runtime app version are 0.2.31": (
        "project(SYplayer VERSION 0.2.31 LANGUAGES CXX)" in cmake
        and 'setApplicationVersion("0.2.31")' in main
    ),
    "external drop reports a row computed from the pointer's vertical position": (
        "void filesDropped(const QStringList& paths, int insertRow);" in playlist
        and "e->position().toPoint()" in playlist
        and "visualItemRect(targetItem)" in playlist
        and "targetRect.center().y()" in playlist
        and "emit filesDropped(paths, insertRow);" in playlist
    ),
    "drop callback routes the insertion row into addFiles": "addFiles(files, target, insertRow);" in create_page,
    "addFiles inserts at the requested row and preserves duplicate prevention": (
        "void addFiles(const QStringList& files, int targetTab = -1, int insertRow = -1);" in playlist_header
        and "tabs_[index].files.insert(insertion, absolutePath);" in add_files
        and "tabs_[index].files.contains(absolutePath, Qt::CaseInsensitive)" in add_files
    ),
    "playlist context menu includes filename copy to system clipboard": (
        'menu.addAction(QStringLiteral("파일명 복사"))' in playlist
        and "QGuiApplication::clipboard()->setText(QFileInfo(path).fileName())" in playlist
    ),
    "wheel event is handled by playlist list and triggers activation": (
        "void wheelEvent(QWheelEvent* e) override" in playlist
        and "emit wheelScrolled();" in playlist
        and "activateWindow();" in create_page
        and "emit windowActivatedByUser();" in create_page
    ),
    "playlist vertical scrollbar track uses reference dark color": (
        "QListWidget QScrollBar:vertical { background:#0A0A0A; width:10px; margin:0px; border:0px; }" in style
    ),
    "playlist vertical scrollbar handle and dark outline use reference colors": (
        "QListWidget QScrollBar::handle:vertical { background:#333333; border:1px solid #161618; min-height:22px; }" in style
    ),
    "scrollbar width and minimum handle height remain unchanged": "width:10px" in style and "min-height:22px" in style,
    "player title name is SYplayer and arrow is a separate small adjacent label": (
        'QLabel(QStringLiteral("SYplayer"), menu)' in menu_block
        and 'QLabel(QStringLiteral("▼"), menu)' in menu_block
        and 'font-size:7px' in menu_block
        and 'setSpacing(2)' in menu_block
        and 'QToolButton::menu-indicator { image:none; width:0px; }' in menu_block
        and 'SYplayer  ▼' not in menu_block
        and "⌄" not in menu_block
    ),
    "playlist button is removed from title bar and placed at the former fullscreen position": (
        "playlistButton_" not in menu_block
        and "playlistButton_=new QToolButton(controlsWidget_)" in controls_block
        and "row->addWidget(playlistButton_)" in controls_block
        and "전체화면" not in controls_block
    ),
    "diamond pin button is removed from the player title bar": "◆" not in player and "auto* pin=" not in player,
    "always-on-top remains available as an option-menu toggle": (
        'optionsMenu->addAction(QStringLiteral("항상 위"))' in options_block
        and "setCheckable(true)" in options_block
        and "setWindowFlag(Qt::WindowStaysOnTopHint, enabled)" in options_block
        and "QMenu::aboutToShow" in options_block
        and "QSignalBlocker blocker(alwaysOnTopAction)" in options_block
    ),
    "fullscreen remains available in the menu and existing keyboard shortcut": (
        'menuPopup->addAction("전체화면",this,&PlayerWindow::toggleFullscreen)' in player
        and 'add("fullscreen"' in player
    ),
    "no filename letter-spacing/word-spacing adjustment was added": (
        "letter-spacing" not in playlist and "word-spacing" not in playlist
    ),
    "fullscreen button member is removed after moving playlist into its place": (
        "fullscreenButton_" not in player_header and "fullscreenButton_" not in player
    ),
}

for name, ok in checks.items():
    print(("PASS" if ok else "FAIL") + " | " + name)
print(f"SYPLAYER_V0228_PLAYLIST_UI={sum(checks.values())}/{len(checks)} PASS")
if not all(checks.values()):
    raise SystemExit(1)
