"""Local VectorRF client. Uses only Python's standard library."""

import argparse
import json
import os
import socket
import tempfile
import time


class ApiError(RuntimeError):
    def __init__(self, code, message):
        super().__init__(f"{code}: {message}")
        self.code = code


class Client:
    def __init__(self, endpoint="VectorRF-v1"):
        self.endpoint = endpoint

    def call(self, method, **params):
        request = json.dumps({"method": method, "params": params}, allow_nan=False).encode() + b"\n"
        if len(request) > 8192:
            raise ValueError("Request exceeds 8192 bytes")
        data = bytearray()

        def read_line(read):
            while not data.endswith(b"\n"):
                chunk = read(65536)
                if not chunk or len(data) + len(chunk) > 8 * 1024 * 1024:
                    raise ApiError("transport", "Incomplete or oversized response")
                data.extend(chunk)

        if os.name == "nt":
            with open("\\\\.\\pipe\\" + self.endpoint, "r+b", buffering=0) as pipe:
                if pipe.write(request) != len(request):
                    raise ApiError("transport", "Short pipe write")
                read_line(pipe.read)
        else:
            with socket.socket(socket.AF_UNIX) as conn:
                conn.settimeout(6)
                conn.connect(os.path.join(tempfile.gettempdir(), self.endpoint))
                conn.sendall(request)
                read_line(conn.recv)
        reply = json.loads(data)
        if reply.get("version") != 1:
            raise ApiError("version", "Expected VectorRF API v1")
        if "error" in reply:
            err = reply["error"]
            raise ApiError(err["code"], err["message"])
        return reply["result"]

    def wait_frame(self, run_id, timeout=30):
        """Wait for a complete trace from exactly the requested acquisition."""
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            state = self.call("status")
            if state["run_id"] != run_id or not state["active"]:
                raise ApiError("changed", "Acquisition was replaced")
            if state.get("error"):
                raise ApiError("receiver", state["error"])
            if state["ready"]:
                frame = self.call("spectrum")
                if frame["run_id"] != run_id:
                    raise ApiError("changed", "Acquisition was replaced")
                return frame
            if not state["running"]:
                raise ApiError("stopped", "Acquisition stopped")
            time.sleep(0.05)
        raise TimeoutError("No complete trace in time")


def main():
    parser = argparse.ArgumentParser(description="VectorRF local receiver API")
    parser.add_argument(
        "method", choices=["status", "spectrum", "peaks", "configure", "start", "stop"]
    )
    parser.add_argument("--center-hz", type=float)
    parser.add_argument("--span-hz", type=float)
    parser.add_argument("--gain-db", type=int)
    parser.add_argument("--points", type=int)
    parser.add_argument("--limit", type=int)
    parser.add_argument("--offset", type=int)
    parser.add_argument("--count", type=int)
    parser.add_argument("--flatness", choices=["auto", "off", "guard"])
    parser.add_argument("--window", choices=["hann", "rectangle"])
    parser.add_argument("--detector", choices=["peak", "negative", "rms", "sample"])
    parser.add_argument("--trace", choices=["write", "max", "min", "average"])
    parser.add_argument("--watch", type=float, help="Poll every N seconds (minimum 0.05)")
    args = vars(parser.parse_args())
    method = args.pop("method")
    watch = args.pop("watch")
    if watch is not None and (
        method not in ("status", "spectrum", "peaks") or not 0.05 <= watch <= 3600
    ):
        parser.error("--watch requires a read method and 0.05 to 3600 seconds")
    client = Client()
    try:
        while True:
            try:
                result = client.call(method, **{k: v for k, v in args.items() if v is not None})
                print(json.dumps(result, separators=(",", ":"), allow_nan=False), flush=True)
            except ApiError as exc:
                if not watch or exc.code != "not_ready":
                    raise
            if not watch:
                return
            time.sleep(watch)
    except KeyboardInterrupt:
        return
    except FileNotFoundError:
        parser.exit(1, "VectorRF: Start VectorRF and select API · Lesen or API · Steuern.\n")
    except (OSError, ApiError, ValueError) as exc:
        parser.exit(1, f"VectorRF: {exc}\n")


if __name__ == "__main__":
    main()
