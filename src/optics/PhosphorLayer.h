// PhosphorLayer.h — 白色 LED の蛍光体層。青い光の散乱・吸収と黄色への変換を
// モンテカルロ法で追う。Qt 非依存 / C++17。
//
// 横に無限の一様な層 (厚さ t、結合材の屈折率 n) を考える。青い光が下面から
// ランバート分布で層に入り、層の中で散乱 (Henyey–Greenstein の位相関数) と吸収を
// 受ける。吸収された光子は量子効率の割合で変換光になり、その場から全方向へ
// 一様に出る。上面は空気との平らな面 (無偏光のフレネル反射と全反射)、下面は
// 拡散反射する床 (チップと基板)。
//
// 含まないもの: 変換光の再吸収、青と変換光での散乱係数の違い、温度と励起強度に
// よる効率の低下、層の側面と厚さむら。散乱係数・吸収係数・異方性は利用者が与える
// (粒径と濃度から求めない)。
#ifndef OFD_OPTICS_PHOSPHORLAYER_H
#define OFD_OPTICS_PHOSPHORLAYER_H

#include "Colorimetry.h"

#include <array>

namespace ofd {
namespace illum {

struct PhosphorLayer {
    double index = 1.5;            // 結合材の屈折率
    double thickness_mm = 0.2;
    double scatter_per_mm = 25.0;  // 散乱係数
    double anisotropy = 0.8;       // 散乱角の余弦の平均 g
    double absorb_per_mm = 2.5;    // 青い光の吸収係数
    double quantumYield = 0.9;
    double floorReflectance = 0.9;
    colorimetry::GaussLobe blue, converted;   // 発光の形 (高さは使わない)
};

// 上面から出る光。角度は sin²θ を等分したビン (ランバートなら全ビンが等しい)
struct PhosphorEmission {
    static constexpr int kBins = 32;
    bool   valid = false;
    // 入射した青い放射束を 1 とした割合。合計は 1
    double blue = 0.0, converted = 0.0;       // 上面から出る
    double floorLoss = 0.0;                   // 床の吸収
    double heat = 0.0;                        // 量子効率と波長変換 (ストークス) の損失
    double trapped = 0.0;                     // 回数の上限で打ち切った分
    std::array<double, kBins> blueBin{}, convertedBin{};
    colorimetry::GaussLobe blueLobe, convertedLobe;

    // ビン k の (k < 0 なら全体の) 三刺激値と分光分布
    colorimetry::XYZ xyz(int k = -1) const;
    double spectrum(double lambda_nm, int k = -1) const;
    // 変換光 / 青のピーク強度の比 (IlluminationOpts::phosRatio と同じ定義)
    double peakRatio() const;
};

// 光学的厚さ (散乱 + 吸収) の上限。超えると 1 本の追跡が長くなりすぎる
constexpr double kPhosphorMaxDepth = 100.0;
bool phosphorValid(const PhosphorLayer &p);
PhosphorEmission phosphorEmission(const PhosphorLayer &p, long long photons = 200000);

} // namespace illum
} // namespace ofd

#endif
