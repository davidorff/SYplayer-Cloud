from pathlib import Path

root = Path(__file__).resolve().parents[1]
source = (root / "src" / "playerwindow.cpp").read_text(encoding="utf-8")
cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
main = (root / "src" / "main.cpp").read_text(encoding="utf-8")
checks = {
    "project and application version 0.2.22": ("project(SYplayer VERSION 0.2.22 LANGUAGES CXX)" in cmake or "project(SYplayer VERSION 0.2.23 LANGUAGES CXX)" in cmake) and ('setApplicationVersion("0.2.22")' in main or 'setApplicationVersion("0.2.23")' in main),
    "visible outer inset is exactly 2px on all sides": "outer->setContentsMargins(2,2,2,2); outer->setSpacing(0);" in source,
    "old 10px visible inset removed": "outer->setContentsMargins(10,10,10,10)" not in source,
    "native resize hit target remains independent": "qMax(MulDiv(10, int(dpi), 96), frameX)" in source,
    "Qt fallback resize hit target remains independent": "const int margin = 12;" in source,
    "native WS_THICKFRAME remains enabled": "style |= WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU;" in source,
}
for name, ok in checks.items():
    print(("PASS" if ok else "FAIL") + " | " + name)
print(f"SYPLAYER_V0222={sum(checks.values())}/{len(checks)} PASS")
if not all(checks.values()):
    raise SystemExit(1)
