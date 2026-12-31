"""Materialize only the pinned reference in an empty build folder. No device I/O."""

import subprocess
import sys
import zipfile
from pathlib import Path

root = Path(__file__).resolve().parents[2]
repo = root / ".local/hdl"
rev = "9e5c301e6677b429a8217c9c0c3d12abd91826ff"
dest = Path.cwd()
if (dest / "src").exists() or not dest.is_relative_to(root / "build-fpga"):
    raise SystemExit("Use a new folder below build-fpga")
subprocess.run(
    ["git", "-C", repo, "archive", "--format=zip", f"--output={dest / 'src.zip'}", rev, "src"],
    check=True,
)
with zipfile.ZipFile("src.zip") as archive:
    archive.extractall()
if "--reference" in sys.argv:
    sys.exit(0)

lib = Path("src/libresdr_b210.srcs/sources_1/imports/lib")
core = lib / "esdr_b210/top/b200_core.v"
radio = lib / "radio_200/radio_legacy.v"


def replace_once(text, old, new):
    if text.count(old) != 1:
        raise ValueError(f"Unexpected reference layout at {old}")
    return text.replace(old, new)


# Only the first channel exposes the settings register. Leave the TX chain alone.
text = core.read_text(encoding="latin1")
if text.count(".USER_SETTINGS(0)") != 2:
    raise ValueError("Unexpected radio count")
core.write_text(text.replace(".USER_SETTINGS(0)", ".USER_SETTINGS(1)", 1), encoding="latin1")

text = radio.read_text(encoding="latin1")
text = replace_once(
    text,
    "reg [63:0]     rb_data_user;",
    """reg [63:0]     rb_data_user;
   wire [31:0] vrf_config;""",
)
text = replace_once(
    text,
    "wire [31:0] user_reg_0_value, user_reg_1_value;",
    """wire [31:0] user_reg_0_value, user_reg_1_value;
      assign vrf_config = user_reg_0_value;""",
)
text = replace_once(
    text,
    "default : rb_data_user",
    """8'd1 : rb_data_user <= 64'h0001000031465256;
            default : rb_data_user""",
)
text = replace_once(
    text,
    "always @* rb_data_user <= 64'd0;",
    """assign vrf_config = 0;
      always @* rb_data_user <= 64'd0;""",
)
text = replace_once(
    text,
    ".sample(sample_rx), .run(run_rx), .strobe(strobe_rx)",
    ".sample(vrf_iq), .run(run_rx), .strobe(vrf_valid)",
)
text = replace_once(
    text,
    "new_rx_framer #(",
    """wire [31:0] vrf_iq;
   wire vrf_valid;
   generate if (USER_SETTINGS == 1) begin : spectrum_path
      vrf_rx vrf (.clk(radio_clk), .rst(radio_rst), .running(run_rx),
         .mode_i(vrf_config), .ticks(vita_time), .valid_i(vrf_valid), .data_i(vrf_iq),
         .ready_i(1'b1), .valid_o(strobe_rx), .data_o(sample_rx), .last_o());
   end else begin : original_path
      assign strobe_rx = vrf_valid;
      assign sample_rx = vrf_iq;
   end endgenerate

   new_rx_framer #(""",
)
radio.write_text(text, encoding="latin1")
subprocess.run([sys.executable, Path(__file__).with_name("rom.py")], check=True)
