"""Only packaged, verified board files. Never copy a developer's .local directory."""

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
