"""Trim recorded lead-in and level-match each group before import. Requires NumPy and SciPy."""
from pathlib import Path
import numpy as np
from scipy.io import wavfile
from generate_canal_audio import LOOPS

src = Path(__file__).resolve().parents[1] / "Saved/Canal/Audio"
out = src / "Master"
out.mkdir(exist_ok=True)
for path in src.glob("*.wav"):
    rate, data = wavfile.read(path)
    assert data.dtype == np.int16 and rate == 44100
    x = data.astype(float) / 32768.
    name = path.stem
    if name in LOOPS:
        # Soft limit isolated raindrops without raising the entire bed to their level.
        x = .8 * np.tanh(x * (.052 / np.sqrt(np.mean(x*x))) / .8)
    else:
        x = x.mean(axis=1)
        hits = np.flatnonzero(np.abs(x) > .09 * np.abs(x).max())
        x = x[max(0, hits[0] - int(.012*rate)):hits[-1]+int(.16*rate)]
        x[:32] *= np.linspace(0, 1, 32)
        x[-512:] *= np.linspace(1, 0, 512)
        x *= .78 / np.abs(x).max()
    wavfile.write(out / f"SW_{name}.wav", rate, (x * 32767).astype(np.int16))
    print(name, len(x)/rate, round(float(np.sqrt(np.mean(x*x))), 3))
