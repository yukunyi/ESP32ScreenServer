Import("env")

from pathlib import Path
import os
import subprocess


PROJECT_DIR = Path(env["PROJECT_DIR"])
FRONTEND_DIR = PROJECT_DIR / "frontend"
DIST_DIR = FRONTEND_DIR / "dist"
GENERATED_HEADER = PROJECT_DIR / "src" / "generated_web_assets.h"


def content_type_for(path: Path) -> str:
    suffix = path.suffix.lower()
    if suffix == ".html":
        return "text/html; charset=utf-8"
    if suffix == ".js":
        return "application/javascript; charset=utf-8"
    if suffix == ".css":
        return "text/css; charset=utf-8"
    if suffix == ".json":
        return "application/json; charset=utf-8"
    if suffix == ".svg":
        return "image/svg+xml"
    return "application/octet-stream"


def write_header():
    assets = sorted([path for path in DIST_DIR.rglob("*") if path.is_file()])
    GENERATED_HEADER.parent.mkdir(parents=True, exist_ok=True)

    lines = [
        "#pragma once",
        "",
        "#include <stddef.h>",
        "#include <stdint.h>",
        "",
        "struct EmbeddedWebAsset {",
        "  const char *path;",
        "  const char *contentType;",
        "  const uint8_t *data;",
        "  size_t size;",
        "};",
        "",
    ]

    manifest_lines = []
    for index, asset in enumerate(assets):
      symbol = f"kEmbeddedAsset{index}"
      relative = "/" + asset.relative_to(DIST_DIR).as_posix()
      data = asset.read_bytes()
      byte_lines = []
      for offset in range(0, len(data), 12):
        chunk = ", ".join(f"0x{byte:02x}" for byte in data[offset:offset + 12])
        byte_lines.append(f"  {chunk},")
      lines.append(f"static const uint8_t {symbol}[] = {{")
      lines.extend(byte_lines)
      lines.append("};")
      lines.append("")
      manifest_lines.append(
          f'  {{"{relative}", "{content_type_for(asset)}", {symbol}, sizeof({symbol})}},'
      )

    lines.append("static const EmbeddedWebAsset kEmbeddedWebAssets[] = {")
    lines.extend(manifest_lines)
    lines.append("};")
    lines.append("")
    lines.append("static constexpr size_t kEmbeddedWebAssetCount = sizeof(kEmbeddedWebAssets) / sizeof(kEmbeddedWebAssets[0]);")
    lines.append("")

    GENERATED_HEADER.write_text("\n".join(lines), encoding="utf-8")


def build_frontend_assets(*_args, **_kwargs):
    npm = "npm.cmd" if os.name == "nt" else "npm"
    subprocess.run([npm, "run", "build"], cwd=FRONTEND_DIR, check=True)
    write_header()
    print(f"Embedded frontend assets generated: {GENERATED_HEADER}")

frontend_sources = [
    str(path)
    for path in sorted(FRONTEND_DIR.rglob("*"))
    if path.is_file() and "dist" not in path.parts and "node_modules" not in path.parts
]

generated_header_target = env.Command(str(GENERATED_HEADER), frontend_sources, build_frontend_assets)
env.Depends("$BUILD_DIR/src/main.cpp.o", generated_header_target)
