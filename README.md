# SYplayer Cloud

SYplayer **0.2.77** Windows x64 source and standard GitHub-hosted build environment.

## Source baseline
- Version: 0.2.77.
- C++20 / Qt 6 Widgets, pinned LGPL libmpv 0.42.0 integration.
- Original private source: `davidorff/SYplayer`, branch `work/syplayer-0.2.77-no-playbackcache-timeline-diagnostics-20261222`, source HEAD `a8e2ff0299d751aef357e915f257065cbaf86c57`.
- Source files are under `source/SYplayer-0.2.77/`. The root `tests/` directory contains the 0.2.77 source-contract test. The root `scripts/` directory contains the Windows build/package script.
- Previous source archives, caches, patch payloads, and historical workflows are not imported.

## Current diagnostic candidate
- 0.2.86: AMD primary-display D3D11 renderer + software-decode isolation branch `work/syplayer-0.2.86-amd-d3d11-renderer-software-decode-20261228`.
- Built on GitHub-hosted Windows runners only. Desktop seeking, visible frame presentation and audible output still require user-device verification.

## Cloud build
1. Open **Actions**.
2. Select **SYplayer 0.2.77 - GitHub-hosted Windows cloud build**.
3. Choose **Run workflow** on `main`.
4. Keep `publish_release=true` to publish validated packages to a **Draft Release**. Set it to false only to run validation without creating a release.

The workflow uses a standard GitHub-hosted `windows-2022` runner, Python 3.13.17, MSVC 2022 x64 and Qt 6.8.3. Build and temporary files are placed under `RUNNER_TEMP`; no persistent GitHub Actions cache or intermediate Actions artifacts are used.

A successful build runs source-contract tests, MSVC build, packaging and SHA-256 validation. It does not replace actual desktop checks of playback, device audio, A/V sync, seeking and Explorer integration.
