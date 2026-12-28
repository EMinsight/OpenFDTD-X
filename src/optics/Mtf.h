// Mtf.h — レンズの MTF (変調伝達関数) — Qt 非依存 / C++17。
//
// レンズエディタタブの「MTF」。**2 つの MTF は別物**なので分けて出す:
//
//   回折限界 MTF   収差がゼロでも開口の有限さで決まる上限。円形瞳の
//                  自己相関 (2 つの円の重なり面積) の閉形式:
//                    MTF(ν) = (2/π)(φ − cos φ · sin φ),  φ = arccos(ν/νc)
//                    νc = 1/(λ·F#)        (カットオフ空間周波数)
//                  **近似ではなく厳密**。selftest は瞳の重なり面積を数値
//                  積分で独立に出して突き合わせている。
//
//   幾何 MTF       実光線追跡の像面交点の分布から出す。線像分布関数 (LSF) の
//                  フーリエ変換の絶対値だが、**ヒストグラムに刻む必要はない**:
//                    MTF(ν) = |(1/N) Σ_k exp(−i2πν x_k)|
//                  これは交点分布の特性関数そのもので、ビン幅による誤差が
//                  入らない。収差が大きいときの目安になる一方、**回折を
//                  含まないので高い空間周波数では実際より良く出る**
//                  (両方を並べて出し、そのことを画面に書く)。
//
//   回折 MTF (収差込み)   瞳関数 P = exp(i2πW/λ) の自己相関。W は
//                  optics/Wavefront の波面収差。W = 0 なら回折限界に、λ → 0 で
//                  幾何 MTF に一致する (selftest が両端を突き合わせる)。
//                  瞳の振幅は一様とし、参照球面上の位置が瞳座標に比例する
//                  とみなす (開口は x / y 別々に実光線から取るので、視野による
//                  楕円化は入る)。
#ifndef OFD_OPTICS_MTF_H
#define OFD_OPTICS_MTF_H

#include <functional>
#include <vector>

namespace ofd {
namespace optics {

// カットオフ空間周波数 νc = 1/(λ·F#) [cycles/mm]。λ は nm、F# は無次元。
double mtfCutoff_cyc_per_mm(double lambda_nm, double fNumber);

// 回折限界 MTF (円形瞳、収差なし)。ν ≥ νc では 0、ν = 0 で 1。
double diffractionLimitedMtf(double nu_cyc_per_mm, double lambda_nm,
                             double fNumber);

// 幾何 MTF — 像面交点の 1 軸座標 [mm] の並びから。
// **平行移動しても値は変わらない** (絶対値を取るため)。点が 1 点に集まって
// いれば全周波数で 1 (収差ゼロ = 幾何的には完全)。
double geometricMtf(const std::vector<double> &coord_mm, double nu_cyc_per_mm);

struct MtfCurve {
    std::vector<double> nu;          // [cycles/mm]
    std::vector<double> diffraction; // 回折限界
    std::vector<double> geometric;   // 幾何 (座標が空なら空)
    bool valid() const { return nu.size() >= 2; }
};

// 0 から νc まで points 点の曲線をまとめて作る。
MtfCurve mtfCurve(const std::vector<double> &coord_mm, double lambda_nm,
                  double fNumber, int points);

// 正規化瞳座標 (px, py) の波面収差 W [mm]。光線が通らない点は false (振幅 0)。
using PupilOpd = std::function<bool(double px, double py, double *w_mm)>;

struct AberratedMtf {
    std::vector<double> nu;      // [cycles/mm]
    std::vector<double> mtf;
    double cutoff = 0.0;         // 2·NA/λ [cycles/mm]
    // false = 波面の凹凸が細かすぎて積分が収束せず、途中の周波数で打ち切った
    // (nu はそこまで)。収差が数十波長あるときで、幾何 MTF の方が適切
    bool   complete = false;
    bool   valid() const { return nu.size() >= 2; }
};

// 収差込みの回折 MTF。na は像側の開口数 (その軸の向き)、alongY は明暗の並ぶ
// 向き (false = x、true = y)。0 からカットオフの maxFraction 倍までを points 点
// (収差が大きく低い周波数で落ちきる系は、範囲を狭めて細かく見る)。
AberratedMtf aberratedMtf(const PupilOpd &opd, double na, double lambda_nm,
                          bool alongY, int points,
                          double maxFraction = 1.0);

// MTF が値 target を下回る最初の周波数 (線形補間)。見つからなければ 0。
double frequencyAtMtf(const std::vector<double> &nu,
                      const std::vector<double> &mtf, double target);

// 幾何 MTF が target を下回る最初の周波数 (nuMax まで。無ければ 0)。
// 収差が大きいと表示用の等間隔の刻みより低い周波数で落ちきるので、範囲を
// 狭めながら取り直す。
double geometricFrequencyAtMtf(const std::vector<double> &coord_mm,
                               double nuMax, double target);

} // namespace optics
} // namespace ofd

#endif // OFD_OPTICS_MTF_H
