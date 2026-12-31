"""Build the portable x64 EXE in a Visual Studio developer shell."""

import ctypes as ct
import json
import os
import re
import subprocess
import sys
from hashlib import sha256
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

from assets import board_files, checked, package_paths, root

sys.path.insert(0, str(root / "build/pack-python"))
import pefile

public, include_board, exe, out = package_paths("build", "VectorRF.exe", "VectorRF.exe")
work = exe.parent / "portable"
work.mkdir(parents=True, exist_ok=True)
prefix = Path(os.environ.get("RADIO_LIB", Path.home() / "radioconda/Library"))
decoder = root / ".local/digital"
system32 = Path(os.environ["SystemRoot"]) / "System32"
files = {}


def add(name, source):
    if not source.is_file():
        raise FileNotFoundError(source)
    if source.stat().st_size:
        files[name] = source


def collect(source, target, lib):
    """Resolve the actual PE import tree separately for each executable."""
    if target in files:
        return
    add(target, source)
    with pefile.PE(str(source), fast_load=True) as pe:
        pe.parse_data_directories(
            directories=[pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_IMPORT"]]
        )
        for imp in getattr(pe, "DIRECTORY_ENTRY_IMPORT", []):
            name = imp.dll.decode("ascii").lower()
            if name.startswith(("api-ms-", "ext-ms-")):
                continue
            if (lib / name).is_file():
                dest = "bin/" if lib == prefix / "bin" else ".local/digital/bin/"
                collect(lib / name, dest + name, lib)
            elif not (system32 / name).is_file() or name.startswith(("vcruntime", "msvcp14")):
                raise RuntimeError(f"Missing dependency {name} for {source}")


collect(exe, "bin/VectorRF.exe", prefix / "bin")
for plugin in (
    "platforms/qwindows.dll",
    "platforms/qoffscreen.dll",
    "imageformats/qjpeg.dll",
    "imageformats/qico.dll",
):
    collect(prefix / "lib/qt6/plugins" / plugin, "bin/plugins/" + plugin, prefix / "bin")
add("licenses/VectorRF/LICENSE", root / "LICENSE")
if include_board:
    for name, path in board_files():
        add(name, path)
if not public:
    cli = checked(
        decoder / "bin/dsd-neo.exe",
        "83caabd7350a5009b148d2907baa78dbdffbe32f50d16e813a4093f58b48ab6d",
    )
    collect(cli, ".local/digital/bin/dsd-neo.exe", decoder / "bin")
    for path in (decoder / "share/doc").rglob("*"):
        if path.is_file():
            add("licenses/" + path.relative_to(decoder / "share/doc").as_posix(), path)
# Include notices for the packages that supply the selected runtime DLLs.
used = {
    f.relative_to(prefix.parent).as_posix().lower()
    for f in files.values()
    if f.is_relative_to(prefix)
}
packages = []
for metadata in sorted((prefix.parent / "conda-meta").glob("*.json")):
    pkg = json.loads(metadata.read_text(encoding="utf-8"))
    if not any(Path(f).as_posix().lower() in used for f in pkg.get("files", [])):
        continue
    info = prefix.parent / "pkgs" / metadata.stem / "info"
    packages.append(f"{pkg['name']} {pkg['version']} {pkg.get('license', '')}")
    # Package recipes include source hashes, build scripts and downstream patches.
    url = pkg.get("url", "")
    if url.startswith("https://conda.anaconda.org/conda-forge/win-64/"):
        packages.append("  Package (info/recipe): " + url)
    recipe = info / "recipe/meta.yaml"
    if recipe.is_file():
        for source in re.findall(
            r"^\s*(?:- )?url: (https?://\S+)", recipe.read_text(encoding="utf-8"), re.M
        ):
            packages.append("  Upstream: " + source)
    notices = info / "licenses"
    if notices.exists():
        for path in notices.rglob("*"):
            if path.is_file():
                add("licenses/" + pkg["name"] + "/" + path.relative_to(notices).as_posix(), path)
(work / "packages.txt").write_text("\n".join(packages), encoding="utf-8")
add("licenses/windows-packages.txt", work / "packages.txt")
(work / "manifest.txt").write_text("\n".join(sorted(files)), encoding="utf-8")

if public:
    with ZipFile(work / "notices.zip", "w", ZIP_DEFLATED) as archive:
        for path, src in sorted(files.items()):
            if path.startswith("licenses/"):
                archive.write(src, path)

cab = ct.WinDLL("cabinet", use_last_error=True)
handle = ct.c_void_p()
if not cab.CreateCompressor(4, None, ct.byref(handle)):  # COMPRESS_ALGORITHM_XPRESS_HUFF
    raise ct.WinError(ct.get_last_error())
try:
    with (
        (work / "payload.rc").open("w") as rc,
        (work / "payload.inc").open("w", encoding="utf-8") as table,
    ):
        for i, (path, src) in enumerate(sorted(files.items()), 1):
            data = src.read_bytes()
            size = ct.c_size_t()
            cab.Compress(handle, data, len(data), None, 0, ct.byref(size))
            packed = ct.create_string_buffer(size.value)
            if not cab.Compress(handle, data, len(data), packed, len(packed), ct.byref(size)):
                raise ct.WinError(ct.get_last_error())
            (work / f"{i}.bin").write_bytes(packed.raw[: size.value])
            print(f'{i} RCDATA "{i}.bin"', file=rc)
            digest = ",".join(map(str, sha256(data).digest()))
            print(f'{{{i},L"{path}",{len(data)},{{{digest}}}}},', file=table)
finally:
    cab.CloseCompressor(handle)

subprocess.run(["rc", "/nologo", "payload.rc"], cwd=work, check=True)
subprocess.run(
    [
        "cl",
        "/nologo",
        "/EHsc",
        "/std:c++20",
        "/utf-8",
        "/O2",
        "/MT",
        "/DUNICODE",
        "/D_UNICODE",
        "/I.",
        str(root / "packaging/windows.cpp"),
        "payload.res",
        "/link",
        "/SUBSYSTEM:WINDOWS",
        "/OUT:" + str(out),
        "cabinet.lib",
        "bcrypt.lib",
        "user32.lib",
        "ole32.lib",
        "shell32.lib",
    ],
    cwd=work,
    check=True,
)
print(out, out.stat().st_size, "bytes", len(files), "files")
