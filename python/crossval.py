#!/usr/bin/env python3
"""Independent cross-check of the C++ comparison metrics.

Re-implements latency alignment, K-weighted level matching and 1/3-octave band
differences with numpy/scipy (different code, different FFT, Welch PSD) and checks
that `npb compare --json` agrees. Used in CI so a regression in either implementation
is caught.

usage: crossval.py A.wav B.wav npb_compare.json
"""
import json
import sys

import numpy as np
from scipy import signal
from scipy.io import wavfile


def read(path):
    fs, x = wavfile.read(path)
    x = x.astype(np.float64)
    if x.dtype.kind == "i" or np.max(np.abs(x)) > 2.0:
        x /= 2 ** 31 if np.max(np.abs(x)) > 2 ** 23 else 2 ** 23
    if x.ndim > 1:
        x = x.mean(axis=1)
    return fs, x


def k_weight(x, fs):
    # BS.1770 stage 1 (shelf) and stage 2 (RLB high-pass), same analog prototypes as the C++ code
    f0, G, Q = 1681.974450955533, 3.999843853973347, 0.7071752369554196
    K = np.tan(np.pi * f0 / fs)
    Vh, Vb = 10 ** (G / 20), (10 ** (G / 20)) ** 0.4996667741545416
    a0 = 1 + K / Q + K * K
    b = [(Vh + Vb * K / Q + K * K) / a0, 2 * (K * K - Vh) / a0, (Vh - Vb * K / Q + K * K) / a0]
    a = [1, 2 * (K * K - 1) / a0, (1 - K / Q + K * K) / a0]
    y = signal.lfilter(b, a, x)
    f0, Q = 38.13547087602444, 0.5003270373238773
    K = np.tan(np.pi * f0 / fs)
    a0 = 1 + K / Q + K * K
    return signal.lfilter([1, -2, 1], [1, 2 * (K * K - 1) / a0, (1 - K / Q + K * K) / a0], y)


def main(a_path, b_path, json_path):
    fs, a = read(a_path)
    fsb, b = read(b_path)
    assert fs == fsb
    ref = json.load(open(json_path))["comparison"]

    n = min(len(a), len(b), 12 * fs)
    corr = signal.correlate(b[:n], a[:n], mode="full", method="fft")
    lags = signal.correlation_lags(n, n, mode="full")
    max_lag = int(0.25 * fs)
    sel = np.abs(lags) <= max_lag
    lag = int(lags[sel][np.argmax(corr[sel])])
    if lag >= 0:
        m = min(len(a), len(b) - lag)
        a2, b2 = a[:m], b[lag:lag + m]
    else:
        m = min(len(b), len(a) + lag)
        a2, b2 = a[-lag:-lag + m], b[:m]

    la = 10 * np.log10(np.mean(k_weight(a2, fs) ** 2))
    lb = 10 * np.log10(np.mean(k_weight(b2, fs) ** 2))
    b2 = b2 * 10 ** (-(lb - la) / 20)

    f, pa = signal.welch(a2, fs, window="hann", nperseg=8192, noverlap=4096)
    _, pb = signal.welch(b2, fs, window="hann", nperseg=8192, noverlap=4096)
    diffs = []
    for fc in ref["band_freqs"]:
        lo, hi = fc / 2 ** (1 / 6), fc * 2 ** (1 / 6)
        m_ = (f >= lo) & (f <= hi)
        if not m_.any():
            m_ = np.abs(f - fc) == np.min(np.abs(f - fc))
        diffs.append(10 * np.log10(pb[m_].sum() / pa[m_].sum()))
    diffs = np.array(diffs)

    errors = []
    if lag != ref["latency_samples"]:
        errors.append(f"latency: python {lag} vs npb {ref['latency_samples']}")
    if abs((lb - la) - ref["loudness_diff_db"]) > 0.05:
        errors.append(f"level diff: python {lb - la:.3f} vs npb {ref['loudness_diff_db']:.3f}")
    worst = np.max(np.abs(diffs - np.array(ref["band_diff_db"])))
    if worst > 0.25:
        errors.append(f"band diff disagreement up to {worst:.3f} dB")
    print(f"latency {lag}, level diff {lb - la:.3f} dB, max band disagreement {worst:.3f} dB")
    if errors:
        print("MISMATCH:\n  " + "\n  ".join(errors))
        return 1
    print("C++ and Python implementations agree.")
    return 0


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:4]))
