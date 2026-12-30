// WaveguideDevice.h — 矩形の導波路の断面から、リング共振器とマッハツェンダ干渉計の値を求める。
//
// 断面の固有モードは optics/FdeModeSolver、素子の応答は optics/PhotonicCircuit にある。
// ここはその間 (群屈折率・温度係数・隙間からの結合率) を埋める。Qt 非依存。
//
// ── 結合率 ──
// 平行な 2 本の導波路の偶・奇の超モードの差から、単位長さの結合 C(g) = π(n_even − n_odd)/λ。
// C は隙間 g に対して指数で減るので、2 つの隙間で解いて C0 と減衰 γ を決める。
// リング (半径 R) と直線の隙間は g + z²/(2R) なので、結合の位相は
//     φ = ∫ C dz = C(g) √(2πR/γ),   振幅の結合率 κ = sin φ
// 曲がりによるモードのずれ・放射損失・結合器の過剰損失は入らない。
#ifndef OFD_OPTICS_WAVEGUIDEDEVICE_H
#define OFD_OPTICS_WAVEGUIDEDEVICE_H

#include "PhotonicCircuit.h"

#include <string>
#include <vector>

namespace ofd {
namespace optics {

struct StripGuide {
    double width_um = 0.45, height_um = 0.22;
    std::string coreId = "Si", cladId = "SiO2";   // optics/MaterialDispersion の名前
    double lambda_um = 1.55;
    double temp_C = 25.0;
    double grid_um = 0.02;
};

struct GuideMode {
    bool   te = true;
    int    order = 0;
    double neff = 0.0, gamma = 0.0, aeff_um2 = 0.0;
};
// 導波するモードだけを返す。材料がその波長の範囲外なら空
std::vector<GuideMode> guideModes(const StripGuide &g, bool te, int count);

// 基本モードの実効屈折率・群屈折率 (材料の分散込み)・温度係数
struct GuideIndex {
    bool   valid = false;
    double neff = 0.0, ng = 0.0, dneffdT_perK = 0.0;
};
GuideIndex guideIndex(const StripGuide &g, bool te);

struct CouplingFit {
    bool   valid = false;
    double c_per_um = 0.0;       // 指定した隙間での C
    double decay_per_um = 0.0;   // γ
};
CouplingFit parallelCoupling(const StripGuide &g, bool te, double gap_um);

// 直線の導波路と半径 R のリングの間の振幅の結合率。φ が π/2 を越えると sin φ は減る (過結合)
double ringKappa(const CouplingFit &c, double radius_um);

// 共振器の値の閉形式 (結合器の損失は無し)。r = t1·t2·a
struct RingValues {
    bool   valid = false;
    double fsr_nm = 0.0, fwhm_nm = 0.0, finesse = 0.0, qFactor = 0.0;
};
RingValues ringValues(const RingResonator &ring);

} // namespace optics
} // namespace ofd

#endif // OFD_OPTICS_WAVEGUIDEDEVICE_H
