"""Capture one RX-only sc16 validation vector with the approved reference images."""

import hashlib
import os
import time
from pathlib import Path

import numpy as np
import uhd

root = Path(__file__).resolve().parents[1]
images = root / ".local" / "reference" / "B220-Images"
for filename, expected in {
    "usrp_b210_fpga.bin": "7322a2a9052520c8a50646e773bd7359e683cc9bdcf159ee9068753751246ce5",
    "usrp_b200_fw.hex": "cc8e4bc968d91d1a67c63871ce5b2c1613c49676fe363bf2f6e336059899ae5c",
}.items():
    if hashlib.sha256((images / filename).read_bytes()).hexdigest() != expected:
        raise RuntimeError(f"Unexpected reference image: {filename}")
os.environ["UHD_IMAGES_DIR"] = str(images)
serial = (root / ".local" / "board-serial.txt").read_text(encoding="ascii").strip()
if not serial.isalnum() or len(serial) > 40:
    raise ValueError("Invalid board serial")
radio = uhd.usrp.MultiUSRP(f"type=b200,serial={serial},name=LibreSDR_B220mini,num_recv_frames=256")
radio.set_rx_rate(8e6, 0)
radio.set_rx_freq(uhd.types.TuneRequest(2437e6), 0)
radio.set_rx_gain(28, 0)
radio.set_rx_antenna("RX2", 0)
args = uhd.usrp.StreamArgs("sc16", "sc16")
args.channels = [0]
rx = radio.get_rx_stream(args)
time.sleep(0.1)
if not radio.get_rx_sensor("lo_locked", 0).to_bool() or abs(radio.get_rx_rate(0) - 8e6) > 1:
    raise RuntimeError("RX not locked or incorrect rate")
cmd = uhd.types.StreamCMD(uhd.types.StreamMode.num_done)
cmd.num_samps = 16384
cmd.stream_now = True
rx.issue_stream_cmd(cmd)
buf = np.empty((1, 16384), dtype="<u4")
md = uhd.types.RXMetadata()
n = rx.recv(buf, md, 2.0)
if md.error_code != uhd.types.RXMetadataErrorCode.none or n != 16384:
    raise RuntimeError(f"RX {n}: {md.strerror()}")
dest = Path("first_group.sc16")
with dest.open("xb") as file:
    file.write(buf[0, 8192:].tobytes())
print("8192 sc16 RX0 samples at", radio.get_rx_freq(0), "Hz, rate", radio.get_rx_rate(0))
