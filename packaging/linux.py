"""Package the Linux x86_64 Release build as a type 2 AppImage."""

import os
import re
import shutil
import subprocess
import tempfile
from pathlib import Path

from assets import board_files, checked, package_paths, root

runtime = checked(
    root / ".local/runtime-x86_64",
    "617aa77314d57c8b8e4fae9c3f0b35af7b30d5529cb69e98f64f92510ed98a46",
)
public, include_board, program, out = package_paths("build-linux", "VectorRF", "VectorRF-x86_64.AppImage")
plugins = Path(
    subprocess.check_output(["qmake6", "-query", "QT_INSTALL_PLUGINS"], text=True).strip()
)
env = dict(os.environ, LC_ALL="C", LD_LIBRARY_PATH="")


def copy(src, dest):
    dest.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy(src, dest)


# Leave glibc and the system graphics/audio driver interfaces to the host.
host = re.compile(
    r"lib(c|m|dl|rt|pthread|resolv|util|mvec|GL|GLX|EGL|GLdispatch|OpenGL|asound)\.so\."
)


def dependencies(binary, dest):
    report = subprocess.check_output(["ldd", binary], text=True, env=env)
    if "not found" in report:
        raise RuntimeError(report)
    for name, path in re.findall(r"^\s*(\S+) => (/\S+) \(", report, re.M):
        if not host.match(name) and not (dest / name).exists():
            copy(path, dest / name)


with tempfile.TemporaryDirectory(prefix="vectorrf-") as tmp:
    work = Path(tmp)
    app = work / "VectorRF.AppDir"
    exe = app / "bin/VectorRF"
    copy(program, exe)
    exe.chmod(0o755)
    dependencies(exe, app / "lib")
    for plugin in (
        "platforms/libqxcb.so",
        "platforms/libqoffscreen.so",
        "xcbglintegrations/libqxcb-glx-integration.so",
        "xcbglintegrations/libqxcb-egl-integration.so",
        "imageformats/libqjpeg.so",
        "imageformats/libqico.so",
    ):
        copy(plugins / plugin, app / "plugins" / plugin)
        dependencies(plugins / plugin, app / "lib")
    copy(root / "LICENSE", app / "licenses/VectorRF/LICENSE")
    if include_board:
        for name, path in board_files():
            copy(path, app / name)
    if not public:
        decoder = checked(
            root / ".local/dsd-neo-linux.AppImage",
            "b2072e5aa7899520b86b58d235505b8bbd943ae244643b73aa01cacc2b24331e",
        )

        # Extract the pinned upstream AppImage without needing FUSE or a display.
        portable = work / "decoder"
        copy(decoder, portable)
        portable.chmod(0o755)
        subprocess.run(
            [portable, "--appimage-extract"], cwd=work, check=True, stdout=subprocess.DEVNULL
        )
        upstream = work / "squashfs-root/usr"
        cli = checked(
            upstream / "bin/dsd-neo",
            "a1353f032e895f9e03ece5c1279eb4fe1d784797634a8a4da2f59e89ce6017dd",
        )
        digital = app / ".local/digital"
        copy(cli, digital / "bin/dsd-neo")
        dependencies(cli, digital / "lib")
        shutil.copytree(upstream / "share/doc/dsd-neo", app / "licenses/dsd-neo")
    for folder in app.rglob("*"):
        if folder.is_dir():
            folder.chmod(0o755)

    # Collect distro package copyright and license notices when building on Ubuntu.
    if shutil.which("dpkg-query"):
        packages = set()
        names = {path.name for path in app.rglob("*.so*")}
        for path in Path("/var/lib/dpkg/info").glob("*.list"):
            if any(line.rsplit("/", 1)[-1] in names for line in path.read_text().splitlines()):
                package = path.stem.split(":")[0]
                packages.add(path.stem)
                notice = Path("/usr/share/doc") / package / "copyright"
                if notice.is_file():
                    copy(notice, app / "licenses" / package / "copyright")

        report = subprocess.check_output(
            [
                "dpkg-query",
                "-W",
                "-f=${binary:Package} ${source:Package} ${source:Version}\\n",
                *sorted(packages),
            ]
        )
        sources = set()
        for row in report.decode().splitlines():
            _, package, version = row.split()
            sources.add(f"https://launchpad.net/ubuntu/+source/{package}/{version}")
        (app / "licenses/linux-packages.txt").write_text(
            report.decode()
            + "\nUbuntu source packages and patches\n"
            + "\n".join(sorted(sources))
            + "\n"
        )
    if public:
        shutil.make_archive(str(program.parent / "notices"), "zip", app, "licenses")
    (app / "AppRun").write_text("""#!/bin/sh
set -eu
base=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
export VECTORRF_PORTABLE=1
export LD_LIBRARY_PATH="$base/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export QT_PLUGIN_PATH="$base/plugins"
export QT_QPA_PLATFORM_PLUGIN_PATH="$base/plugins/platforms"
exec "$base/bin/VectorRF" "$@"
""")
    (app / "AppRun").chmod(0o755)
    (app / "bin/qt.conf").write_text("[Paths]\nPrefix=..\nPlugins=plugins\n")
    (app / "vectorrf.desktop").write_text("""[Desktop Entry]
Type=Application
Name=VectorRF
Exec=VectorRF
Icon=vectorrf
Categories=Science;Electronics;
Terminal=false
""")
    (
        app / "vectorrf.svg"
    ).write_text("""<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 36 32">
<rect width="36" height="32" fill="#20272d" rx="4"/>
<path d="M2 17H8L13 5 20 27 25 13 28 17H34" fill="none" stroke="#54e0e6" stroke-width="3"/>
</svg>""")
    (app / ".DirIcon").symlink_to("vectorrf.svg")
    fs = work / "app.squashfs"
    subprocess.run(
        [
            "mksquashfs",
            app,
            fs,
            "-all-root",
            "-noappend",
            "-no-progress",
            "-comp",
            "zstd",
            "-processors",
            "4",
            "-quiet",
        ],
        check=True,
    )
    with out.open("wb") as target:
        for path in (runtime, fs):
            with path.open("rb") as source:
                shutil.copyfileobj(source, target)
    out.chmod(0o755)
print(out, out.stat().st_size, "bytes")
