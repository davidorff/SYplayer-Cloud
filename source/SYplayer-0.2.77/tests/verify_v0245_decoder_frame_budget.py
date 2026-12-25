#!/usr/bin/env python3
"""Safety contracts for SYplayer 0.2.45 decoder extra-frame experiments."""
from pathlib import Path
import sys

root = Path(sys.argv[1] if len(sys.argv) > 1 else ".")

def read(path):
    p = root / path
    if not p.is_file():
        raise SystemExit(f"FAIL | missing {path}")
    return p.read_text(encoding="utf-8")

def require(condition, label):
    if not condition:
        raise SystemExit(f"FAIL | {label}")
    print(f"PASS | {label}")

cmake = read("CMakeLists.txt")
main = read("src/main.cpp")
engine = read("src/mpvengine.cpp")
engine_h = read("src/mpvengine.h")
player = read("src/playerwindow.cpp")
player_h = read("src/playerwindow.h")
mpv_diag = read("src/memorydiagnostics_v2_mpv.inc")
common_diag = read("src/memorydiagnostics_v2_common.inc")

require("project(SYplayer VERSION 0.2.45 LANGUAGES CXX)" in cmake and
        'setApplicationVersion("0.2.45")' in main, "application version is 0.2.45")
require('QString hwdecExtraFrames_ = QStringLiteral("auto")' in player_h,
        "decoder extra-frame default is Auto")
require('QMap<QString, QAction*> hwdecExtraFramesActions_' in player_h,
        "decoder extra-frame selection has dedicated action ownership")
for token in ('QStringLiteral("auto")', 'QStringLiteral("8")',
              'QStringLiteral("6")', 'QStringLiteral("4")'):
    require(token in player, "Options menu offers " + token)
require('QStringLiteral("자동 (권장)")' in player and
        '디코더 추가 프레임 (실험적)' in player,
        "Auto is clearly identified as the recommended menu default")
require('action->setData(value)' in player and
        'hwdecExtraFrames_ = selected' in player,
        "menu value is stored and persisted")
require('o["hwdecExtraFrames"] = hwdecExtraFrames_' in player and
        'o["hwdecExtraFrames"].toString(QStringLiteral("auto"))' in player,
        "selection is persisted and missing settings migrate to Auto")
require('hwdecExtraFrames_ = QStringLiteral("auto")' in player,
        "invalid or unknown stored values fall back to Auto")
require('mpv_.initialize(id,mpvPath(),d3d11vaZeroCopy_,hwdecExtraFrames_,&error)' in player and
        'const QString& hwdecExtraFrames' in engine_h,
        "saved selection is passed to MPV at process initialization")
require('setOption("hwdec-extra-frames", hwdecExtraFrames, error)' in engine and
        engine.index('setOption("hwdec-extra-frames"') < engine.index('initialize_(handle_)'),
        "MPV extra-frame count is applied before decoder initialization")
require('option_hwdec_extra_frames' in engine and
        'getString("options/hwdec-extra-frames")' in engine,
        "MPV diagnostic snapshot exposes effective extra-frame option")
require('mpv_state_v3_%1.csv' in common_diag and
        'QStringLiteral("3")' in mpv_diag,
        "changed MPV diagnostic schema writes to independent v3 output")
require('option_d3d11va_zero_copy' in mpv_diag and
        'option_hwdec_extra_frames' in mpv_diag,
        "MPV CSV records zero-copy and extra-frame settings")
require('d3d11vaZeroCopy_ = false' in player_h and
        'o["d3d11vaZeroCopy"] = d3d11vaZeroCopy_' in player,
        "existing zero-copy remains independent and persisted")

for token in ('setOption("vo", "gpu", error)',
              'setOption("gpu-context", "d3d11", error)',
              'setOption("hwdec", "d3d11va,dxva2,auto-safe", error)',
              'setOption("ao", "wasapi", error)',
              'setOption("demuxer-max-bytes", "64MiB", error)',
              'setOption("demuxer-max-back-bytes", "32MiB", error)'):
    require(token in engine, "preserved playback setting: " + token)
require('"vd-queue"' not in engine and 'setOption("hwdec-extra-frames", "8"' not in engine,
        "no decoder queue change or hard-coded numeric frame reduction")
print("SYPLAYER_V0245_DECODER_FRAME_BUDGET=PASS")
