"""Independent fixed-point model and numerical check against double-precision FFT."""

import sys

import numpy as np

N = 1024
FIR = np.array(
    [
        -8,
        0,
        70,
        0,
        -247,
        0,
        643,
        0,
        -1415,
        0,
        2883,
        0,
        -6101,
        0,
        20561,
        32764,
        20561,
        0,
        -6101,
        0,
        2883,
        0,
        -1415,
        0,
        643,
        0,
        -247,
        0,
        70,
        0,
        -8,
    ]
)
HANN = np.rint(np.hanning(N + 1)[:-1] * 65536).astype(np.int64)
REVERSE = [int(f"{k:010b}"[::-1], 2) for k in range(N)]


def rnd(x, shift):
    return (x + (1 << (shift - 1))) >> shift


def fft(i, q):
    size = N
    while size > 1:
        d = size // 2
        w = np.exp(-2j * np.pi * np.arange(d) / size)
        c = np.rint(w.real * 65536).astype(np.int64)
        s = np.rint(w.imag * 65536).astype(np.int64)
        a, b = np.split(i.reshape(-1, size), 2, axis=1)
        u, v = np.split(q.reshape(-1, size), 2, axis=1)
        x, y = rnd(a - b, 1), rnd(u - v, 1)
        i = np.concatenate((rnd(a + b, 1), rnd(x * c - y * s, 16)), axis=1)
        q = np.concatenate((rnd(u + v, 1), rnd(x * s + y * c, 16)), axis=1)
        size = d
    z = (i + 1j * q).reshape(-1, N)[:, REVERSE]
    return np.fft.fftshift(z, axes=-1)


def power(data, flags):
    if flags & 1:
        data = np.array([rnd(np.convolve(x, FIR)[: len(x) : 2], 9) for x in data])
    else:
        data = data * 256
    data = data.reshape(2, -1, N)
    if not flags & 4:
        data = rnd(data * HANN, 16)
    z = fft(*data)
    ref = np.fft.fftshift(np.fft.fft(data[0] + 1j * data[1]) / N, axes=-1)
    err = np.max(abs(z - ref))
    bits = 22 if flags & 1 else 23
    # Same absolute error budget for both datapaths (20 units of the Q21 baseline).
    assert err * 2 ** (21 - bits) < 20, err
    print(f"flags={flags}  max complex error {err:.3f} Q{bits} LSB")
    return rnd(z.real.astype(np.int64) ** 2 + z.imag.astype(np.int64) ** 2, 2 * bits - 42)


def vectors():
    rng = np.random.default_rng(20261229)
    golden = []
    with open("input.txt", "w", encoding="ascii") as out:
        # A partial acquisition is cancelled. A held output then forces one whole group drop.
        # Exercise all eight combinations of FIR, accumulation and window.
        cases = [
            (0, 0, 0, 0),
            (0, 3, 19000, 0),
            (5, 2, 0, 1),
            (4, 1, 0, 0),
            (3, 1, 0, 0),
            (1, 1, 0, 1),
            (2, 1, 0, 1),
            (6, 1, 0, 0),
            (7, 1, 0, 1),
        ]
        for flags, repeats, stall, gaps in cases:
            group = 64 if flags & 2 else 8
            factor = 2 if flags & 1 else 1
            length = group * N * factor
            total = repeats * length
            t = np.arange(total)
            x = rng.integers(-3000, 3000, (2, total), dtype=np.int64)
            if repeats:
                # A one-frame positive-frequency burst, then negative-frequency content.
                tone = np.exp(2j * np.pi * 73 * t[: N * factor] / (N * factor))
                x[:, : len(tone)] = np.rint([tone.real * 16384, tone.imag * 16384])
                x[:, len(tone) : 2 * len(tone)] = np.rint([tone.real * 8192, -tone.imag * 8192])
                if flags == 4:
                    x[:, 2 * N : 3 * N] = np.array([[-32768], [32767]])
                    x[:, 3 * N : 4 * N] = 0
                    x[:, 3 * N] = -32768
                if flags == 5:
                    x[:, -length:] = 0
            if flags == 0 and repeats:
                np.asarray(x[:, :length].T, dtype="<i2").tofile("first_group.sc16")
            padded = np.pad(x, ((0, 0), (0, N * factor)))
            ids = [0, 2] if stall else list(range(repeats))
            print(f"{0x56520100 | flags:08X} {padded.shape[1]} {stall} {len(ids)} {gaps}", file=out)
            words = ((padded[0] & 65535) << 16) | (padded[1] & 65535)
            out.writelines(f"{v:08X}\n" for v in words)
            if not repeats:
                continue
            rows = power(x, flags).reshape(repeats, group, N).max(axis=1)
            for j in ids:
                header = [
                    0x31465256,
                    0x010A0000 | (group << 8) | flags,
                    j,
                    j * length,
                    2,
                    int(j == 2 and stall != 0),
                ]
                golden.extend(header)
                golden.extend(rows[j].astype("<u8").view("<u4").tolist())
    np.save("expected.npy", np.array(golden, dtype="<u4"))
    response = abs(np.fft.rfft(FIR, 65536)) / 65536
    stop = 20 * np.log10(response[int(0.32 * 65536) :].max())
    ripple = np.max(abs(20 * np.log10(response[: int(0.18 * 65536)])))
    print(f"FIR ripple 0..0.18 Fs {ripple:.4f} dB, stopband 0.32..0.5 Fs {stop:.2f} dB")
    assert ripple < 0.05 and stop < -46


def verify():
    actual = np.loadtxt("output.txt", dtype="<u4", converters={0: lambda x: int(x, 16)})
    expected = np.load("expected.npy")
    np.testing.assert_array_equal(actual, expected)
    actual.tofile("validated.vrf")
    print(f"{len(actual)} words match exactly, {len(actual) // 2054} packets")


def recorded(path):
    """Use one real 8192-sample group and a separate zero tail for simulator drain."""
    data = np.fromfile(path, dtype="<i2", count=N * 8 * 2).reshape(-1, 2).T.astype(np.int64)
    if data.shape != (2, N * 8) or np.any(np.ptp(data, axis=1) == 0):
        raise ValueError("Expected 8192 changing I/Q pairs")
    padded = np.pad(data, ((0, 0), (0, N)))
    with open("input.txt", "w", encoding="ascii") as out:
        print("56520100 9216 0 1 0", file=out)
        out.writelines(f"{v:08X}\n" for v in ((padded[0] & 65535) << 16) | (padded[1] & 65535))
    peak = power(data, 0).max(axis=0).astype("<u8")
    header = np.array([0x31465256, 0x010A0800, 0, 0, 2, 0], dtype="<u4")
    np.save("expected.npy", np.concatenate([header, peak.view("<u4")]))


if __name__ == "__main__":
    if "--verify" in sys.argv:
        verify()
    elif "--iq" in sys.argv:
        recorded(sys.argv[sys.argv.index("--iq") + 1])
    else:
        vectors()
