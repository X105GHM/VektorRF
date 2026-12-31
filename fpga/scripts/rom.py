"""Emit integer ROMs before VHDL analysis. No floating point hardware."""

from math import cos, sin, tau
from pathlib import Path

n = 1024
with Path("rom.vhd").open("w", encoding="ascii") as out:
    print("library ieee; use ieee.numeric_std.all; use work.dsp_pkg.all; package rom is", file=out)
    for name, length, f in [
        ("hann", n, lambda x: (1 - cos(x)) / 2),
        ("tw_re", n // 2, cos),
        ("tw_im", n // 2, lambda x: -sin(x)),
    ]:
        print(f"constant {name} : coeff_array(0 to {length - 1}) := (", file=out)
        print(
            ",\n".join(f"to_signed({round(f(tau * i / n) * 65536)},18)" for i in range(length)),
            file=out,
        )
        print(");", file=out)
    print("end package;", file=out)
