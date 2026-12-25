# SYplayer 0.2.77 source migration notes

## Origin
- Private source repository: `davidorff/SYplayer`
- Source branch: `work/syplayer-0.2.77-no-playbackcache-timeline-diagnostics-20261222`
- Source HEAD: `a8e2ff0299d751aef357e915f257065cbaf86c57`
- Target: `davidorff/SYplayer-Cloud`

## Imported file set
- 79 source files from `.build-cache/source-0.2.38/`, placed under `source/SYplayer-0.2.77/`.
- The source CMake project and application version identify themselves as 0.2.77.
- One root source-contract test: `tests/verify_v0277_no_playbackcache_timeline_diagnostics.py`.
- Shared Windows cloud build/package script: `scripts/build-syplayer-shared.ps1`.
- One manual-only workflow: `.github/workflows/syplayer-0.2.77-no-playbackcache-timeline-diagnostics.yml`.

The workflow was adjusted for the clean destination: no push trigger; source directory points to `source/SYplayer-0.2.77`; standard `windows-2022` hosted runner; no Actions artifact or cache uploads; final packages go to a Draft Release only after the explicit manual dispatch input.

## Excluded
- Original private repository commit history and branches.
- Old source snapshots, ZIPs, cache folders and legacy workflows.
- Legacy root-level patch payload fragments and unrelated generated artifacts.
- No original private source files, branches, or main ref are modified.

## Public-content review
The imported source tree, build script, current test, and workflow were checked for common GitHub token patterns, AWS access-key patterns, private-key headers, and credential assignments; no matches were found in the inspected text. Binary icon data and official mpv public headers/license files were retained unchanged.

Build and desktop playback are not asserted as complete until the new repository's manual Windows cloud run succeeds and its Draft Release assets/checksums are reviewed.
