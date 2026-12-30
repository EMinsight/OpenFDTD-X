# 検査用の SOFA ファイルを作る (pip install sofar h5py)。測定値ではなく、式で作った合成の応答:
#   頭から見た向き d、耳の向き e (左 +y、右 −y) について、大きさ 1 + 0.5 d·e の釣鐘型のパルスを (24 − 12 d·e) サンプル目に置く
# plain.sofa  : 規約どおり。書き手は sofar (netCDF-4)
# turned.sofa : 頭が +y を向き、位置も原点でない。耳は右・左の順。遅延の欄を使う。向きは直交座標。
#               1.0 m と 0.5 m の 2 通りの距離。文字列の属性は可変長 (h5py で書き直す)
# room.sofa   : 頭部伝達関数でない種類 (GeneralFIR)
import os
import h5py
import numpy as np
import sofar

here = os.path.dirname(os.path.abspath(__file__))
fs, taps = 48000, 64
dirs = [(az, el) for el in (-60, -30, 0, 30, 60) for az in range(0, 360, 30)] + [(0, 90)]


def vec(az, el):
    a, e = np.radians(az), np.radians(el)
    return np.array([np.cos(e) * np.cos(a), np.cos(e) * np.sin(a), np.sin(e)])


def pulse(d, ear, minus=0.0):
    c = d[1] * (1 if ear == 0 else -1)
    return (1 + 0.5 * c) * np.exp(-0.5 * ((np.arange(taps) - (24 - 12 * c - minus)) / 1.5) ** 2)


plain = sofar.Sofa("SimpleFreeFieldHRIR")
plain.Data_IR = np.array([[pulse(vec(*q), e) for e in (0, 1)] for q in dirs])
plain.Data_SamplingRate = fs
plain.SourcePosition = np.array([[az, el, 1.2] for az, el in dirs])
sofar.write_sofa(os.path.join(here, "plain.sofa"), plain, compression=9)

turned = sofar.Sofa("SimpleFreeFieldHRIR")
at = np.array([0.3, -0.2, 1.1])
ir, delay, place = [], [], []
for r in (0.5, 1.0):
    for q in dirs[::-1]:
        d = vec(*q)
        world = np.array([-d[1], d[0], d[2]])           # 頭の前 = 部屋の +y
        late = [3.0 + 4 * d[1], 3.0 - 4 * d[1]]          # [右, 左] の遅延。応答からはその分を引いておく
        gain = 1.0 if r == 1.0 else 7.0                  # 近い距離のものを混ぜると、すぐ分かる
        ir.append([gain * pulse(d, 1, late[0]), gain * pulse(d, 0, late[1])])
        delay.append(late)
        place.append(at + r * world)
turned.Data_IR = np.array(ir)
turned.Data_Delay = np.array(delay)
turned.Data_SamplingRate = fs
turned.SourcePosition = np.array(place)
turned.SourcePosition_Type, turned.SourcePosition_Units = "cartesian", "metre"
turned.ListenerPosition = at
turned.ListenerView = [0, 2, 0]
turned.ReceiverPosition = np.array([[0, -0.09, 0], [0, 0.09, 0]])
path = os.path.join(here, "turned.sofa")
sofar.write_sofa(path, turned, compression=9)
with h5py.File(path, "r+") as f:
    for obj in [f] + [f[k] for k in f]:
        for k, v in list(obj.attrs.items()):
            if isinstance(v, (bytes, np.bytes_)) and k not in ("CLASS", "NAME"):
                del obj.attrs[k]
                obj.attrs[k] = v.decode()

room = sofar.Sofa("GeneralFIR")
sofar.write_sofa(os.path.join(here, "room.sofa"), room, compression=9)
