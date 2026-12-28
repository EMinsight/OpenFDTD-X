// UltrasoundProbe.h — 非破壊検査の探触子とパラメトリックアレイの閉形式。Qt 非依存 / C++14。
//
//   [1] J. Krautkrämer & H. Krautkrämer, "Ultrasonic Testing of Materials", 4th ed.,
//       Springer (1990), Ch. 4〜6: 円形振動子の近距離音場長、指向角、平底穴エコー (DGS)、
//       くさびの屈折。
//   [2] ISO 16828 (TOFD): 欠陥の深さと時間差の関係、表面の不感帯
//       √(c²tp²/4 + c·S·tp) (S = 探触子間距離の半分、tp = パルス長)。
//   [3] P. J. Westervelt, "Parametric acoustic array", J. Acoust. Soc. Am. 35, 535 (1963)。
#pragma once
#include "FocusedField.h"

#include <vector>

namespace ofd {
namespace acoustics {
namespace ultrasound {

// ── 円形平板の振動子 (直径 D、連続波) ───────────────────────────────────────
double pistonNearField(double diameter_m, double wavelength_m);     // N = (D² − λ²)/(4λ)
// 送受信を合わせて −6 dB になる片側の角度 [°] (2J1(x)/x = 1/√2 → sinθ = 0.5144 λ/D)。
// λ が大きく −6 dB まで下がらなければ 90
double pistonPulseEchoHalfAngle(double diameter_m, double wavelength_m);
// 軸上の音圧 (面の平面波の音圧に対する比) 2|sin(k(√(z²+a²) − z)/2)|
double pistonAxial(double diameter_m, double wavelength_m, double z_m);
// 平底穴 (直径 d) のエコー: 送信した音圧に対する比。(軸上の比)²·(d/D)²·減衰 (往復)。
// 穴が音束より十分小さいことが前提で、近距離音場 (z < N) では使わない
double flatBottomHoleEcho(double diameter_m, double hole_m, double wavelength_m,
                          double alpha_NpPerM, double z_m);

// ── 斜角 ────────────────────────────────────────────────────────────────────
// 屈折角 refracted_deg を得るくさびの角度 [°]。作れなければ負
double wedgeAngle(double refracted_deg, double cWedge, double cMaterial);

// ── TOFD (送受の探触子を表面に距離 2S で置く。同じモードの波だけ) ────────────
double tofdTime(double separation_m, double depth_m, double c);     // 深さの先端からの到達時間
double tofdDeadZone(double separation_m, double pulse_s, double c); // 表面の不感帯の深さ

// ── パラメトリックアレイ (Westervelt) ───────────────────────────────────────
struct ParametricInput {
    double primary_Hz = 40.0e3;        // 2 つの 1 次波 = primary ± difference/2
    double difference_Hz = 2.0e3;
    double area_m2 = 0.0314;           // 音束の断面積
    double pressure_Pa = 15.9;         // 1 次波それぞれの音圧振幅 (放射面)
    double alphaPrimary_NpPerM = 0.15; // 1 次波の吸収 (2 つとも同じとみなす)
    double alphaDifference_NpPerM = 0.0;
    double rho = 1.204, c = 343.2, beta = 1.2;
};
struct ParametricResult {
    bool   valid = false;
    double pressureAt1m_Pa = 0.0;      // 差音の音圧振幅 × 距離 [Pa·m] (軸上の遠方)
    double halfPowerHalfAngle_deg = 0.0; // −3 dB の片側の角度 (下がらなければ 180)
    double arrayLength_m = 0.0;        // 仮想音源の長さ 1/(2α₁ − α_d)
    double rayleigh_m = 0.0;           // 1 次波の音束が広がり始める距離 S/λ
    double goldberg = 0.0;             // 1 次波の β ε k / α。1 を越えると飽和で式より小さくなる
};
ParametricResult parametricArray(const ParametricInput &in);
// 差音の指向性 (音圧、軸上 = 1): 1/√(1 + (2k_d sin²(θ/2)/α_T)²)
double parametricDirectivity(const ParametricInput &in, double theta_deg);

} // namespace ultrasound
} // namespace acoustics
} // namespace ofd
