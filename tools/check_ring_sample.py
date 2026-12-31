#!/usr/bin/env python3
"""リング共振器のサンプル (応用ギャラリー opt_ring) を ofd で解き、厳密解と比べる。

使い方:
    ofdx_test_photonic_samples <フォルダ>          # サンプルを .ofd で書き出す
    python3 tools/check_ring_sample.py <フォルダ> <ofd> [スレッド数]

numpy と scipy が要る。ofd は別リポジトリ (OpenFDTD) のものを subprocess で起動する。
共振波長は、バス導波路が無いリング単体の 2 次元の厳密解 (ベッセル関数) と比べる。
"""
import math
import os
import re
import shutil
import subprocess
import sys

import numpy as np
from scipy.optimize import root
from scipy.special import h1vp, hankel1, jv, jvp, yv, yvp

C = 2.99792458e8
bad = 0


def check(ok, what):
    global bad
    bad += not ok
    print("ok  " if ok else "FAIL", what, flush=True)


def ring_modes(ri, ro, n1, n0, lo, hi):
    """内半径 ri、外半径 ro のリングの共振 [(次数, 波長, 放射だけの Q)]。Ez と dEz/dr が連続"""
    def det(k, m):
        a, b = n1 * k, n0 * k
        g = np.array([
            [jv(m, b * ri), -jv(m, a * ri), -yv(m, a * ri), 0],
            [n0 * jvp(m, b * ri), -n1 * jvp(m, a * ri), -n1 * yvp(m, a * ri), 0],
            [0, jv(m, a * ro), yv(m, a * ro), -hankel1(m, b * ro)],
            [0, n1 * jvp(m, a * ro), n1 * yvp(m, a * ro), -n0 * h1vp(m, b * ro)]], complex)
        with np.errstate(all="ignore"):     # 根から遠い試行では桁あふれしてよい
            return np.linalg.det(g / abs(g).max(0)) * 1e3

    out = {}
    for m in range(5, 80):
        # n0 と n1 の間のどこかにある実効屈折率から始める (高次のモードは Q が低いので残らない)
        for ne in np.linspace(n0 + 0.3 * (n1 - n0), n0 + 0.8 * (n1 - n0), 6):
            k = m / ne / ((ri + ro) / 2)
            s = root(lambda v: (lambda d: [d.real, d.imag])(det(complex(v[0], v[1]) * 1e6, m)),
                     [k / 1e6, -1e-4], tol=1e-13)
            if not s.success or s.x[1] >= 0:
                continue
            lam, q = 2 * math.pi / s.x[0] * 1e-6, -s.x[0] / 2 / s.x[1]
            if lo < lam < hi and q > 1000 and q > out.get(m, (0, 0))[1]:
                out[m] = (float(lam), float(q))
    return [(m, *v) for m, v in sorted(out.items())]


def main():
    folder, ofd = sys.argv[1], os.path.abspath(sys.argv[2])
    threads = sys.argv[3] if len(sys.argv) > 3 else "4"
    d = os.path.join(folder, "run_opt_ring")
    os.makedirs(d, exist_ok=True)
    shutil.copy(os.path.join(folder, "opt_ring.ofd"), d)
    subprocess.run([ofd, "-n", threads, "opt_ring.ofd"], cwd=d, stdout=subprocess.DEVNULL, check=True)
    with open(os.path.join(d, "ofd.log"), encoding="utf-8", errors="replace") as f:
        log = f.read()
    check("normal end" in log, "ofd ends normally")
    rows = []
    for line in log[log.index("=== S-parameters"):].splitlines()[2:]:
        v = re.findall(r"-?\d+\.\d+(?:[eE][+-]?\d+)?", line)
        if len(v) != 9:
            break
        rows.append([float(x) for x in v])
    a = np.array(rows)
    lam, s = C / a[:, 0], 10 ** (a[:, 1::2] / 10)
    thru, drop, add = s[:, 1], s[:, 2], s[:, 3]

    peaks = []
    for i in range(1, len(lam) - 1):
        if drop[i] < 0.5 or drop[i] < drop[i - 1] or drop[i] <= drop[i + 1]:
            continue
        q = np.polyfit(a[i - 1:i + 2, 0] - a[i, 0], drop[i - 1:i + 2], 2)
        f0 = a[i, 0] - q[1] / 2 / q[0]
        lo = hi = i
        while lo > 0 and drop[lo] > drop[i] / 2:
            lo -= 1
        while hi < len(lam) - 1 and drop[hi] > drop[i] / 2:
            hi += 1
        cross = [np.interp(drop[i] / 2, [drop[e], drop[e + g]], [a[e, 0], a[e + g, 0]]) for e, g in ((lo, 1), (hi, -1))]
        peaks.append((C / f0, abs(cross[1] - cross[0]), i))

    exact = ring_modes(4.74e-6, 5.26e-6, 2.0533, 1.444, 1.495e-6, 1.62e-6)
    print("exact :", [(m, round(l * 1e9, 2), round(q)) for m, l, q in exact])
    for l, w, i in peaks:
        print("ofd   : %.2f nm  through %.3f  drop %.3f  add %.3f  Q %.0f" % (l * 1e9, thru[i], drop[i], add[i], C / l / w))
    inside = [p for p in peaks if 1.495e-6 < p[0] < 1.62e-6]
    check(len(exact) == 4 and len(inside) == 4, "four resonances in the band")
    if len(exact) == len(inside):
        off = max(abs(p / e[1] - 1) for (p, _, _), e in zip(sorted(inside, reverse=True), exact))
        print("largest shift from the exact ring: %.3f %%" % (100 * off))
        check(off < 2e-3, "the resonances are where the exact solution puts them (0.2 %)")
    check(all(thru[i] < 0.03 and drop[i] > 0.8 for _, _, i in peaks), "at resonance the light leaves by the drop port")
    check(add.max() < 0.03, "almost nothing goes the other way")

    # 共振の間。損失の無いアド・ドロップの式では、取り出しの最小値はフィネスだけで決まる
    p = sorted(peaks)
    for (l1, w1, i1), (l2, w2, i2) in zip(p, p[1:]):
        lo, hi = sorted((i1, i2))
        fin = abs(C / l1 - C / l2) / ((w1 + w2) / 2)
        want, got = 1 / (1 + (2 * fin / math.pi) ** 2), drop[lo:hi].min()
        print("between %.0f and %.0f nm: through %.3f  drop %.3f (finesse %.1f -> %.3f)"
              % (l1 * 1e9, l2 * 1e9, thru[lo:hi].max(), got, fin, want))
        check(abs(got - want) < 0.03, "the light passes by as much as the finesse says")
        check(abs(thru[lo:hi].max() + got - 1) < 0.05, "through and drop add up to one")
    print(bad, "failures")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
