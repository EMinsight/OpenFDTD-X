// AirAbsorption.h — 空気による音の吸収 (ISO 9613-1:1993)。Qt 非依存 / C++14。
//
// 酸素・窒素の緩和と古典吸収の和。空間の室内応答 (SpatialRirJob) と
// パラメトリックスピーカー (UltrasoundTab)、アレイ (ArrayCoverage)、屋外騒音
// (EnvironmentalNoise) が使う。
#pragma once

namespace ofd {
namespace acoustics {
namespace air {

// 純音の吸収係数 α [dB/m]。気温 [℃]・相対湿度 [%]・気圧 [kPa]。
// 規格の適用範囲は −20〜50 ℃、10〜100 %、200 kPa 未満。
// 値が作れない入力 (湿度が 0〜100 の外、絶対零度以下など) では 0 を返す。
double absorptionDbPerM(double freqHz, double tempC, double humidityPct,
                        double pressureKPa = 101.325);

} // namespace air
} // namespace acoustics
} // namespace ofd
