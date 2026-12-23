"""Numbers for the ear: the spectral balance of every program's render (build/renders, from run_tests.py)."""
import numpy as np, wave, glob
for f in sorted(glob.glob('build/renders/program_*.wav'), key=lambda n: int(n.split('_')[-1][:-4])):
    w = wave.open(f); x = np.frombuffer(w.readframes(-1), '<i2').reshape(-1, 2) / 32768.; m = x.mean(1); N = 8192
    P = np.mean([np.abs(np.fft.rfft(m[i:i+N] * np.hanning(N)))**2 for i in range(0, len(m) - N, 4096)], 0); fr = np.fft.rfftfreq(N, 1 / w.getframerate())
    print(f[-14:], ' '.join('%d-%d %5.1f dB ' % (a, b, 10 * np.log10(P[(fr >= a) & (fr < b)].sum() / P.sum())) for a, b in [(20, 120), (120, 400), (400, 1200), (1200, 4000), (4000, 14000)]))
