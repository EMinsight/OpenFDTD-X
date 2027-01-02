// FacadeNoise.h — 外壁・窓を通って室内に届く騒音を、1/3 オクターブ帯域ごとに計算する (Qt 非依存 / C++14)
//
//   Lp2(f) = Lp1(f) − R(f) + 10·log10(S/A)      R(f) は壁・窓・換気口の透過率の面積平均
//
// 使う帯域は 100 Hz〜5 kHz (オクターブで 125 Hz〜4 kHz の 6 つ)。単一数値 Rw とスペクトル適応項による
// 概算 (SoundInsulation の receivingLevel) と違い、騒音のスペクトルと壁・窓の弱い帯域の重なりがそのまま効く。
#pragma once
#include "SoundInsulation.h"

#include <vector>

namespace ofd {
namespace acoustics {
namespace insulation {

// 建物が無いときの騒音レベル L を、室内の式に入れる Lp1 に直す量。10·log10(2) ≈ 3 dB。
// Lp2 = Lp1 − R + 10·log10(S/A) は、壁に当たる強さが p²/(4ρc) の音場 (四方八方から来る音) の式。外からの音は
// 壁の側の半球からだけ来るので、向きが一様なら同じ音圧でも当たる強さは p²/(2ρc) になる。
// 壁の前で測ったレベルは、反射した音のエネルギーが加わって同じだけ大きいので、直さなくてよい
extern const double kFreeFieldToFacade_dB;

const int kFacadeFirst   = 3;     // 100 Hz
const int kFacadeCount   = 18;    // 100..5000 Hz
const int kFacadeOctaves = 6;     // 125, 250, 500, 1k, 2k, 4k Hz

// 騒音の形: A 特性をかけた帯域レベル [dB] (21 帯域、合計の基準は問わない)。エネルギーの無い帯域は -999。
std::vector<double> isoNoiseShape(int spectrumKind);                       // ISO 717-1 の No.1 / No.2 (100〜3150 Hz)
std::vector<double> octaveNoiseShape(const std::vector<double> &octave_dB); // 125 Hz〜4 kHz の 6 つ (A 特性をかける前)

// R(f) の形 (21 帯域)
std::vector<double> contourShape(double rw);                               // ISO 717-1 の基準曲線の形で Rw を持つ
std::vector<double> glassShape(double paneMm, double gapMm, double pane2Mm, double rw); // ガラスの計算値を Rw にそろえる。gapMm = 0 は単板
std::vector<double> octaveReduction(const std::vector<double> &octave_dB); // 125 Hz〜4 kHz の 6 つ

struct FacadeElement {
    double area_m2;
    std::vector<double> R;        // 21 帯域 [dB]
};

struct FacadeResult {
    bool valid = false;
    double outdoor[kNumBands], indoor[kNumBands];   // A 特性をかけた帯域レベル [dB]
    double R[kNumBands];                            // 合成した R [dB]
    double indoor_dBA = 0.0;
    double R_A = 0.0;             // 騒音のスペクトルで重み付けした R (ISO 717-1 の Rw + C / Rw + Ctr を丸めないもの)
    int worst = 0;                // 室内でいちばん大きい帯域
    std::vector<double> share;    // 室内に届くエネルギーのうち、各要素が通す割合 (合計 1)
};

FacadeResult facadeNoise(const std::vector<double> &shape, double level_dBA,
                         const std::vector<FacadeElement> &elements, double absorption_m2);

} // namespace insulation
} // namespace acoustics
} // namespace ofd
