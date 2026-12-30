orcwa (OpenRCWA) で `in.ofd` を解いた出力。`tests/test_grating_polarization.cpp` が読む。

- `cone` — 円錐入射 (θ = 25°、φ = 35°) の 1 次元格子。空気から屈折率 1.5 の基板へ
- `post` — 屈折率 1.5 の側から入る 2 次元格子 (θ = −20°、φ = 65°)
- `flat` — 平らな金属 (ε = −10 + 2i)、θ = 50°

作り直すには、このフォルダーのそれぞれで `orcwa -n 2 in.ofd` を実行する。
