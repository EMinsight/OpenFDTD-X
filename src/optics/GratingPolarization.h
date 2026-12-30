// GratingPolarization.h — 回折次数ごとの複素振幅から、任意の偏光で入射したときの
// 効率と偏光の状態を出す (Qt 非依存 / C++17)
//
// orcwa は TE と TM で入射したときの複素電場振幅を次数ごとに出す (rcwa_amplitudes.csv)。
// 解は入射について線形なので、偏光角 ψ の直線偏光は cosψ·TM + sinψ·TE で、
// 効率だけでは分からない干渉の項も含めて厳密に決まる。
//
// 向きの約束
//   ψ      0° = TM (p)、90° = TE (s)。垂直入射では 0° = x、90° = y (orcwa と同じ)
//   s, p   各次数の進む向き k に対して s = ẑ × k (横向き)、p = s × k。p × s = k
//   位相   カーネルの時間規約 exp(−iωt)
//   Δ      エリプソメトリーの習慣 (exp(+iωt)。吸収のある基板で 0〜180°、垂直入射の裸の
//          誘電体で 180°) に直して返す
#ifndef OFD_OPTICS_GRATINGPOLARIZATION_H
#define OFD_OPTICS_GRATINGPOLARIZATION_H

#include <complex>
#include <vector>

namespace ofd {
namespace grating {

typedef std::complex<double> C;

struct Setup {
    double theta_deg = 0.0, phi_deg = 0.0;       // 入射角 (orcwa の rcwaincidence)
    double periodX_m = 0.0, periodY_m = 0.0;     // 1D 格子なら periodY = 0
    double lambda_m = 0.0;                       // 真空中
    double nIn = 1.0, nOut = 1.0;                // 入射側・透過側の屈折率 (無損失)
};

// 1 つの次数の、TE / TM で入射したときの電場 (x, y, z)
struct Response {
    int m = 0, n = 0;
    C te[3], tm[3];
};

struct State {
    bool   propagates = false;                   // false なら以下は 0
    double efficiency = 0.0;                     // 入射電力に対する割合
    double angle_deg = 0.0, azimuth_deg = 0.0;   // 出ていく向き (法線からの角度と、x からの方位)
    C      s, p;                                 // 進む向きに対する成分 (入射の振幅 1)
    double axis_deg = 0.0;                       // 楕円の長軸。p から s へ測る (−90, 90]
    double ellipticity_deg = 0.0;                // ±45 = 円。正 = 光の来る側を向いて見て反時計回り
};
// reflected = false なら透過側。psi_deg の直線偏光で入射したとき
State state(const Setup &g, const Response &a, bool reflected, double psi_deg);

// 入射と同じ向きの電場を残した分を除いた、直交する偏光の割合 (0..1)。0 次だけで意味を持つ。
// 反射では鏡 (入射面の中で折り返すだけ) が 0 になるように数える
double crossPolarized(const State &zero, bool reflected, double psi_deg);

// 0 次の反射のエリプソメトリー。tanΨ·e^{iΔ} = r_pp / r_ss。垂直な成分の混ざり (r_ps, r_sp) が
// ある構造では Ψ と Δ だけでは決まらないので、その大きさも返す
struct Ellipsometry {
    bool   valid = false;                        // r_ss が 0 なら false
    double psi_deg = 0.0, delta_deg = 0.0;       // Δ は 0..360
    double mixing = 0.0;                         // (|r_ps|² + |r_sp|²) / (全部の和)
};
Ellipsometry ellipsometry(const Setup &g, const Response &zero);

// 分散材料 ε = einf + Σ ae² / (ce² − ω² − i·be·ω) (orcwa の rcwadispersion)
struct Pole { double einf, ae, be, ce; };
C dispersiveEpsilon(const std::vector<Pole> &poles, double freq_Hz);

} // namespace grating
} // namespace ofd

#endif // OFD_OPTICS_GRATINGPOLARIZATION_H
