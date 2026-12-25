# Third-party licenses

- Qt 6 Widgets: dynamically linked open-source Qt distribution; applicable LGPLv3/GPLv3 or commercial terms. Qt source and license information: https://www.qt.io/download-open-source and https://code.qt.io/
- mpv/libmpv: LGPL build. Upstream: https://github.com/mpv-player/mpv and https://github.com/zhongfly/mpv-winbuild
- Microsoft Visual C++ runtime files, if deployed: Microsoft redistribution terms apply: https://learn.microsoft.com/en-us/cpp/windows/redistributing-visual-cpp-files

Review and satisfy the exact license obligations for every binary redistributed in the portable package. Keep notices and provide corresponding source or written offer as required by the applicable LGPL.


## mpv/libmpv 0.42.0 Windows runtime

- This build uses the `mpv-dev-lgpl-x86_64` runtime from [zhongfly/mpv-winbuild](https://github.com/zhongfly/mpv-winbuild), pinned to release `2026-11-05-3138fc8eea`.
- The mpv source release is the signed upstream [v0.42.0 tag](https://github.com/mpv-player/mpv/tree/v0.42.0), commit `b0841e8c4d156b8403dc1876c4cbd9011eb583f3`. The Windows build source commit changes only the generated version suffix (`0.42.0-UNKNOWN`).
- The archive SHA-256 is `619412d7c73c583e189982ed32cf853b951e7672cef0cbd7151d02088d792469`; the build process verifies this before extraction.
- libmpv is dynamically loaded from the separate `mpv` directory so users can replace the LGPL library independently. The portable folder includes the library's runtime DLL dependencies, this notice, version/hash evidence, and the official public client headers in the source archive.
- Corresponding upstream source and build recipe: [mpv source](https://github.com/mpv-player/mpv/tree/b0841e8c4d156b8403dc1876c4cbd9011eb583f3), [Windows build project](https://github.com/zhongfly/mpv-winbuild), and the exact release build details linked from that release. Retain these notices when redistributing.
- The mpv public headers carry their own permissive notices; their text remains at the start of each header under `third_party/mpv/include/mpv`.
- Check the included binary archive's `COPYING`/license files and the upstream notices for the precise terms applicable to each dependency. Qt and the Microsoft runtime retain their separate licensing terms.
