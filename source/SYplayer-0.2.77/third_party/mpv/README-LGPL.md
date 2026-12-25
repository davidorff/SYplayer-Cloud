# Pinned libmpv runtime and LGPL notes

This project uses the Windows x64 `mpv-dev-lgpl` package listed in `MPV_VERSION.txt`.

The upstream build project describes `mpv-dev-lgpl` as LGPLv2.1+ mpv with incompatible packages disabled and FFmpeg statically linked under LGPLv3. The maintainer also explicitly cautions that this is not a legal guarantee that every potentially incompatible package is disabled. SYplayer therefore preserves the upstream package identity, its checksum, its license files, and the exact source/build provenance; it does not represent this third-party package as a separately audited legal determination.

At redistribution, keep:
- `LICENSE.LGPL` and `LICENSE.LGPLv3` with the application notices;
- the upstream `COPYRIGHT.mpv` and per-header notices;
- the exact asset hash and source/build links in `MPV_VERSION.txt`;
- all license/copyright files shipped in the downloaded archive.

Because libmpv is dynamically loaded as `mpv/libmpv-2.dll`, the media engine remains separately replaceable. Consult the upstream LGPL texts and dependency notices for the obligations applicable to a redistributed copy.
