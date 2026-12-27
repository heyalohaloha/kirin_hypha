"""N1830 の HarmonicsOS の行の入力を作る（表の式と同じ：2x/4x で clip して FFT で 48k 相当へ戻す）。
使い方: python3 -B harmonics_os.py <出力の folder>"""
import sys
from pathlib import Path
import numpy as np
from scipy.signal import resample

out = Path(sys.argv[1]); out.mkdir(parents=True, exist_ok=True)
N = 65536
for fs in (44100, 48000, 88200, 96000, 176400, 192000):
    k = round(1000 * N / fs)
    for lev in (-6, -18, -30):
        a = 10 ** (lev / 20)
        (out / f'{fs}-{lev}-pre.f32').write_bytes((a * np.sin(2 * np.pi * k * np.arange(N) / N)).astype('<f4').tobytes())
        for os in (2, 4):
            x = a * np.sin(2 * np.pi * k * np.arange(N * os) / (N * os))
            y = resample(np.clip(x, -0.15, 0.15), N)
            (out / f'{fs}-{lev}-os{os}.f32').write_bytes(y.astype('<f4').tobytes())
