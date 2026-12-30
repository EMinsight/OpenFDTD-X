// ArrayCoverage.h — ラインアレイが客席の並びへ届けるレベル。Qt 非依存 / C++14。
//
// ArrayDirectivity は遠方界の「角度ごとの形」を出す。こちらは客席の 1 点ごとに、
// 箱までの実際の距離で足し合わせる (近い席では箱ごとに距離も角度も違う)。
//   p(f, r) = Σ_k 10^(G_k/20) · D(ψ_k) · 10^(−α(f) d_k/20) / d_k · e^{−i(k d_k + ωτ_k)}
// d_k は箱 k から耳までの距離、D は箱の高さの連続線音源 sinc(π h sinψ/λ)、α は
// ISO 9613-1 の空気吸収 [dB/m]。レベルはオクターブ帯域のエネルギー平均で、
// 0 dB = 箱 1 台の正面 1 m (空気吸収なし)。絶対 SPL ではない。
//
// 含めないもの: 床・壁・天井の反射、箱どうしの遮蔽、箱自身の周波数特性、水平方向の形。
#pragma once
#include "ArrayDirectivity.h"

#include <cstddef>
#include <vector>

namespace ofd {
namespace acoustics {

// 鉛直面の客席の並び。距離は最上段の箱の正面からの水平距離、高さは床から
struct AudienceLine {
    double topHeight_m = 8.0;                       // 最上段の箱の中心
    double near_m = 5.0, far_m = 30.0;
    double earNear_m = 1.2, earFar_m = 1.2;         // 間は直線 (段床は勾配として入れる)
    bool   valid() const;                           // 耳がすべて箱の下端より前にあるかは見ない
    double distance(std::size_t i, std::size_t n) const { return near_m + (far_m - near_m) * double(i) / double(n - 1); }
    double ear(double x) const { return earNear_m + (earFar_m - earNear_m) * (x - near_m) / (far_m - near_m); }
};

struct ArrayAir {
    double temperature_C = 20.0, humidity_pct = 50.0;
    double absorption(double freqHz) const;         // [dB/m]
    double soundSpeed() const;                      // 20 ℃ で 343 m/s
};

// 箱 k の正面の軸が客席の線に当たるまでの距離 [m]。手前や奥に外れる箱は、近い方の端の席まで
double boxThrow(const std::vector<ArrayElement> &els, std::size_t k, const AudienceLine &line);

// 空気吸収の補償: 箱ごとに α(f)·(狙う距離 − いちばん近い距離) [dB] だけ上げる
std::vector<double> airCompensationDb(const std::vector<ArrayElement> &els, const AudienceLine &line,
                                      const ArrayAir &air, double freqHz);

struct AudienceLevels {
    bool valid = false;
    std::vector<double> x_m, db;
    double maxDb = 0.0, minDb = 0.0;
    double spreadDb() const { return 0.5 * (maxDb - minDb); }           // ± の幅
    double farMinusNearDb() const { return db.empty() ? 0.0 : db.back() - db.front(); }
};

// points: 席の数 (2 以上)。tones: 帯域を分ける周波数の数 (1 なら中心周波数の純音)。
// boxGainDb が空なら 0 dB。els の gain も掛かる
AudienceLevels audienceLevels(const std::vector<ArrayElement> &els, double elementHeight_m, const AudienceLine &line,
                              const ArrayAir &air, double centreHz, const std::vector<double> &boxGainDb,
                              std::size_t points = 101, std::size_t tones = 48);

// 電気的な向き [°] (下向き正、±30°)。250 Hz〜8 kHz の 6 帯域で「いちばん小さい席のレベル」の
// 平均が最大になる角度。compensate = 空気吸収の補償を入れて評価する。els の遅延は無視する。
// 客席が無効なら 0
double bestSteering(const std::vector<ArrayElement> &els, double elementHeight_m, const AudienceLine &line,
                    const ArrayAir &air, bool compensate);

// 箱の傾き (buildLineArray の splayDeg。先頭は最上段の箱の向き)。最上段が奥の席、最下段が
// 手前の席を向く。progressive = 下ほど角度を増やす (J カーブ)、false = 等間隔 (バナナ)。
// 作れなければ空
std::vector<double> fitSplay(int n, double spacing_m, const AudienceLine &line, bool progressive);

} // namespace acoustics
} // namespace ofd
