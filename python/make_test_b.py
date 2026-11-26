#!/usr/bin/env python3
"""Make a 'B' file with a known difference from A (delay, level, EQ tilt) for cross-validation."""
import sys

import numpy as np
from scipy import signal
from scipy.io import wavfile

fs, a = wavfile.read(sys.argv[1])
a = a.astype(np.float64)
b = np.concatenate([np.zeros(777), a]) * 10 ** (-4 / 20)
bb, aa = signal.butter(1, 3000 / (fs / 2), "low")
b = 0.6 * b + 0.4 * signal.lfilter(bb, aa, b)
wavfile.write(sys.argv[2], fs, b.astype(np.float32))
