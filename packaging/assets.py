"""Keep the public release separate from device-bound local packages."""

import argparse
from hashlib import sha256
from pathlib import Path

root = Path(__file__).resolve().parents[1]
images = {
    "fpga/vectorrf_reduced.bin": "ed1f7a8a8878e7fb12934ab930c6f6fb9d7ddcaf645f8c188efdfdeefa311346",
    "reference/B220-Images/usrp_b210_fpga.bin": "7322a2a9052520c8a50646e773bd7359e683cc9bdcf159ee9068753751246ce5",
    "reference/B220-Images/usrp_b200_fw.hex": "cc8e4bc968d91d1a67c63871ce5b2c1613c49676fe363bf2f6e336059899ae5c",
}


def checked(path, expected):
    if sha256(path.read_bytes()).hexdigest() != expected:
        raise ValueError(f"Unexpected SHA-256 for {path}")
    return path


def board_files():
    for name, digest in images.items():
        yield ".local/" + name, checked(root / ".local" / name, digest)


def package_paths(build_name, binary, filename):
    parser = argparse.ArgumentParser()
    parser.add_argument("--public", action="store_true", help="Exclude board files and DSD-neo")
    parser.add_argument("--with-board", action="store_true", help="Bundle verified B220 images without DSD-neo")
    args = parser.parse_args()
    public = args.public or args.with_board
    build = root / (build_name + "-public" if public else build_name)
    exe = build / binary
    dest = root / "dist"
    if public:
        cache = (build / "CMakeCache.txt").read_text(encoding="utf-8").splitlines()
        if (
            "VECTORRF_PUBLIC_PACKAGE:BOOL=ON" not in cache
            or b"board-serial.txt" not in exe.read_bytes()
        ):
            raise ValueError("Rebuild with -DVECTORRF_PUBLIC_PACKAGE=ON before packaging")
        dest /= "standalone" if args.with_board else "public"
    dest.mkdir(parents=True, exist_ok=True)
    return public, args.with_board or not public, exe, dest / filename
