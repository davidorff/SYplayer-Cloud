#!/usr/bin/env python3
"""Static contracts for SYplayer 0.2.40 final memory attribution diagnostics."""
from pathlib import Path
import sys

ROOT = Path(sys.argv[1] if len(sys.argv) > 1 else ".")
def read(path):
    p = ROOT / path
    if not p.is_file():
        raise SystemExit(f"FAIL | missing {path}")
    return p.read_text(encoding="utf-8")
def require(condition, label):
    if not condition:
        raise SystemExit(f"FAIL | {label}")
    print(f"PASS | {label}")

cmake = read("CMakeLists.txt")
main = read("src/main.cpp")
dh = read("src/memorydiagnostics.h")
dc = read("src/memorydiagnostics.cpp")
core = read("src/memorydiagnostics_v2_core.inc")
event = read("src/memorydiagnostics_v2_event.inc")
common = read("src/memorydiagnostics_v2_common.inc")
memory = read("src/memorydiagnostics_v2_memory.inc")
life = read("src/memorydiagnostics_v2_lifecycle.inc")
attr = read("src/memoryattribution_v240.inc")
mpv = read("src/mpvengine.cpp")

require("project(SYplayer VERSION 0.2.40 LANGUAGES CXX)" in cmake and
        'setApplicationVersion("0.2.40")' in main, "CMake and executable version are 0.2.40")
require("logging_ = false" in dh and "logging_ = true" in life,
        "logging remains OFF until the user presses Record Start")
require("sampleTimer_.setInterval(5000)" in life and "deepTimer_.setInterval(60000)" in life,
        "existing 5-second and 60-second diagnostic intervals are preserved")
require("repeatCycleNumber_" in life and 'pre_playback' in life and 'pre_close' in life and
        "120000" in life and "600000" in life and 'stable_playback_5s' in life,
        "user-driven three-cycle lifecycle and checkpoints are recorded")
require("playing_sample" in memory and "writeRepeatCycleSample" in memory,
        "5-second playback samples feed the repeat-cycle comparison")
for symbol in ("VirtualQueryEx", "BaseAddress", "AllocationBase", "RegionSize",
               "MEM_COMMIT", "MEM_RESERVE", "MEM_FREE", "MEM_PRIVATE", "MEM_MAPPED",
               "MEM_IMAGE", "Protect", "AllocationProtect", "GetMappedFileNameW",
               "GetModuleInformation", "GetModuleFileNameExW"):
    require(symbol in attr, "virtual region detail: " + symbol)
require("previousVirtualAllocationSizes_" in attr and "delta_bytes" in attr,
        "AllocationBase groups include consecutive-snapshot deltas")
for symbol in ("-start", "SYplayerHeapSession", "-heap", "-pids",
               "HeapAlloc+HeapRealloc", "VirtualAlloc+VirtualFree",
               '"-stop"', '"-d"', "xperf.exe"):
    require(symbol in attr, "ETW attach/stackwalk contract: " + symbol)
require("heap_stack_analysis_complete_virtualalloc_dump_wpa_review_required" in attr and "analysis_partial_virtualalloc_dump_or_heap_failed" in attr and
        "permission_denied_not_elevated" in attr and "unavailable_xperf_not_installed" in attr,
        "ETW permission, missing-tool and partial-analysis states are explicit")
require("memory_repeat_cycles_" in attr and "virtual_memory_regions_" in attr and
        "virtual_allocation_summary_" in attr and "heap_allocation_summary_" in attr and
        "allocation_stacks_" in attr and "virtual_alloc_etw_events_" in attr and "MEMORY-ATTRIBUTION-REPORT_" in attr,
        "required CSV and final report outputs are generated")
require("attributionRunId_" in life and "attributionRunId_" in attr and
        "diagnostics_manifest_v2_%1_%2_%3_%4.json" in common and
        "virtual_alloc_etw_events_" in event and "heap_outstanding_stacks_" in event,
        "run-unique manifest and ETW report outputs include run identity")
require("QueryVideoMemoryInfo" in core and "demuxer-max-bytes" in mpv and
        '"64MiB"' in mpv and '"32MiB"' in mpv,
        "existing DXGI sampling and MPV cache limits remain untouched")
require("mpv_.stop()" not in dc and "mpv_.stop()" not in attr and
        "terminate_(" not in dc + attr,
        "diagnostics do not stop or restart the MPV engine")
require('#include "memoryattribution_v240.inc"' in dc and
        "writeVirtualMemorySnapshot" in memory and "writeAttributionReport" in life and
        "Post-close Commit MiB" in attr and "Change vs cycle 1 MiB" in attr and
        "POSSIBLE CUMULATIVE GROWTH" in attr and "BASELINE STABLE" in attr and
        "sameFileAcrossCycles" in attr and "postCloseTargetsCaptured" in attr,
        "detailed snapshots, commit residuals, cycle-1 deltas and automatic interpretation are reported")
print("SYPLAYER_V0240_FINAL_MEMORY_ATTRIBUTION=PASS")
