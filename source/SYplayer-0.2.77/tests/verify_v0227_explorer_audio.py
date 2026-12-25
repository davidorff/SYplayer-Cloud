"""Focused contracts for SYplayer 0.2.31 Explorer navigation and audio-device behavior."""
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
playlist = (ROOT / "src/playlistwindow.cpp").read_text(encoding="utf-8")
player = (ROOT / "src/playerwindow.cpp").read_text(encoding="utf-8")
header = (ROOT / "src/playlistwindow.h").read_text(encoding="utf-8")
cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
main = (ROOT / "src/main.cpp").read_text(encoding="utf-8")
nav = playlist[playlist.index("QString PlaylistWindow::adjacentMediaPath"):playlist.index("QString PlaylistWindow::currentAudioDevice")]
tab_changed = playlist[playlist.index("void PlaylistWindow::onTabChanged"):playlist.index("void PlaylistWindow::onAudioDeviceChanged")]
set_devices = playlist[playlist.index("void PlaylistWindow::setAudioDevices"):playlist.index("void PlaylistWindow::addFiles")]
shortcuts = player[player.index("void PlayerWindow::createShortcutActions"):player.index("bool PlayerWindow::playbackShortcutAllowed")]
checks = {
    "application and CMake version are 0.2.31": "project(SYplayer VERSION 0.2.31 LANGUAGES CXX)" in cmake and 'setApplicationVersion("0.2.31")' in main,
    "playlist exposes adjacent media navigation": "QString adjacentMediaPath(bool next) const;" in header and "QString adjacentMediaPath(bool next, const QString& referencePath) const;" in header and "QString PlaylistWindow::adjacentMediaPath(bool next) const" in nav,
    "navigation follows the current visible QListWidget row in either direction": "anchorRow + delta" in nav and "const int delta = next ? 1 : -1;" in nav,
    "navigation skips folder rows and filters Explorer entries to supported media": 'QStringLiteral("file")' in nav and "tabs_[tab].explorerMode && !isSupportedMediaPath(path)" in nav,
    "previous/next keyboard actions use the playlist visible model": "playlist_->adjacentMediaPath(false)" in shortcuts and "playlist_->adjacentMediaPath(true)" in shortcuts,
    "previous/next transport buttons use the same model": "playlist_->adjacentMediaPath(false)" in player and "playlist_->adjacentMediaPath(true)" in player,
    "audio-device readiness is tracked separately from restored album preferences": "bool audioDevicesReady_ = false;" in header and "audioDevicesReady_ = true;" in set_devices,
    "missing device IDs are preserved until enumeration completes": 'if(found<0){found=0;if(audioDevicesReady_)tabs_[index].audioDevice="auto";}' in tab_changed,
    "user device selection immediately saves settings after updating the tab model": "audioDeviceRequested" in player and "saveSettings();" in player[player.index("audioDeviceRequested"):player.index("connect(&mpv_, &MpvEngine::playbackEnded")],
    "settings persist and restore each album audioDevice field": 't["audioDevice"]' in player and '"audioDevice",d.audioDevice' in player,
    "device popup forces a non-native list popup and requests all rows": "QStyle::SH_ComboBox_Popup) return 0;" in playlist and "setMaxVisibleItems(qMax(1, audioDeviceBox_->count()))" in playlist,
}
for name, ok in checks.items():
    print(("PASS" if ok else "FAIL") + " | " + name)
print(f"SYPLAYER_V0227_EXPLORER_AUDIO={sum(checks.values())}/{len(checks)} PASS")
if not all(checks.values()):
    raise SystemExit(1)
