// ParabolicEquation.h — 海中の伝搬損失を放物型方程式 (PE) で解く。Qt 非依存 / C++14。
//
// 音線の計算 (BELLHOP) は、水深が波長の数十倍に満たない低い周波数で成り立たなくなる。PE は
// 波としてそのまま解くので、そこを受け持つ。前へ進む波だけを扱い、後方への反射は含まない。
//
//   [1] M. D. Collins, "A split-step Padé solution for the parabolic equation method",
//       J. Acoust. Soc. Am. 93, 1736 (1993)。
//   [2] M. D. Collins & E. K. Westwood, "A higher-order energy-conserving parabolic equation
//       for range-dependent ocean depth, sound speed, and density", JASA 89, 1068 (1991)。
//   [3] D. J. Thomson, "Wide-angle parabolic equation solutions to two range-dependent
//       benchmark problems", JASA 87, 1514 (1990) — 初期場。
//   [4] F. B. Jensen ほか, "Computational Ocean Acoustics", 2nd ed. (2011): 式 1.47 (Thorp)、6 章。
//
// 深さ方向は密度と音速の段差を要素の途中に置ける 2 次精度の差分、距離方向は split-step
// Padé。海面は圧力 0。海底は液体の半無限層で、下の方で音を吸収させて打ち切る (横波は扱わない)。
// 海底が傾く所は、区間ごとに平らな海底で置き換え、段差で √(1/ρc)·p を保つ [2]。
// 音速が距離で変わる所も同じで、区間の真ん中の音速で一様とみなす。
// 海面に形があるときは、1 刻みごとに真ん中の高さの水平な面で置き換える。面は節点の間にも置ける。
#pragma once

#include <complex>
#include <functional>
#include <utility>
#include <vector>

namespace ofd {
namespace acoustics {
namespace pe {

// 音源から離れた位置の音速の断面。speed[i] は Input::speed[i] の深さの音速
struct Profile {
    double range_m = 0.0;
    std::vector<double> speed;
};

struct Input {
    double freq_Hz = 100.0;
    double sourceDepth_m = 50.0;
    double maxAngle_deg = 40.0;                       // 初期場に含める角度 (水平から)
    std::vector<std::pair<double, double>> speed;     // (深さ m, 音速 m/s)、深さの昇順。区分線形
    std::vector<Profile> along;                       // 距離 (> 0) の昇順。空なら speed を全部の距離で使う
    std::vector<std::pair<double, double>> bottom;    // (距離 m, 水深 m)、距離の昇順。区分線形
    double bottomSpeed = 1650.0, bottomDensity = 1.9; // m/s、水に対する比
    double bottomAttenuation = 0.5;                   // dB/λ
    bool   thorp = false;                             // 海水の吸収
    std::function<double(double)> pattern;            // 角度 [°] (下向きが正) → 振幅。空なら 1
    std::vector<double> depths, ranges;               // 受波点 [m]。ranges は昇順
    double quality = 1.0;                             // 刻みを細かくする倍率 (2 = 半分の刻み)
    // 海面の形 (距離 m、深さ m: 下向きが正で、平均の海面が 0)、距離の昇順。区分線形。空なら平ら。
    // 距離の刻みはこの点の間隔より細かくするので、点の間隔は波の形が分かる程度に細かくする
    std::vector<std::pair<double, double>> surface;
};

struct Grid {
    double dz = 0.0, dr = 0.0;                        // [m]
    int    cells = 0;                                 // 深さ方向
    double depth_m = 0.0;                             // 計算する深さ (海底の吸収層を含む)
    long long steps = 0;
    double work() const { return double(cells) * double(steps); }
};

struct Result {
    bool   valid = false;
    bool   cancelled = false;
    Grid   grid;
    std::vector<std::complex<float>> pressure;        // [深さ × 距離]、音源から 1 m の音圧 = 1
};

const int kTerms = 8;                                 // Padé の項数 (刻みが短いときは減らす)

bool valid(const Input &in);
Grid plan(const Input &in);                           // 計算せずに格子だけ決める
// progress は 0〜1 を受け取り、false を返すと中止する
Result solve(const Input &in, const std::function<bool(double)> &progress = std::function<bool(double)>());

// 距離を 1 刻み進める演算子 exp(iσ(√(1+X) − 1)) ≈ Π (1 + num X) / (1 + den X)、σ = k0 dr
struct Term { std::complex<double> num, den; };
std::vector<Term> padeTerms(double sigma, int terms);
std::vector<Term> stableTerms(double sigma);          // どの X ≤ 0 でも |propagator| ≤ 1 になる、最大の項数
std::complex<double> propagator(const std::vector<Term> &terms, double X);

double thorpAttenuation_dBpkm(double freq_Hz);
double seabedDepth(const Input &in, double range_m);
// 距離 range_m の音速の断面 (深さは in.speed と同じ)。断面の間は距離で直線、端の外は端の値
std::vector<std::pair<double, double>> speedProfile(const Input &in, double range_m);

} // namespace pe
} // namespace acoustics
} // namespace ofd
