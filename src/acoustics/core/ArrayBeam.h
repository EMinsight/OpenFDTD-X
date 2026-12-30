// ArrayBeam.h — 超音波アレイの送受信ビーム (パルスエコー)。Qt 非依存 / C++14。
//
// 走査線を 1 本決め、点反射体を 1 つ置いたときに整相加算したエコーの包絡線を求める。
//   E(t; r) = |∫ G(f) H送(f, r) H受(f, r) e^{i2πft} df|
//   H(f, r) = Σ_n w_n D_n(f, r) e^{−α(f) d_n} / d_n · e^{−ik(d_n + 遅延 n)}
// d_n は素子 n の中心から反射体までの距離、D は幅 = ピッチの素子の指向性
// sinc((kp/2) sinβ)·cosβ (Selfridge, Kino & Khuri-Yakub, Appl. Phys. Lett. 37, 35, 1980)、
// G は −6 dB の比帯域で決まるガウス形のスペクトル (送受信を合わせた値)。
//
// 含めないもの: 素子の高さ方向 (スライス厚)、非線形、音速のむら、多重反射、
// 素子どうしの結合。アレイの面内 (x-z 面) だけを扱う。
#pragma once
#include "FocusedField.h"

#include <vector>

namespace ofd {
namespace acoustics {
namespace ultrasound {

struct ArrayBeamInput {
    int    elements = 64;          // 送受信に使う素子数 (2〜1024)
    double pitch_m = 0.30e-3;
    double radius_m = 0.0;         // コンベックスの曲率半径。0 = 平ら
    double frequency_Hz = 5.0e6;
    double bandwidth = 0.70;       // 送受信を合わせた −6 dB 比帯域 (0.02〜1.5)
    double focus_m = 0.040;        // 開口の中心からの距離
    double steer_deg = 0.0;        // ±60°
    bool   txFocus = true;         // false = 平らな波面で送る
    bool   rxDynamic = true;       // 受信の焦点を深さごとに動かす。false = focus_m に固定
    bool   hanning = true;         // 送受信とも
    int    planeWaves = 0;         // 2 以上 = 平面波コンパウンディング (txFocus より優先)
    double planeMax_deg = 10.0;    // 平面波の角度の範囲 (走査線の向き ± この値)
    bool   absorption = true;
    Medium medium;
};

// 1 つの反射体に対するエコーの包絡線。t = 2·depth/c を深さに直した等間隔の標本
struct EchoEnvelope {
    double depth0_m = 0.0, step_m = 0.0;
    std::vector<double> amp;
    double peak = 0.0, peakDepth_m = 0.0;
    double centroid_Hz = 0.0;      // エコーのパワースペクトルの重心
};

class ArrayBeam {
public:
    // 入力が範囲外なら valid() が false
    explicit ArrayBeam(const ArrayBeamInput &in);
    bool valid() const { return m_ok; }

    // 走査線上の距離 range_m に合わせて整相し、反射体を (x, z) に置く (z > 0)
    EchoEnvelope echo(double range_m, double x_m, double z_m) const;
    // 走査線の上の点と、それに垂直な向きへ s だけずらした点
    void point(double range_m, double s_m, double *x_m, double *z_m) const;

    double wavelength_m() const { return m_in.medium.c / m_in.frequency_Hz; }
    double aperture_m() const;     // 両端の素子の外側の縁の間隔
    // 走査線に垂直な方向の −6 dB 幅 (ピークの半分になる点の間隔)。求まらなければ 0
    double lateralWidth(double range_m) const;
    double axialWidth(double range_m) const;       // 深さ方向の −6 dB 幅
    // 平らなアレイのグレーティングローブの向き [°] (中心周波数、無ければ空)
    std::vector<double> gratingAngles() const;

    // 素子の中心、向き、重み。中央が原点で、z が前
    struct Element { double x, z, nx, nz, w; };
    const std::vector<Element> &elements() const { return m_el; }
    const ArrayBeamInput &input() const { return m_in; }

private:
    ArrayBeamInput m_in;
    bool m_ok = false;
    double m_ux = 0.0, m_uz = 1.0;
    std::vector<Element> m_el;
};

struct BeamPattern {
    std::vector<double> angle_deg, level_dB;       // 焦点の距離の円弧上、最大を 0 dB
    bool   hasSidelobe = false;                    // 主ローブの外の最大
    double sidelobe_dB = 0.0, sidelobeAngle_deg = 0.0;
};
BeamPattern beamPattern(const ArrayBeam &beam, double range_m, int points = 721);

} // namespace ultrasound
} // namespace acoustics
} // namespace ofd
