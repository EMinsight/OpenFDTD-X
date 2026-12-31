// Ringdown.h — 光が抜けていく波形から、共振の周波数と Q 値を求める。
//
// 波源が止まった後の電場は、減衰する正弦波の和になる。狙う帯域だけを取り出して間引き、
// 行列束 (matrix pencil) 法でそれぞれの周波数と減衰の速さを解く。スペクトルの幅を読む方法と違い、
// 波形が減衰しきっていなくてもよい。Qt に依存しない。
#pragma once
#include <vector>

namespace ofd {
namespace optics {

struct RingMode {
    double freq = 0.0;          // [Hz]
    double q = 0.0;             // Q = πf/減衰率 (振幅が exp(−減衰率·t))
    double amplitude = 0.0;     // 最も強いもの (lo〜hi の中) を 1 とした振幅
    bool   atLeast = false;     // 計算した時間の中でほとんど減衰せず、q は下限の見当
};

// v: 観測点ごとの波形 (同じ長さ、dt [s] 刻み)。start [s] より前は使わない。
// lo〜hi [Hz] にあり、振幅が最大の floor 倍以上のものを、周波数の低い順で返す
std::vector<RingMode> ringdown(const std::vector<std::vector<double>> &v, double dt, double lo, double hi,
                               double start, double floor = 0.05);

} // namespace optics
} // namespace ofd
