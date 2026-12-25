"""SYplayer 0.2.20 targeted regression contracts for the nine requested fixes."""
from pathlib import Path
root = Path(__file__).resolve().parents[1]
player = (root / "src/playerwindow.cpp").read_text(encoding="utf-8")
header = (root / "src/playerwindow.h").read_text(encoding="utf-8")
playlist = (root / "src/playlistwindow.cpp").read_text(encoding="utf-8")
main = (root / "src/main.cpp").read_text(encoding="utf-8")
cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
checks = {
    "version remains compatible with the 0.2.20 baseline": any(f"project(SYplayer VERSION {v}" in cmake and f'setApplicationVersion("{v}")' in main for v in ("0.2.20", "0.2.21", "0.2.22", "0.2.23")),
    "top menu and submenus pause cursor auto-hide": all(x in player for x in ["watchMenuCursor(menuPopup)", "watchMenuCursor(aspectMenu)", "watchMenuCursor(optionsMenu)"]) and "QMenu::aboutToShow" in player and "cursorIdleTimer_.stop();" in player,
    "right-click context menus also preserve pointer": player.count("watchMenuCursor(&menu)") >= 2,
    "seek OSD contour slightly thickened": any(f"QColor(0, 0, 0, 245), {v}," in player for v in ("1.55", "1.80")),
    "custom resize has Qt mouse-grab fallback": "customResizeActive_ = true;" in player and "widget->grabMouse();" in player and "customResizeEdges_" in header,
    "native system resize path retained": "windowHandle()->startSystemResize(edges)" in player,
    "last playback position refreshed during playback": "lastPlaybackPosition_ = (duration > 0.0 && pos >= duration - 3.0) ? 0.0 : pos;" in player,
    "settings flush interval reduced to one second": "settingsSaveTimer_.setInterval(1000);" in player,
    "closed and ended media restore play triangle": player.count('playButton_->setText(QStringLiteral("▶"));') >= 2 and '!loaded_ || mpv_.paused()' in player,
    "playing pause glyph is bold Latin II": 'QStringLiteral("II")' in player and 'QStringLiteral("Ⅱ")' not in player and 'QStringLiteral("font-size:17px;font-weight:900;padding:1px 7px;")' in player,
    "resume seek target is protected from stale mpv time-pos": "resumeSeekGuardTarget_ = target;" in player and "resumeSeekGuardTarget_ = pendingResumePosition_ > 0.5 ? pendingResumePosition_ : -1.0;" in player and "lastPlaybackPosition_ = resumeSeekGuardTarget_;" in player and "if (resumeSeekGuardTarget_ >= 0.0 && pos < resumeSeekGuardTarget_ - 1.0)" in player,
    "settings capture also preserves pending resume target": "if (resumeSeekGuardTarget_ >= 0.0)" in player and "lastPlaybackPosition_ = resumeSeekGuardTarget_;" in player,
    "playlist scrollbar uses darker thumb and black outline": "QListWidget QScrollBar::handle:vertical { background:#282828; border:1px solid #000000;" in playlist,
    "playlist output combo and action buttons compacted": "audioDeviceBox_->setFixedHeight(23)" in playlist and "button->setFixedHeight(23)" in playlist,
    "playlist header height compacted": "headerWidget->setFixedHeight(27)" in playlist and "padding:5px 12px" in playlist,
    "status shows item count only and nudged right": 'QString("%1개 항목").arg(list->count())' in playlist and "padding-left:1em" in playlist and "폴더 %2개" not in playlist,
    "playlist title bar uses arrow cursor not move/size-all": "headerWidget->setCursor(Qt::ArrowCursor);" in playlist and "SizeAllCursor" not in playlist,
}
failed = [name for name, ok in checks.items() if not ok]
for name, ok in checks.items():
    print(("PASS " if ok else "FAIL ") + name)
print(f"SYPLAYER_V0220={len(checks)-len(failed)}/{len(checks)} PASS")
if failed:
    raise SystemExit(1)
