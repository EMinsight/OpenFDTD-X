// SeaSurface.h — 伝搬の計算に入れる海面の形 (ある瞬間の 1 通り)。Qt 非依存 / C++14。
//
//   風浪   Pierson–Moskowitz のスペクトル (十分に発達した波)。有義波高だけで決まる
//            S(ω) ∝ ω⁻⁵ exp(−1.25 (ωp/ω)⁴)、ωp = 0.40 √(g/Hs)、ω より長い波の分は exp(−1.25 (ωp/ω)⁴)
//   うねり 1 つの波長の正弦波。波高は山から谷まで
//   深い海の波の関係 ω² = g k を使い、波は伝搬方位に沿って並ぶ (山の線は方位に直角) とする。
//
// 音の波長に近い短い波は、面の形としては扱えない (反射を平らな面の集まりとみなせない)。
// 境の波長より長い波を形にし、短い波は残りの粗さ σ として返す。2 つの 2 乗の和が全体になる。
#pragma once
#include <vector>

namespace ofd {
namespace acoustics {
namespace sea {

struct State {
    double height_m = 1.5;         // 有義波高 Hs。うねりでは波高
    double swell_m = 0.0;          // うねりの波長。0 なら風浪
    double shortest_m = 5.0;       // 形にする最短の波長 (風浪だけ)
    unsigned seed = 1;             // 波の並びの番号
};

struct Wave { double amplitude_m, k, phase; };     // ζ = Σ a cos(k r + φ)、上向きが正

struct Surface {
    std::vector<Wave> waves;
    double sigma_m = 0.0;          // 形にした波の標準偏差
    double residual_m = 0.0;       // 形にしなかった短い波の標準偏差
    double peakLength_m = 0.0;     // いちばん強い波の波長
    double at(double range_m) const;               // 高さ [m] (上向きが正)
};

bool valid(const State &s);
Surface make(const State &s);
// 有義波高から決まる、いちばん強い波の波長 (風浪)
double windSeaLength_m(double height_m);

} // namespace sea
} // namespace acoustics
} // namespace ofd
