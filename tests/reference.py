"""Independent check of complex IQ, periodic Hann gain and FFT bin ordering."""

import io
import subprocess
import sys

import numpy as np

raw = subprocess.check_output([sys.argv[1], "--dump"])
i, q, power = np.loadtxt(io.BytesIO(raw), unpack=True)
window = np.hanning(len(i) + 1)[:-1]
ref = np.fft.fftshift(np.fft.fft((i + 1j * q) * window)) / window.sum()
target = abs(ref) ** 2
np.testing.assert_allclose(power, target, atol=1e-12, rtol=2e-4)
print(f"Maximum absolute power error: {np.max(abs(power - target)):.3e}")
