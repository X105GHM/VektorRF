"""Stdio bridge for a local MCP client. No listener or hosted model."""

import sys
from typing import Any

from mcp.server.fastmcp import FastMCP
from vectorrf import Client

app = FastMCP("VectorRF")
radio = Client()


@app.tool()
def receiver_status() -> dict[str, Any]:
    """Get spectrum state, acquisition ID, units, timing and available access."""
    return radio.call("status")


@app.tool()
def strongest_peaks(limit: int = 10) -> dict[str, Any]:
    """Read 1 to 100 local maxima in Hz and dBFS. Peaks alone do not identify signals."""
    return radio.call("peaks", limit=limit)


@app.tool()
def spectrum_bins(offset: int = 0, count: int = 128) -> dict[str, Any]:
    """Read up to 512 original bins. Frequency = first_bin_hz + (offset + index) * bin_hz."""
    if offset < 0 or not 1 <= count <= 512:
        raise ValueError("Expected offset >= 0 and count in 1..512")
    return radio.call("spectrum", offset=offset, count=count)


if "--control" in sys.argv:

    @app.tool()
    def configure_receiver(
        center_hz: float | None = None,
        span_hz: float | None = None,
        gain_db: int | None = None,
        window: str | None = None,
        points: int | None = None,
        detector: str | None = None,
        trace: str | None = None,
        flatness: str | None = None,
    ) -> dict[str, Any]:
        """Apply and run a spectrum measurement. Use Hz and 0..70 dB. Window hann/rectangle,
        points 0 (auto), 2048, 4096, 8192 or 16384, detector peak/negative/rms/sample,
        trace write/max/min/average, flatness auto/off/guard (guard may start a sweep). Check ready and run_id before using data."""
        return radio.call("configure", **{k: v for k, v in locals().items() if v is not None})

    @app.tool()
    def start_receiver() -> dict[str, Any]:
        """Resume spectrum reception."""
        return radio.call("start")

    @app.tool()
    def stop_receiver() -> dict[str, Any]:
        """Stop the spectrum measurement, retaining its last trace."""
        return radio.call("stop")


if __name__ == "__main__":
    app.run(transport="stdio")
