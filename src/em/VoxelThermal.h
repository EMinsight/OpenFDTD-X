// VoxelThermal.h — FDTD の格子の上で、発熱密度・SAR の立方体平均・温度上昇を求める
// (Qt 非依存 / C++17)
//
// カーネル (ofd) は電界と磁界の複素振幅を格子の辺と面に出すところまでで、温度も
// SAR も出さない。ここは、その結果と材料の熱の値から先を計算する。
//
//   発熱密度   セルの中心の電界で σ|E|²/2。中心の値は、x・y・z の成分ごとに、セルを
//              囲む 4 本の辺の複素振幅の平均 (12 成分法)。σ はセルの中心の材料から引く
//              ので、材料の表面の辺で空気の側へはみ出さない。平面波入射は散乱界なので
//              入射界を足す。FDTD の H は η0 倍した値なので割り戻す
//   SAR        決まった質量 (1 g / 10 g) の立方体の平均。セルの中心から立方体を広げ、
//              空気が 1 割を超えるか、面が丸ごと空気に出たら使わない。表面のセルは、
//              そのセルに掛かる立方体の最大か、そのセルを面の中心に置いた立方体の値を使う
//              (IEC/IEEE 62704-1 の手順の考え方。規格の検証データとは突き合わせていない)
//   温度       周囲温度からの上昇 θ の式  c ∂θ/∂t = ∇·(k∇θ) + q − w θ を有限体積法で
//              解く。k・c・w・q はセルごと。空気は解かず、触れる面から熱伝達率で逃がす。
//              血流 w は温度で変わらないので、式は θ について線形
#ifndef OFD_EM_VOXELTHERMAL_H
#define OFD_EM_VOXELTHERMAL_H

#include <atomic>
#include <cstddef>
#include <vector>

namespace ofd {
namespace em {
namespace voxel {

struct Grid {
    std::vector<double> x, y, z;                     // 節点 [m] (小さい順)
    std::size_t nx() const { return x.size() < 2 ? 0 : x.size() - 1; }
    std::size_t ny() const { return y.size() < 2 ? 0 : y.size() - 1; }
    std::size_t nz() const { return z.size() < 2 ? 0 : z.size() - 1; }
    std::size_t cells() const { return nx() * ny() * nz(); }
    std::size_t nodes() const { return x.size() * y.size() * z.size(); }
    // セルの番号 (HDF5 と同じ、z が最も速く回る並び)
    std::size_t at(std::size_t i, std::size_t j, std::size_t k) const
    { return (i * ny() + j) * nz() + k; }
    double volume(std::size_t i, std::size_t j, std::size_t k) const
    { return (x[i + 1] - x[i]) * (y[j + 1] - y[j]) * (z[k + 1] - z[k]); }
    bool valid() const;                              // セルがあり、節点が増えていく
};

// ── 発熱密度 ────────────────────────────────────────────────────────────────
// 振幅 1 の入射平面波。向きと偏波は .ofd の planewave (波が来る向き θ φ、偏波 1 = V / 2 = H)
struct Incident {
    bool   on = false;
    double dir[3] = { 0, 0, 0 };                     // 進む向き
    double e[3] = { 0, 0, 0 }, h[3] = { 0, 0, 0 };   // E と η0·H の向き
};
Incident incidentWave(double theta_deg, double phi_deg, int polarization);

// 分散材料 ε = einf + ae/(jω) + be/(ce + jω) の損失に当たる導電率 [S/m]
double dispersiveConductivity(double ae, double be, double ce, double freq_Hz);

// セルごとの発熱密度。e と h は {Nx+1, Ny+1, Nz+1, 3, 2} の並び (成分、実部と虚部) で、
// h は η0 倍した値。振幅 1 (給電 1 V / 入射 1 V/m) あたりの [W/m³]。
// sigma と sigmaM (磁気導電率 [Ω/m]) は材料番号で引く。sigmaM が全部 0 なら h は空でよい。
// 大きさが合わなければ空
std::vector<double> lossDensity(const Grid &g, double freq_Hz, const std::vector<int> &material,
                                const std::vector<double> &sigma, const std::vector<double> &sigmaM,
                                const std::vector<float> &e, const std::vector<float> &h,
                                const Incident &wave);

// ── SAR の立方体平均 ────────────────────────────────────────────────────────
struct SarMap {
    bool   valid = false;                            // 平均の質量が全体の質量を超えたら false
    std::vector<double> value;                       // セルごと [W/kg]。組織でないセルは 0
    double peak = 0.0;
    std::size_t cell = 0;                            // 最大のセル
    double side_m = 0.0;                             // 最大のセルの立方体の 1 辺
};
// density は組織のセルだけ 0 より大きくする [kg/m³]。loss は発熱密度 [W/m³]
SarMap averagedSar(const Grid &g, const std::vector<double> &density, const std::vector<double> &loss,
                   double mass_kg, const std::atomic<bool> *cancel = nullptr);

// ── 温度上昇 ────────────────────────────────────────────────────────────────
enum class Edge { Insulated = 0, Convection = 1, Fixed = 2 };

struct HeatProblem {
    Grid grid;
    std::vector<double> conductivity;                // k [W/(m·K)]。0 = 解かない (空気)
    std::vector<double> capacity;                    // ρ·cp [J/(m³·K)] (時間変化だけで使う)
    std::vector<double> perfusion;                   // w = 血液の ρ·c × 血流 [W/(m³·K)]。空なら 0
    std::vector<double> heat;                        // 発熱密度 [W/m³]
    std::vector<char>   fixed;                       // 1 = 温度を決めたセル。空なら無し
    double fixedRise = 0.0;                          // 決めたセルの θ [K]
    double film_Wm2K = 10.0;                         // 空気に触れる面の熱伝達率
    Edge   edge[6] = { Edge::Convection, Edge::Convection, Edge::Convection,
                       Edge::Convection, Edge::Convection, Edge::Convection };
                                                     // 計算領域の端 −X +X −Y +Y −Z +Z
    double edgeRise = 0.0;                           // Edge::Fixed の θ [K]
};
struct HeatField {
    bool   ok = false;                               // 入力が合わない・収束しない・中止なら false
    bool   noSink = false;                           // 発熱しているのに熱の逃げ道が無い物体がある
                                                     // (定常が無いので、その物体の θ は NaN)
    std::vector<double> rise;                        // セルごとの θ [K]。解かないセルは 0
    double peak = 0.0;
    std::size_t cell = 0;
    double source_W = 0.0, toAir_W = 0.0, toFixed_W = 0.0, toBlood_W = 0.0;
};
HeatField steadyRise(const HeatProblem &p, const std::atomic<bool> *cancel = nullptr);

struct HeatHistory {
    bool ok = false;
    std::vector<double> time, peak;                  // 時刻 [s] と、その時の最大の θ
    HeatField last;                                  // 最後の時刻 (toAir などもその時刻の値)
};
// θ = 0 から始めて time_s まで加熱する。刻みは始めほど細かい (t ∝ n²)
HeatHistory riseAfter(const HeatProblem &p, double time_s, int steps = 40,
                      const std::atomic<bool> *cancel = nullptr);

// 血流 [mL/min/kg] から w [W/(m³·K)] (血液 1050 kg/m³、3617 J/(kg·K)。em/LayeredTissue と同じ)
double perfusionCoefficient(double flow_mLminkg, double density_kgm3);

} // namespace voxel
} // namespace em
} // namespace ofd

#endif // OFD_EM_VOXELTHERMAL_H
