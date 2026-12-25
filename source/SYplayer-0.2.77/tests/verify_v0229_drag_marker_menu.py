"""Focused source contracts for the SYplayer 0.2.31 drag marker and menu arrow."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
playlist = (ROOT / "src/playlistwindow.cpp").read_text(encoding="utf-8")
player = (ROOT / "src/playerwindow.cpp").read_text(encoding="utf-8")
cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
main = (ROOT / "src/main.cpp").read_text(encoding="utf-8")
widget = playlist[playlist.index("class PlaylistListWidget"):playlist.index("class FullAudioDevicePopupStyle")]
menu = player[player.index("auto* menu=new QToolButton(titleBar_)"):player.index("titleLabel_=new QLabel")]
drag_move = widget[widget.index("void dragMoveEvent"):widget.index("void dropEvent")]
drop = widget[widget.index("void dropEvent"):widget.index("void paintEvent")]
paint = widget[widget.index("void paintEvent"):widget.index("private:")]
helper = widget[widget.index("int insertionRowAt"):widget.index("void updateDropIndicator")]

checks = {
    "CMake and application version are 0.2.31": (
        "project(SYplayer VERSION 0.2.31 LANGUAGES CXX)" in cmake
        and 'setApplicationVersion("0.2.31")' in main
    ),
    "external drag-move refreshes the visible insertion marker": (
        "externalDragActive_ = true;" in drag_move
        and "updateDropIndicator(e->position().toPoint());" in drag_move
    ),
    "insert-before and insert-after boundaries are determined from row halves": (
        "position.y() >= targetRect.center().y()" in helper
        and "targetRect.top()" in helper
        and "targetRect.bottom()" in helper
    ),
    "visible insertion marker is painted after the list contents": (
        "QListWidget::paintEvent(e);" in paint
        and "QPainter painter(viewport());" in paint
        and "painter.drawLine(4, y" in paint
    ),
    "underline uses a visible 2px blue line": (
        "QColor(112, 184, 255)" in paint and "QPen(QColor(112, 184, 255), 2)" in paint
    ),
    "drop uses the same insertion-row calculation as the marker": (
        "insertionRowAt(e->position().toPoint(), nullptr)" in drop
        and "emit filesDropped(paths, insertRow);" in drop
    ),
    "marker clears when the pointer leaves the list or the drop completes": (
        "void dragLeaveEvent(QDragLeaveEvent* e) override" in widget
        and "clearDropIndicator();" in widget
        and "void clearDropIndicator()" in widget
    ),
    "marker is cleared on a non-file/internal drag path": "clearDropIndicator();\n        QListWidget::dragMoveEvent(e);" in widget,
    "menu displays the SYplayer text without an embedded large triangle": (
        'QLabel(QStringLiteral("SYplayer"), menu)' in menu
        and "menu->setText" not in menu
    ),
    "menu uses a separate small 7px triangle immediately beside the text": (
        'QLabel(QStringLiteral("▼"), menu)' in menu
        and "font-size:7px" in menu
        and "menuContents->setSpacing(2)" in menu
        and "setFixedSize(8, 10)" in menu
    ),
    "native QToolButton menu indicator is hidden to prevent a duplicate arrow": (
        "QToolButton::menu-indicator { image:none; width:0px; }" in menu
    ),
    "menu remains an instant-popup menu button": (
        "menu->setMenu(menuPopup);menu->setPopupMode(QToolButton::InstantPopup)" in player
    ),
}
for name, ok in checks.items():
    print(("PASS" if ok else "FAIL") + " | " + name)
print(f"SYPLAYER_V0229_DRAG_MARKER_MENU={sum(checks.values())}/{len(checks)} PASS")
if not all(checks.values()):
    raise SystemExit(1)
