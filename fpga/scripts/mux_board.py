"""Snapshot RX0 radio shim in build-fpga/mixed. Does not touch the reference project."""

from pathlib import Path

src = Path("../board/src/libresdr_b210.srcs/sources_1/imports/lib/radio_200/radio_legacy.v")
text = src.read_text(encoding="latin1")
if text.count("vrf_rx vrf (") != 1 or text.count("64'h0001000031465256") != 1:
    raise ValueError("Unexpected RX0 project")
text = text.replace("vrf_rx vrf (", "vrf_mux mux (").replace(
    "64'h0001000031465256", "64'h0001000131465256"
)
text = text.replace(
    ".ready_i(1'b1), .valid_o(strobe_rx), .data_o(sample_rx), .last_o()",
    ".valid_o(strobe_rx), .data_o(sample_rx)",
)
Path("radio_legacy.v").write_text(text, encoding="latin1")
