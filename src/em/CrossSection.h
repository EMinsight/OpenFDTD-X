// CrossSection.h — 任意の断面の多導体線路 (準 TEM)。Qt 非依存。
//
// 台形・丸の導体と水平な誘電体の層から、単位長さあたりの L・C・G・R の行列を数値で求める。
// 閉形式のある断面 (core/TransmissionLine、CoupledLines) で扱えない、幅の違う結合線路、
// 厚い導体、3 本以上、コプレーナの結合、保護膜つきの線路のためのもの。
//
//   [1] C. Wei, R. F. Harrington, J. R. Mautz, T. K. Sarkar, "Multiconductor transmission lines
//       in multilayered dielectric media", IEEE Trans. MTT-32, 439 (1984) — 全電荷の積分方程式。
//   [2] C. R. Paul, "Analysis of Multiconductor Transmission Lines", 2nd ed. (2008)。
//
// 導体の表面と誘電体の境に電荷を置き (境は分極電荷)、導体の電位と境の電束の連続から決める。
// 下の地板は鏡像で入れる。上の地板は十分に広い板で置き換える。
// L は誘電体を抜いた C から、G は損失正接に対する C の変化から、R は表皮効果の表面電流から
// 求める。周波数による実効誘電率の変化 (分散)、放射、表面の粗さは含まない。
#pragma once

#include <complex>
#include <cstddef>
#include <vector>

namespace ofd {
namespace em {

struct XsLayer { double thickness_m = 0.0, er = 1.0, tanD = 0.0; };   // 下から順。最上部の上は空気

struct XsConductor {
    bool   round = false;
    double x_m = 0.0;                   // 中心
    double y_m = 0.0;                   // 下端の高さ (下の地板、または最下層の下面から)
    double width_m = 0.0;               // 下底の幅、丸なら直径
    double topWidth_m = 0.0;            // 上底の幅。0 なら下底と同じ
    double thickness_m = 0.0;           // 0 も可 (R は出せない)。丸では使わない
    int    net = 1;                     // 0 = 基準 (地導体)、1 から信号
};

struct XsInput {
    std::vector<XsLayer> layers;
    std::vector<XsConductor> conductors;
    bool   bottomPlane = true, topPlane = false;      // 上の地板は層の最上面
    double sigma_Spm = 5.8e7;
    double quality = 1.0;                             // 分割の細かさ
};

typedef std::vector<std::vector<double>> XsMatrix;

enum class XsIssue { None, BadLayer, BadConductor, Overlap, NoSignal, NoReference, TooLarge };

struct XsResult {
    XsIssue  issue = XsIssue::NoSignal;
    bool     valid() const { return issue == XsIssue::None; }
    int      nets = 0, panels = 0;
    XsMatrix C, C0, L;                  // [F/m]、[F/m] (誘電体なし)、[H/m]
    XsMatrix lossC;                     // G = ω lossC
    XsMatrix rSkin;                     // R = rSkin √f [Ω/m]。厚み 0 の導体があれば空
    XsMatrix rDc;                       // 直流抵抗 [Ω/m]。地板が無ければ、戻りの導体の分も入る
    double   asymmetry = 0.0;           // C の非対称 (数値誤差の目安)
};

XsIssue  checkCrossSection(const XsInput &in);
XsResult solveCrossSection(const XsInput &in);

// 直列抵抗の行列の要素 [Ω/m] (直流から表皮効果まで。rSkin が空なら 0)
double xsResistance(const XsResult &r, double freq_Hz, std::size_t i, std::size_t j);
// 特性インピーダンス行列 Zc = (ZY)^(−1/2) Z [Ω]
typedef std::vector<std::complex<double>> XsComplex;  // nets × nets、行優先
XsComplex xsImpedance(const XsResult &r, double freq_Hz);

struct XsMode {
    std::complex<double> gamma;         // α + jβ [1/m]
    std::vector<double>  voltage;       // 各線の電圧の比。最大が 1
};
std::vector<XsMode> xsModes(const XsResult &r, double freq_Hz);   // 遅い順

// 2N ポートの S (行優先)。ポート k = 線 k の手前、N + k = 線 k の奥
XsComplex xsSParameters(const XsResult &r, double freq_Hz, double length_m, double z0_ohm);

} // namespace em
} // namespace ofd
