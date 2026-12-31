"""Run the optional MCP client and server against an isolated test receiver."""

import asyncio
import sys
from pathlib import Path

from api_test import receiver
from mcp import ClientSession, StdioServerParameters
from mcp.client.stdio import stdio_client


async def check_tools(executable, control):
    with receiver(executable, "control") as radio:
        radio.wait_frame(radio.call("status")["run_id"])
        args = [str(Path(__file__).resolve()), "--serve", radio.endpoint]
        if control:
            args.append("--control")
        params = StdioServerParameters(command=sys.executable, args=args)
        async with stdio_client(params) as (reader, writer):
            async with ClientSession(reader, writer) as session:
                await session.initialize()
                names = {t.name for t in (await session.list_tools()).tools}
                expected = {"receiver_status", "strongest_peaks", "spectrum_bins"}
                if control:
                    expected.update({"configure_receiver", "start_receiver", "stop_receiver"})
                assert names == expected

                async def call(name, **args):
                    result = await session.call_tool(name, args)
                    assert not result.isError, result.content
                    return result.structuredContent

                assert (await call("receiver_status"))["simulation"]
                assert len((await call("strongest_peaks", limit=3))["peaks"]) == 3
                bins = await call("spectrum_bins", offset=4, count=32)
                assert bins["offset"] == 4 and len(bins["dbfs"]) == 32
                assert (await session.call_tool("spectrum_bins", {"count": 513})).isError
                if control:
                    assert not (await call("stop_receiver"))["running"]
                    assert (await call("start_receiver"))["running"]
                    updated = await call("configure_receiver", center_hz=135e6, span_hz=2e6)
                    frame = radio.wait_frame(updated["run_id"])
                    assert frame["center_hz"] == 135e6 and frame["span_hz"] == 2e6


if __name__ == "__main__":
    if sys.argv[1] == "--serve":
        import vectorrf_mcp as bridge

        assert sys.argv[2].startswith("VectorRF-test-")
        bridge.radio = bridge.Client(sys.argv[2])
        bridge.app.run(transport="stdio")
    else:
        asyncio.run(check_tools(sys.argv[1], False))
        asyncio.run(check_tools(sys.argv[1], True))
