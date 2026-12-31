"""Prepare notices and checksums from both public builds. Does not publish."""

import shutil
from hashlib import sha256
from zipfile import ZIP_DEFLATED, ZipFile

from assets import checked, root

dist = root / "dist/public"
test_vector = checked(
    root / "build-fpga/verify/validated.vrf",
    "6dd63612dd4f5635edd58b30784525df70a0b4ffde68558481dae3b89b1ebc89",
)
runtime_license = checked(
    root / "build-linux-public/AppImage-LICENSE",
    "aa154fc9070614bbe7921f89db11efd1dba7a1f3a41685958110e2230f9c0ca1",
)
shutil.copyfile(test_vector, dist / "FPGA-Testsignal.vrf")

with ZipFile(dist / "ThirdParty.zip", "w", ZIP_DEFLATED) as out:
    out.write(runtime_license, "linux/AppImage/LICENSE")
    for platform, path in (
        ("windows", "build-public/portable/notices.zip"),
        ("linux", "build-linux-public/notices.zip"),
    ):
        with ZipFile(root / path) as archive:
            for entry in archive.infolist():
                if entry.is_dir():
                    continue
                if not entry.filename.startswith("licenses/") or ".." in entry.filename:
                    raise ValueError(entry.filename)
                out.writestr(platform + "/" + entry.filename, archive.read(entry))

with (dist / "SHA256SUMS.txt").open("w", encoding="ascii", newline="\n") as checksums:
    for name in (
        "VectorRF.exe",
        "VectorRF-x86_64.AppImage",
        "FPGA-Testsignal.vrf",
        "ThirdParty.zip",
    ):
        digest = sha256((dist / name).read_bytes()).hexdigest()
        print(f"{digest}  {name}", file=checksums)
