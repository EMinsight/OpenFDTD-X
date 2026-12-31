// SphericalHead.h — 頭を剛な球とみなした、両耳の伝達関数 (HRTF)。Qt 非依存 / C++14
//
// 球の表面の音圧を、頭が無いときの中心の音圧で割った値。平面波が耳の向きから角度 θ で来るとき
//
//   H(θ) = Σ_m (2m+1) j^m P_m(cosθ) · (−j) / (x² h_m⁽²⁾'(x))      x = ka  (時間は e^{+jωt})
//
// これは波動方程式の厳密解で、両耳の時間差 (低い音で 3a sinφ/c、高い音で (a/c)(φ + sinφ))
// と音圧差、陰の側の回り込みが入る。計測データは要らない。
// 出典: R. O. Duda and W. L. Martens, J. Acoust. Soc. Am. 104(5), 3048-3058 (1998)。
//
// 距離 r の点音源なら、中心の自由音場 e^{−jkr}/r に対して
//
//   H(r, θ) = −(kr/x²) e^{jkr} Σ_m (2m+1) P_m(cosθ) h_m⁽²⁾(kr) / h_m⁽²⁾'(x)
//
// 近いほど、低い音でも左右の音圧差が大きくなる (平面波ではほとんど付かない)。
//
// 含まないもの: 耳介・胴・髪。**上下と前後の聞き分けの手がかりはほとんど無い** (球は耳を
// 通る軸のまわりに対称)。耳を真横より少し後ろ (±100°) に置くと、前後にわずかな差が付く。
#pragma once
#include <complex>

namespace ofd {
namespace acoustics {

struct SphericalHead {
    double radius;             // [m] 既定 0.0875
    double earAzimuth_deg;     // 正面からの耳の角度。既定 100
    double soundSpeed;
    SphericalHead() : radius(0.0875), earAzimuth_deg(100.0), soundSpeed(343.0) {}

    // 耳の向きと音の来る向きのなす角 (cos) に対する伝達関数。中心を時刻の基準にする
    std::complex<double> response(double freqHz, double cosAngle) const;
    // 波面が耳に着く時刻 (中心が基準)。直接見えれば −(a/c) cosθ、陰なら (a/c)(θ − 90°)
    double arrival(double cosAngle) const;
    // 中心から distance_m (> radius) の点音源。中心に着く自由音場の音が基準 (大きさ・時刻とも)
    std::complex<double> response(double freqHz, double cosAngle, double distance_m) const;
    double arrival(double cosAngle, double distance_m) const;
    // 耳の向き (x = 前、y = 左、z = 上)。ear = 0 左、1 右
    void earDirection(int ear, double out[3]) const;
};

} // namespace acoustics
} // namespace ofd
