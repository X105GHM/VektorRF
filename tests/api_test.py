"""Exercise the actual local transport and UI dispatch using the test receiver."""

import math
import os
import subprocess
import sys
import time
from contextlib import contextmanager
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from vectorrf import ApiError, Client


@contextmanager
def receiver(executable, mode, *options):
    with subprocess.Popen(
        [executable, "--simulate", "--api", mode, *options],
        env={**os.environ, "QT_QPA_PLATFORM": "offscreen"},
    ) as app:
        try:
            client = Client(f"VectorRF-test-{app.pid}")
            for _ in range(120):
                if app.poll() is not None:
                    raise RuntimeError(f"Exited with {app.returncode}")
                try:
                    state = client.call("status")
                    break
                except OSError:
                    time.sleep(0.05)
            else:
                raise TimeoutError("API did not start")
            assert state["access"] == mode
            if state["active"]:
                assert state["simulation"]
            yield client
        finally:
            app.terminate()


def reject(client, code, method, **params):
    try:
        client.call(method, **params)
    except ApiError as exc:
        assert exc.code == code, exc
    else:
        raise AssertionError(method)


def check_receiver_api(executable):
    with receiver(executable, "read") as rx:
        reject(rx, "read_only", "stop")
        reject(rx, "read_only", "configure", center_hz=100e6)
        reject(rx, "unknown_method", "transmit")
        reject(rx, "invalid_params", "peaks", limit=0)
        reject(rx, "invalid_params", "status", path="test")
        frame = rx.wait_frame(rx.call("status")["run_id"])
        assert len(frame["dbfs"]) == frame["points"] > 0
        assert all(map(math.isfinite, frame["dbfs"]))

    with receiver(executable, "control") as rx:
        original = rx.call("status")
        reject(rx, "invalid_params", "configure", gain_db=71, center_hz=101e6)
        reject(rx, "invalid_params", "configure", span_hz=200e6, center_hz=75e6)
        reject(rx, "invalid_params", "configure", gain_db=12.5)
        reject(rx, "invalid_params", "configure", window="other")
        reject(rx, "invalid_params", "configure", tx=True)
        reject(rx, "invalid_params", "configure", flatness="other")
        assert original["flatness"] == "auto"
        assert rx.call("status")["run_id"] == original["run_id"]
        change = rx.call(
            "configure",
            center_hz=100e6,
            span_hz=2e6,
            gain_db=22,
            window="rectangle",
            detector="rms",
            trace="average",
            flatness="off",
        )
        assert change["run_id"] > original["run_id"] and not change["ready"]
        frame = rx.wait_frame(change["run_id"])
        assert frame["center_hz"] == 100e6 and frame["gain_db"] == 22
        assert frame["flatness"] == "off" and frame["edge_boost_db"] == 0
        assert frame["detector"] == "rms" and frame["trace"] == "average"
        assert frame["first_bin_hz"] == 99e6 and frame["window"] == "rectangle"
        assert frame["bin_hz"] * frame["points"] == 2e6
        stopped = rx.call("stop")
        assert not stopped["running"]
        assert stopped["ready"]
        trace = rx.call("spectrum")
        part = rx.call("spectrum", offset=4, count=16)
        assert part["dbfs"] == trace["dbfs"][4:20] and part["offset"] == 4
        reject(rx, "invalid_params", "spectrum", offset=trace["points"], count=2)
        reject(rx, "invalid_params", "spectrum", count=0)
        peaks = rx.call("peaks", limit=5)
        assert trace["frame_id"] == peaks["frame_id"]
        top = peaks["peaks"][0]
        assert top["dbfs"] == max(trace["dbfs"])
        assert top["hz"] == trace["first_bin_hz"] + top["bin"] * trace["bin_hz"]
        started = rx.call("start")
        assert started["running"] and started["run_id"] > change["run_id"]
        rx.wait_frame(started["run_id"])
        sweep = rx.call("configure", center_hz=342.5e6, span_hz=35e6, trace="write")
        frame = rx.wait_frame(sweep["run_id"])
        assert frame["sweep"] and frame["first_bin_hz"] == frame["start_hz"] + 0.5 * frame["bin_hz"]
        assert all(map(math.isfinite, frame["dbfs"]))

    with receiver(executable, "control", "--protocol") as rx:
        state = rx.call("status")
        assert not state["active"] and not state["running"] and not state["ready"]
        reject(rx, "inactive", "start")
        reject(rx, "inactive", "spectrum")
    print("Local access, tabs, control, full trace, peak frequencies and sweep verified")


if __name__ == "__main__":
    check_receiver_api(sys.argv[1])
