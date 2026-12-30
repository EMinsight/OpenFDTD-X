// UltrasoundHeat.h — 球面集束の超音波による加熱、熱線量、キャビテーションの起こりやすさ。
// Qt 非依存 / C++14。
//
//   音場   球面キャップの一様振動の Rayleigh 積分。観測点 Q から見て、音源の球の中心 C を通る
//          CQ のまわりの角 γ が同じ点はどれも同じ距離にあるので、面積分は γ の 1 次元の積分になる
//          (キャップに入る弧の長さは閉形式)。軸上では FocusedField の O'Neil の式に一致する。
//          吸収は音源からの直線距離の分だけ掛ける
//   発熱   q = 2 α I、I = |p|²/(2ρc)。減衰は全部が熱になるとみなす (散乱の分だけ多めに出る)
//   温度   体温からの上昇 θ の Pennes の式  ρc ∂θ/∂t = ∇·(k∇θ) − w θ + q  を、軸対称の有限体積法と
//          Douglas の ADI 法 (時間 2 次) で解く。領域の端は体温のまま
//   線量   CEM43 = ∫ R^{43−T} dt [分]、R = 0.5 (T ≥ 43 ℃) / 0.25 (T < 43 ℃)
//          (Sapareto & Dewey, Int. J. Radiat. Oncol. Biol. Phys. 10, 787, 1984)
//
// 含めないもの: 非線形の伝搬 (衝撃波ができると発熱は増える)、沸騰、凝固による物性の変化、
// 血流の変化、皮膚や骨での反射と屈折。
#pragma once
#include "FocusedField.h"

#include <complex>
#include <cstddef>
#include <vector>

namespace ofd {
namespace acoustics {
namespace ultrasound {

// 音源の頂点を原点、軸を z とする点 (r, z) の複素音圧 [Pa] (e^{+iωt}、面の法線速度 u0)。
// alpha は振幅の減衰 [Np/m]。入力が範囲外なら 0
std::complex<double> bowlPressure(const FocusedSource &src, const Medium &med, double u0, double alpha,
                                  double r_m, double z_m);

// ── 温度 ────────────────────────────────────────────────────────────────────
struct HeatGrid {
    std::vector<double> r, z;      // セルの境の座標 [m] (r は 0 から、どちらも増える順)
    std::size_t nr() const { return r.size() < 2 ? 0 : r.size() - 1; }
    std::size_t nz() const { return z.size() < 2 ? 0 : z.size() - 1; }
    double rc(std::size_t i) const { return 0.5 * (r[i] + r[i + 1]); }
    double zc(std::size_t k) const { return 0.5 * (z[k] + z[k + 1]); }
    double volume(std::size_t i, std::size_t k) const;     // 輪の体積 [m³]
    std::size_t at(std::size_t i, std::size_t k) const { return i * nz() + k; }
};

struct TissueHeat {
    double conductivity = 0.5;     // k [W/(m·K)]
    double capacity = 3.7e6;       // ρc [J/(m³·K)]
    double perfusion = 0.0;        // w = 血液の ρc × 血流 [W/(m³·K)]
};

// θ を 1 刻み進める。q [W/m³] は刻みの間は一定
class HeatStepper {
public:
    HeatStepper(const HeatGrid &grid, const TissueHeat &tissue);
    void step(std::vector<double> &theta, const std::vector<double> &q, double dt);
    // 端から逃げる熱 [W]
    double edgeLoss_W(const std::vector<double> &theta) const;

private:
    void sweepR(std::vector<double> &x, double h) const;
    void sweepZ(std::vector<double> &x, double h) const;
    HeatGrid m_g;
    TissueHeat m_t;
    // セル (i, k) と隣のセルの間の熱の通りやすさを、体積で割った値 [W/(m³·K)]
    std::vector<double> m_rIn, m_rOut, m_zLo, m_zHi;
    std::vector<double> m_work;
};

// 温度が T0 → T1 [℃] と直線で変わる dt [s] の間の熱線量 [分]
double thermalDose_min(double T0_C, double T1_C, double dt_s);

// 媒質表 (FocusedField の bioMedium) の id に対する熱の代表値。文献で 1〜2 割、血流はもっと違う。
// 皮膚・脂肪・筋肉は em/LayeredTissue と同じ値で、軟組織は筋肉の値を使う
struct HeatValues { double conductivity, heat, flow_mLminkg; };
HeatValues typicalHeat(const char *mediumId);

// 血流 [mL/min/kg] から w [W/(m³·K)] (血液 1050 kg/m³、3617 J/(kg·K)。em/LayeredTissue と同じ)
double perfusionRate(double flow_mLminkg, double density_kgm3);

// ── 1 回の照射 ──────────────────────────────────────────────────────────────
struct Sonication {
    FocusedSource source;
    Medium medium;
    double conductivity = 0.5;     // [W/(m·K)]
    double heat = 3600.0;          // 比熱 [J/(kg·K)]
    double flow_mLminkg = 0.0;
    double on_s = 1.0;             // 照射の時間
    double duty = 1.0;             // そのうち音を出している割合 (発熱は平均した値で計算する)
    double off_s = 20.0;           // 照射のあと冷えるまで追う時間
    double base_C = 37.0;
    double dose_min = 240.0;       // 壊死とみなす熱線量
    int    refine = 1;             // 格子と刻みを細かくする倍率 (検証用)
};

struct SonicationResult {
    bool ok = false;
    HeatGrid grid;
    std::vector<double> intensity; // 音を出している間の強度 [W/m²] (セルごと)
    std::vector<double> peak_C;    // 各点の最高温度
    std::vector<double> dose;      // 熱線量 [分]
    std::vector<double> time, focus_C;     // 時刻と、いちばん熱くなった点の温度
    double hottest_C = 0.0, hottestZ_m = 0.0;
    double absorbed_W = 0.0;       // 計算した範囲の発熱 (時間の平均)
    // 熱線量がしきい値を超えた範囲。無ければ 0
    double lesionLength_m = 0.0, lesionWidth_m = 0.0, lesionVolume_m3 = 0.0, lesionZ0_m = 0.0;
    bool   lesionCut = false;      // 範囲が、体温に固定した手前の端の近くまで来ている (大きさは下限)
};
SonicationResult sonicate(const Sonication &in);

// ── キャビテーション ────────────────────────────────────────────────────────
// 負圧の大きさ p の 1〜2 周期の短いパルス 1 発で気泡ができる確率
//   P = (1 + erf((p − pt)/(√2 σ)))/2
// (Maxwell ほか, Ultrasound Med. Biol. 39, 449, 2013 の形)。pt と σ は媒質の測定値
double cavitationProbability(double p_Pa, double pt_Pa, double sigma_Pa);

// 音圧が level 以上の範囲 (軸方向の長さと、いちばん強い深さでの直径)。無ければ 0
struct FieldExtent { double length_m = 0.0, width_m = 0.0, peak_Pa = 0.0, peakZ_m = 0.0; };
FieldExtent fieldExtent(const FocusedSource &src, const Medium &med, double level_Pa);

} // namespace ultrasound
} // namespace acoustics
} // namespace ofd
