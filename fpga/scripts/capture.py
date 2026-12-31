"""RX-only lab adapter for an already opened VRF1-capable UHD device.

Requires exclusive control of RX0, no active streams and enable_user_regs.
This module does not open a device, load an image, or write flash.
"""

import struct

import numpy as np

SIGNATURE = 0x0001000031465256
WORDS = 2054


def capture(usrp, *, groups=1, decimate=False, rectangular=False, long_peak=False):
    """Return canonical VRF1 bytes from a finite RX command, or fail closed."""
    import sys

    import uhd

    # On this Windows UHD build even a read-only get_user_settings_iface()
    # can corrupt the heap on teardown. Native C++ owns the live receiver.
    if (
        sys.platform == "win32"
        and isinstance(usrp, uhd.usrp.MultiUSRP)
        and uhd.get_version_string().startswith("4.8.0.0")
    ):
        raise RuntimeError("Use the native FPGA FFT tab for UHD 4.8.0.0 on Windows")

    if not isinstance(groups, int) or not 1 <= groups <= 256:
        raise ValueError("groups must be in 1..256")
    registers = usrp.get_user_settings_iface(0)
    if registers is None or registers.peek64(8) != SIGNATURE:
        raise RuntimeError("RX0 does not advertise VRF1 v1")
    if registers.peek32(0) != 0:
        raise RuntimeError("RX0 user register is already in use")
    flags = int(bool(decimate)) | (int(bool(long_peak)) << 1) | (int(bool(rectangular)) << 2)
    frames = 64 if long_peak else 8
    rate = usrp.get_rx_rate(0)
    if rate <= 0:
        raise ValueError("Invalid sample rate")
    mode = 0x56520100 | flags
    args = uhd.usrp.StreamArgs("sc16", "sc16")
    args.channels = [0]
    stream = usrp.get_rx_stream(args)
    metadata = uhd.types.RXMetadata()
    samples = np.empty((1, 4096), dtype=np.uint32)
    result = np.empty(groups * WORDS, dtype="<u4")
    timeout = max(1.0, 4 * frames * 1024 * (1 + (flags & 1)) / rate)
    cmd = uhd.types.StreamCMD(uhd.types.StreamMode.num_done)
    cmd.num_samps = len(result)
    cmd.stream_now = True
    active = False
    try:
        registers.poke32(0, mode)
        if registers.peek32(0) != mode:
            raise RuntimeError("Mode readback mismatch")
        stream.issue_stream_cmd(cmd)
        active = True
        offset = 0
        while offset < len(result):
            n = stream.recv(samples, metadata, timeout)
            if metadata.error_code != uhd.types.RXMetadataErrorCode.none or n <= 0:
                raise RuntimeError(metadata.strerror())
            if n > len(result) - offset:
                raise RuntimeError("Extra RX words")
            # sc16 host memory contains signed I,Q pairs. Recover the FPGA word I:Q.
            pair = samples[0, :n].view(np.uint16).reshape(-1, 2)
            result[offset : offset + n] = (pair[:, 0].astype(np.uint32) << 16) | pair[:, 1]
            offset += n
        active = False
    finally:
        try:
            if active:
                stop = uhd.types.StreamCMD(uhd.types.StreamMode.stop_cont)
                stop.stream_now = True
                stream.issue_stream_cmd(stop)
        finally:
            registers.poke32(0, 0)
            if registers.peek32(0) != 0:
                raise RuntimeError("Failed to restore raw RX")
    for seq, packet in enumerate(result.reshape(-1, WORDS)):
        magic, fmt, actual, ticks, lost = struct.unpack_from("<IIIQI", packet)
        if (magic, fmt, actual, lost) != (0x31465256, 0x010A0000 | (frames << 8) | flags, seq, 0):
            raise RuntimeError(f"Bad VRF1 header at group {seq}, tick {ticks}")
        if np.any(packet[7::2] > 65535):
            raise RuntimeError("Invalid 48-bit power payload")
    return result.tobytes()
