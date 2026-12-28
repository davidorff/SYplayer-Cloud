# SYplayer 0.2.88

Windows x64 media player using Qt 6 and the pinned LGPL libmpv 0.42.0 runtime.

## 0.2.52 changes
- Held left/right keyboard seeking is delegated to libmpv's native input-repeat engine instead of a Qt timer and accumulated absolute seeks.
- Uses libmpv `keydown` / `keyup` with `repeatable seek ±5 relative+keyframes` bindings (200 ms initial delay, 40 repeats per second).
- Windows auto-repeat KEYDOWN messages are not duplicated into libmpv; physical KEYUP is forwarded. Focus loss, media changes and mouse seeking release any held key state.
- D3D11VA copy-skip is fixed to OFF. Its experimental option-menu item and saved preference are removed.
- Hardware decoder extra frames are fixed to Auto. Numeric overrides, their menu and saved preference are removed.
- The in-app memory diagnostics window, process/GPU sampling, ETW/GPUView capture, helper script and memory-diagnostics implementation files are removed.
- The 0.2.49 seek-bar drag preview and pinned libmpv 0.42.0 integration are retained.

## Preserved playback profile
- `vo=gpu`, `gpu-context=d3d11`, `hwdec=d3d11va,dxva2,auto-safe`
- `d3d11va-zero-copy=no`, `hwdec-extra-frames=auto`
- demuxer cache 24 MiB / 8 MiB, WASAPI and the existing software-decoder thread policy
- Existing playback, A/V sync behavior, subtitles, playlist and automatic next-file behavior

## Legacy cleanup
Run `SYplayer_Remove_Memory_Diagnostics.cmd` from the old install folder to remove the old GPUView helper, memory-diagnostics documents and the dedicated `%LOCALAPPDATA%\SYplayer\Diagnostics` output folder. It checks that SYplayer is closed and asks before deleting. It does not delete settings, playlists, IPC logs or media files.

See `BUILD_STATUS.md` and `third_party/mpv/README-LGPL.md`.


## 0.2.71 per-file audio synchronization
- Keeps the `Shift+,`, `Shift+.` and `Shift+/` controls and the existing OSD.
- Applies `audio-delay` and `initial-audio-sync` through mpv's `file-local-options`, so each media item has an independent offset and mpv restores the previous option values when that file ends.
- A file with a non-zero offset disables mpv's initial audio-start gate for that file. After a seek, audio output starts without waiting for the configured offset; mpv's A/V timing correction then converges to the selected offset. Files with 0.00 s keep the normal initial-audio-sync behavior.
- Per-file offsets are held in memory for the current player session only and are not written to settings.


## 0.2.71 audio sync without changing video playback speed
- For a non-zero per-file audio offset, mpv uses file-local `video-sync=desync` so video timing follows the system clock and audio runs independently. This prevents audio-delay correction from changing video playback speed.
- Resetting the current file's offset to 0.00 seconds restores `video-sync=audio`, the normal audio-master synchronization mode.
- File-local offset storage, seek restart behavior, Shift shortcuts and OSD from 0.2.70 are retained.


## 0.2.72 audio sync activation fix
- Keep mpv `initial-audio-sync=yes` enabled for every audio offset. mpv uses this setting to calculate the audio start PTS from the current video PTS and `audio-delay`; disabling it bypasses the delay and made the 0.2.71 OSD change without changing audible synchronization.
- Keep `video-sync=desync` for non-zero offsets so video playback timing remains independent of the audio correction.
- After a hotkey adjustment or reset, perform an exact seek to the current video timestamp. This restarts audio synchronization using the new offset without intentionally advancing or rewinding the video timeline.
- Retain per-file offsets, Shift shortcuts, OSD and the 0.2.71 video-clock isolation behavior.


## 0.2.88 mouse seek recovery
- Restores the mouse seek bar to the established `seekAbsolute()` path, which sends MPV an absolute exact seek.
- Reverts the 0.2.87 `absolute+keyframes` mouse-seek experiment. On the tested fragmented MP4, 0.2.87 reported a transient target position but returned to playback near the file start in subsequent samples.
- Keeps the AMD D3D11 renderer, AMD software-decoding policy, WASAPI audio, timestamp-offset correction, and cache settings unchanged.
- The faster keyframe-only mode is not used for mouse seek. Exact seeking may retain the longer seek delay observed in 0.2.86; this release prioritizes correct target navigation.


## 0.2.89 fragmented MP4 random-access index
- Configures FFmpeg MOV demuxer option `use_mfra_for=pts` at libmpv initialization. For fragmented MP4 files, FFmpeg can then use a valid trailing `mfra/tfra` random-access index when available.
- When a valid and consistent trailing `mfra/tfra` random-access index exists, FFmpeg can use it to locate movie fragments instead of scanning all fragments to establish seek points. Files without a usable index retain the normal demuxer fallback.
- The original media file is opened directly; no rewrite, remux, re-encode, or playback copy is created.
- Keeps the 0.2.88 exact mouse-seek command, AMD D3D11 renderer, AMD software decode policy, WASAPI, timestamps and cache values unchanged.
- Adds read-only diagnostics for file size, top-level movie-fragment count and trailing `mfra/tfra` index presence/count so the next log can confirm whether this optimization was applicable.


## 0.2.90 fragmented MP4 seek diagnostics
- Keeps the 0.2.89 exact mouse-seek path and all playback/decoder/audio/cache options unchanged.
- Extends the read-only MP4 scan to count top-level `sidx` boxes and indexed references, alongside the existing `mfra/tfra` counts.
- Parses `trex`, `tfhd`, and `trun` sample flags to estimate the number of video samples and samples with known flags in the first timestamp epoch, the count of sync samples, and the maximum presentation-time gap between consecutive sync samples in that epoch.
- Logs these metrics as `fragmented_mp4_index_probe` fields. This distinguishes missing container indexes from sparse/unknown video random-access points before changing the seek algorithm.
- Does not modify, copy, remux, or re-encode the original media.
