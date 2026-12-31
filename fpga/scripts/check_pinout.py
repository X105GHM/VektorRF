"""Verify the miniRev0 drawing against routed Vivado ports. Offline only."""

import csv
import hashlib
import re
from pathlib import Path

import pymupdf

aliases = {
    "CLK_40M_DAC_DIN": "CLK-40M-DAC-SDI",
    "CLK_40MHz_FPGA": "CLK-40M-FPGA",
    "PPS_IN_EXT": "PPS-IN",
    "REF_CLK_REQ": "CLKIN-10MHz-REQ",
    "PPS_LED_inv": "USER_LED_G",
    "LED_USER_R": "USER_LED_B",
    "REF_IS_10M_detect_inv": "USER_LED_R",
    "REF_LOCKED_inv": "EXTCLK-LOCK",
    "FX3_EXTINT": "FX3-INTn",
    "IFCLK": "FX3-PCLK",
    "FPGA_RXD0": "FPGA_UART_RX",
    "FPGA_TXD0": "FPGA_UART_TX",
    "sda": "FPGA-I2C-SDA",
    "scl": "FPGA-I2C-SCL",
}
for n in "12":
    for port, net in [
        ("SFDX{}_RX", "TRX"),
        ("SFDX{}_TX", "TRX-RX"),
        ("SRX{}_RX", "RX2"),
        ("SRX{}_TX", "TRX-TX"),
    ]:
        aliases[port.format(n)] = f"cFE-SEL{n}-{net}"
    aliases[f"tx_enable{n}"] = f"cTXDRV-PWEN{n}"
    for suffix, color in [("R", "R"), ("inv", "G"), ("B", "B")]:
        aliases[f"LED_RX{n}_{suffix}"] = f"cLED{n}-RX2-{color}"
    for suffix, color in [("TX_inv", "R"), ("RX_inv", "G"), ("B", "B")]:
        aliases[f"LED_TXRX{n}_{suffix}"] = f"cLED{n}-TRX-{color}"


def canonical(label):
    label = aliases.get(label, label).replace("GPIF_D", "FX3-DQ").replace("GPIF_CTL", "FX3-CTL")
    return re.sub("[^A-Za-z0-9]", "", label.replace("fp_gpio", "FPGA_GPIO")).upper()


def check():
    pdf = Path("schematics/miniRev0.pdf")
    if (
        hashlib.sha256(pdf.read_bytes()).hexdigest()
        != "d222e3524cd8b1aac4b365832cb0a6c3d83656b2feb9e972bb832dfb14c34a38"
    ):
        raise ValueError("Unexpected schematic version")
    with pymupdf.open(pdf) as doc:
        pages = {n: doc[n - 1].get_text("words") for n in (13, 14, 15, 16, 18)}
    if Path("reference.csv").read_bytes() != Path("spectrum.csv").read_bytes():
        raise ValueError("I/O properties changed")
    ports = list(csv.DictReader(Path("spectrum.csv").read_text().splitlines()))
    if len(ports) != 140 or len({p["pin"] for p in ports}) != 140:
        raise ValueError("Unexpected port count")
    rows = []
    for port in ports:
        name, pin = port["port"], port["pin"]
        found = [
            (n, w[4])
            for n, words in pages.items()
            for x, y, _, _, s, *_ in words
            if s == pin
            for w in words
            if abs(w[1] - y) < 1.9 and abs(w[0] - x) < 170 and canonical(name) == canonical(w[4])
        ]
        if len(found) != 1:
            raise ValueError(f"{name} at {pin}: connections {found}")
        page, net = found[0]
        if port["standard"] != ("LVCMOS33" if page in (13, 16) else "LVCMOS18"):
            raise ValueError(f"Incorrect voltage at {pin}")
        rows.append([page, net, pin, name, port["standard"], port["direction"]])
    with open("pinout.csv", "w", newline="") as out:
        writer = csv.writer(out)
        writer.writerow(["page", "net", "pin", "port", "standard", "direction"])
        writer.writerows(sorted(rows))
    print(len(rows), "routed ports match miniRev0. See pinout.csv for aliases.")


if __name__ == "__main__":
    check()
