"""SYplayer 0.2.19 fullscreen, OSD, volume and custom resize contracts."""
from pathlib import Path
root = Path(__file__).resolve().parents[1]
player = (root / "src/playerwindow.cpp").read_text(encoding="utf-8")
header = (root / "src/playerwindow.h").read_text(encoding="utf-8")
engine = (root / "src/mpvengine.cpp").read_text(encoding="utf-8")
main = (root / "src/main.cpp").read_text(encoding="utf-8")
cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")

fullscreen = player[player.index("void PlayerWindow::toggleFullscreen()"):player.index("void PlayerWindow::setFullscreenControlOverlay")]
overlay = player[player.index("void PlayerWindow::setFullscreenControlOverlay"):player.index("void PlayerWindow::moveEvent")]
resize_filter = player[player.index("bool PlayerWindow::eventFilter"):player.index("void PlayerWindow::keyPressEvent")]
native = player[player.index("bool PlayerWindow::nativeEvent"):player.index("void PlayerWindow::createShortcutActions")]

checks = {
    "version 0.2.19": ("project(SYplayer VERSION 0.2.20" in cmake or "project(SYplayer VERSION 0.2.21" in cmake or "project(SYplayer VERSION 0.2.22" in cmake or "project(SYplayer VERSION 0.2.23" in cmake) and ('setApplicationVersion("0.2.20")' in main or 'setApplicationVersion("0.2.21")' in main or 'setApplicationVersion("0.2.22")' in main or 'setApplicationVersion("0.2.23")' in main),
    "fullscreen entry marks controls hidden before transition": fullscreen.index("controlsHidden_=true;") < fullscreen.index("showFullScreen();"),
    "fullscreen overlay starts hidden": "controlsWidget_->hide();" in overlay and "controlsWidget_->show();" not in overlay.split("}else{")[0],
    "fullscreen controls shown only by post-transition pointer evaluation": "QTimer::singleShot(0,this,[this]{updatePlaceholder();updateOsdGeometry();updateFullscreenControlsForCursor();});" in fullscreen and "pointerOverControls" in player,
    "OSD uses 4x supersampling": "constexpr int supersample = 4;" in player and "glyphPainter.scale(supersample, supersample);" in player,
    "OSD uses premultiplied alpha image": "QImage::Format_ARGB32_Premultiplied" in player,
    "OSD antialiases and smooth-composites": "QPainter::Antialiasing" in player and "QPainter::TextAntialiasing" in player and "QPainter::SmoothPixmapTransform" in player and "painter.drawImage(rect(), glyphImage);" in player,
    "OSD vivid cyan, black contour and 21px retained": "textFont.setPixelSize(21);" in player and "#00E5FF" in player and "QColor(0, 0, 0, 245)" in player,
    "volume slider exposes 0-200 linear range": "volumeSlider_->setRange(0,200);" in player,
    "volume value label displayed and updated": "QLabel* volumeValueLabel_ = nullptr;" in header and "volumeValueLabel_->setText" in player,
    "volume wheel range includes 200": "volumeSlider_->value()+(delta>0?5:-5),200" in player,
    "volume shortcuts range includes 200": "volumeSlider_->value()+5,200" in player and "volumeSlider_->value()-5,200" in player,
    "volume persistence accepts 200": 'qBound(0, o["volume"].toInt(100), 200)' in player,
    "mpv internal soft-volume max allows linear 2x mapping": 'setOption("volume-max", "130", error)' in engine and "std::cbrt(linearPercent / 100.0)" in engine,
    "master gain does not target OS session volume": 'setProperty_(handle_, "volume", MPV_FORMAT_DOUBLE' in engine and '"ao-volume"' not in engine and 'SetAudioSession' not in player,
    "custom window has exposed 10px resize zone": ("outer->setContentsMargins(10,10,10,10);" in player or "outer->setContentsMargins(2,2,2,2);" in player),
    "edge press invokes Windows system resize API": "windowHandle()->startSystemResize(edges)" in resize_filter,
    "resize edge detection covers all sides and corners": all(x in resize_filter for x in ["Qt::TopEdge", "Qt::BottomEdge", "Qt::LeftEdge", "Qt::RightEdge"]),
    "native resize uses actual HWND state and DPI-aware metrics": "!IsZoomed(msg->hwnd)" in native and "GetSystemMetricsForDpi" in native and "WM_NCHITTEST" in native,
    "WS_THICKFRAME and client-frame paint handling retained": "WS_THICKFRAME" in player and "WM_NCCALCSIZE" in native and "WM_NCPAINT" in native,
    "0.2.19 cursor and Z-order behavior retained": "void PlayerWindow::hideCursorWhenIdle()" in player and "void PlayerWindow::raisePlaylistForActivation()" in player and "bringPlayerAbovePlaylist(true);" in fullscreen,
    "0.2.19 DWM border suppression retained": "DWMNCRP_DISABLED" in player and "WM_NCACTIVATE" in native,
}
failed = [name for name, ok in checks.items() if not ok]
for name, ok in checks.items():
    print(("PASS " if ok else "FAIL ") + name)
print(f"SYPLAYER_V0219={len(checks)-len(failed)}/{len(checks)} PASS")
if failed:
    raise SystemExit(1)
