#!/usr/bin/env python3
"""光回路のサンプル (応用ギャラリーの 5 つ) を obpm で解き、分配を理論と比べる。

使い方:
    ofdx_test_photonic_samples <フォルダ>          # サンプルを .ofd で書き出す
    python3 tools/check_photonic_samples.py <フォルダ> <obpm> [スレッド数] [名前 ...]

numpy と h5py が要る。obpm は別リポジトリ (OpenBPM) のものを subprocess で起動する。
"""
import math
import os
import re
import subprocess
import sys

import h5py
import numpy as np

LAM = 1.55e-6
bad = 0


def solve(folder, name, text, obpm, threads):
    d = os.path.join(folder, "run_" + name)
    os.makedirs(d, exist_ok=True)
    with open(os.path.join(d, "a.ofd"), "w", encoding="utf-8") as f:
        f.write(text)
    r = subprocess.run([obpm, "-n", str(threads), "-no-fdtd-out", "a.ofd"], cwd=d,
                       capture_output=True, text=True, errors="replace")
    if r.returncode:
        sys.exit(f"{name}: obpm が失敗しました\n{r.stdout[-800:]}{r.stderr[-800:]}")
    return h5py.File(os.path.join(d, "time_series_data.h5"), "r")


def ports(h, text, centers, half=4e-6):
    """出口の断面で、各導波路の中心から ±half に入る電力 (入射を 1 とする)"""
    x0, nx, x1 = [float(v) for v in re.search(r"^xmesh = (.*)$", text, re.M).group(1).split()]
    e = h["/field/Efinal_r"][()].astype(float) ** 2 + h["/field/Efinal_i"][()].astype(float) ** 2
    x = x0 + (np.arange(int(nx)) + 0.5) * (x1 - x0) / nx
    p = h["/trace/power"][()]
    col = e.sum(0) / e.sum() * p[-1] / p[0]
    return [float(col[abs(x - c) < half].sum()) for c in centers]


def check(ok, what):
    global bad
    bad += not ok
    print("ok  " if ok else "FAIL", what, flush=True)


def head(text, cores, length, nz, modes):
    """同じ材料・横の格子で、z に一様な短い導波路 (理論の値を出すのに使う)"""
    keep = [l for l in text.splitlines()
            if re.match(r"(OpenFDTD|title|xmesh|ymesh|material|feed|frequency|solver|refindex|pml)", l)]
    box = "geometry = {} 1 {} {} {} {} 0 " + str(length)
    keep.append(box.format(2, -28e-6, 28e-6, -12e-6, 12e-6))
    for mat, a, b in cores:
        keep.append(box.format(mat, a, b, -2e-6, 2e-6))
    return "\n".join(keep + [f"zmesh = 0 {nz} {length}", "launch = gauss", f"modes = {modes}", "end"]) + "\n"


def neff(folder, name, text, cores, modes, obpm, threads):
    h = solve(folder, name, head(text, cores, 20e-6, 10, modes), obpm, threads)
    return h["/modes/neff"][()]


def main():
    folder, obpm = sys.argv[1], os.path.abspath(sys.argv[2])
    threads = int(sys.argv[3]) if len(sys.argv) > 3 else 4
    only = sys.argv[4:]

    def load(name):
        with open(os.path.join(folder, name + ".ofd"), encoding="utf-8") as f:
            return f.read()

    def wanted(name):
        return not only or name in only

    um = 1e-6
    for name, centers in (("opt_ybranch", (-15, 15)), ("opt_split4", (-30, -10, 10, 30)), ("opt_mmi", (-5, 5))):
        if not wanted(name):
            continue
        t = load(name)
        p = ports(solve(folder, name, t, obpm, threads), t, [c * um for c in centers])
        print(name, "ports", np.round(p, 4), "sum", round(sum(p), 4))
        # 1x4 は 1 段目の出口に残る傾きの分だけ内と外が違ってよい。左右は対称
        check(max(abs(a - b) for a, b in zip(p, p[::-1])) < 1e-3, "left and right carry the same power")
        check(max(p) / min(p) < 1.05, "the ports share the power equally (5 %)")
        check(sum(p) > 0.85, "most of the light is still in the guides")

    if wanted("opt_mmi"):
        n = neff(folder, "mmi_modes", load("opt_mmi"), [(3, -10 * um, 10 * um)], 2, obpm, threads)
        best = 3 * LAM / (2 * (n[0] - n[1])) / 8
        print("mmi 3Lpi/8 =", best)
        check(abs(best - 231e-6) < 2e-6, "the MMI is 3 Lpi / 8 long")

    if wanted("opt_coupler"):
        t = load("opt_coupler")
        n = neff(folder, "coupler_modes", t, [(3, -5 * um, -um), (3, um, 5 * um)], 2, obpm, threads)
        lc = LAM / 2 / (n[0] - n[1])
        p = ports(solve(folder, "opt_coupler", t, obpm, threads), t, [-15 * um, 15 * um])
        print("opt_coupler ports", np.round(p, 4), "Lc", lc)
        check(abs(p[1] / sum(p) - 0.5) < 0.02, "the coupler is 50:50")
        # 並走部を 200 µm 延ばすと、理論 (sin²) どおりに位相が進む
        phase = math.asin(math.sqrt(p[1] / sum(p)))
        longer = shift(t, 1050 * um, 200 * um)
        q = ports(solve(folder, "coupler_200", longer, obpm, threads), longer, [-15 * um, 15 * um])
        want = math.sin(phase + math.pi / 2 * 200 * um / lc) ** 2
        print("  +200 um:", round(q[1] / sum(q), 4), "theory", round(want, 4))
        check(abs(q[1] / sum(q) - want) < 0.01, "a longer coupler follows sin^2")

    if wanted("opt_mzi"):
        t = load("opt_mzi")
        cold = neff(folder, "mzi_cold", t, [(3, -2 * um, 2 * um)], 1, obpm, threads)[0]
        hot = neff(folder, "mzi_hot", t, [(4, -2 * um, 2 * um)], 1, obpm, threads)[0]
        phi = 2 * math.pi / LAM * (hot - cold) * 1000 * um
        print("mzi phase / pi =", phi / math.pi)
        check(abs(phi / math.pi - 1) < 0.02, "the warm arm is half a wave ahead")

        def guided(name, text):
            h = solve(folder, name, text, obpm, threads)
            p = h["/trace/power"][()]
            return float(h["/trace/overlap"][()].reshape(1, -1)[0, -1] * p[-1] / p[0])

        eps = re.findall(r"^material = 1 (\S+)", t, re.M)
        on = guided("mzi_on", t.replace(eps[2], eps[1]))
        off = guided("opt_mzi", t)
        print("mzi guided on", round(on, 4), "off", round(off, 5))
        check(on > 0.8, "equal arms: the light comes back")
        check(off < 0.01 * on, "half a wave: the light goes out (below 1 %)")
        half = (float(eps[1]) ** 0.5 + float(eps[2]) ** 0.5) / 2
        mid = guided("mzi_mid", t.replace(eps[2], repr(half * half)))
        print("mzi guided, quarter wave / on =", round(mid / on, 4))
        check(abs(mid / on - 0.5) < 0.03, "a quarter wave: half of the light")
    print(bad, "failures")
    return 1 if bad else 0


def shift(text, at, by):
    """z = at より奥の座標と z メッシュを by だけ延ばす"""
    out = []
    for l in text.splitlines():
        m = re.match(r"geometry = (\d+) (\d+) (.*?)( #.*)?$", l)
        if m:
            v = [float(x) for x in m.group(3).split()]
            for i in ((4, 5) if m.group(2) == "1" else (2, 3, 4)):
                if v[i] > at:
                    v[i] += by
            l = f"geometry = {m.group(1)} {m.group(2)} " + " ".join(repr(x) for x in v)
        elif l.startswith("zmesh"):
            a, n, b = l.split("=")[1].split()
            d = (float(b) - float(a)) / int(n)
            l = f"zmesh = {a} {int(n) + round(by / d)} {float(b) + by!r}"
        out.append(l)
    return "\n".join(out) + "\n"


if __name__ == "__main__":
    sys.exit(main())
