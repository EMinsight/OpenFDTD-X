// LayeredTissue.h — 皮膚・脂肪・筋肉の平らな層に平面波が当たるときの SAR と温度上昇
// (Qt 非依存 / C++17)
//
// SAR タブの「層構造の組織」。人体の形は扱わないが、体の表面が波長より十分平らな所では、
// どの深さでどれだけ熱になるかと、血流が運び去ったあとに残る温度上昇を見積もれる。
//
//   誘電率   4 項の Cole-Cole (C. Gabriel ほか, Phys. Med. Biol. 41, 2271, 1996)。
//            皮膚は乾燥、脂肪は浸潤なし。10 Hz〜100 GHz の実測の当てはめ
//   電磁界   垂直入射の平面波を層ごとに厳密に解く (筋肉は無限に続くとみなす)。各区間の
//            発熱は電力の流れの差なので、層の合計が (1 − |Γ|²)·S に一致する
//   温度     Pennes の生体熱方程式の「上昇分」。深部は体温のまま、表面は空気へ熱を逃がす。
//            血流は温度で変わらないとする (実際は温まると増えるので、上昇を大きめに見積もる)
#ifndef OFD_EM_LAYEREDTISSUE_H
#define OFD_EM_LAYEREDTISSUE_H

#include <complex>
#include <vector>

namespace ofd {
namespace em {

enum class Tissue { Skin = 0, Fat = 1, Muscle = 2 };

struct TissueThermal {
    double rho = 1000.0;         // [kg/m³]
    double heat = 3500.0;        // 比熱 [J/(kg·K)]
    double conductivity = 0.5;   // 熱伝導率 [W/(m·K)]
    double perfusion = 0.0;      // 血流 [mL/min/kg]
};

// 比誘電率 ε' − jε'' (導電率の分を含む)
std::complex<double> tissuePermittivity(Tissue t, double freq_Hz);
double tissueConductivity(Tissue t, double freq_Hz);     // ω·ε0·ε'' [S/m]
TissueThermal typicalThermal(Tissue t);                  // 代表値 (文献で 1〜2 割違う)

struct LayeredExposure {
    double freq_Hz = 1.95e9;
    double power_Wm2 = 10.0;                 // 入射電力密度
    double skin_m = 2e-3, fat_m = 10e-3;     // 0 = その層は無い
    TissueThermal thermal[3];                // Tissue の順
    double surface_Wm2K = 10.0;              // 表面の熱伝達率
    double time_s = 1800.0;

    LayeredExposure();
    bool valid() const;
};

struct LayeredResult {
    bool valid = false;
    double reflection = 0.0;                 // |Γ|²
    double absorbed_Wm2 = 0.0;               // 吸収電力密度
    double layer_Wm2[3] = { 0, 0, 0 };       // 層ごとの吸収
    double sar10g = 0.0, sar1g = 0.0;        // 表面から取った立方体の平均 [W/kg]
    std::vector<double> z;                   // 区間の中心 [m]
    std::vector<double> sar;                 // [W/kg]
    std::vector<double> riseTime, riseSteady; // 温度上昇 [K] (time_s 後 / 定常)
    double maxRiseTime = 0.0, maxRiseSteady = 0.0, depthSteady_m = 0.0;
};

LayeredResult solveLayeredTissue(const LayeredExposure &s, bool thermal = true);

} // namespace em
} // namespace ofd

#endif // OFD_EM_LAYEREDTISSUE_H
