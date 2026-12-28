// CavityResponse.h — 吸音する壁を持つ直方体の空洞の中の、点音源から受音点までの周波数応答。
// Qt 非依存 / C++14。車室のこもり音の見積りに使う。
//
//   6 面それぞれが一様な、比音響アドミタンス β = ρc/Z (局所反応、実数) を持つ。
//   3 方向のうち 1 方向は両端の β を入れた閉形式で、残りの 2 方向は、β を入れて解いた (複素数の)
//   固有関数で展開する。一様な面なら変数が分かれるので、固有関数の数を増やせば厳密な解になる。
//   壁のたわみ、座席などの障害物、空気の吸収は入らない。
//
// 時間の約束は e^{+jωt}。値は、同じ音源を自由空間に置いたときの 1 m の点の音圧を 1 とした比。
#pragma once
#include <complex>
#include <functional>
#include <vector>

namespace ofd {
namespace acoustics {
namespace cavity {

struct Box {
    double size_m[3];              // x, y, z の長さ
    double admittance[3][2];       // [軸][0 = 座標 0 の面、1 = 反対の面]。0 = 剛い壁
};

// 面の上のどこでも、どの向きからも同じ強さで音が当たるときの吸音率 (残響室法の吸音率の理論値)。
// 局所反応で β が実数のとき。β = 0.638 で最大の 0.951 になる
double absorption(double admittance);
// その逆。最大を超える吸音率は最大とみなす
double admittance(double absorption);

bool valid(const Box &box);
// k: 波数 [rad/m]。src / rec: 位置 [m]。axis: 閉形式にする方向 (−1 なら、2 点が最も離れた方向)。
// その方向の間隔は長さの 0.5 % 以上が要る (近いほど多くの項を足す)。求められなければ NaN
std::complex<double> response(const Box &box, double k, const double src[3], const double rec[3], int axis = -1);

// z = 上端の面 (天井) にはめた、四辺を単純支持した一様な薄い板。外側は真空とみなす (外への放射と外の音は入らない)。
// 板の上の吸音 (admittance[2][1]) は、板に対して動く空気に効く。
struct Panel {
    double from_m[2] = { 0.0, 0.0 }, size_m[2] = { 0.0, 0.0 };       // x, y の範囲
    double mass_kg_m2 = 0.0, stiffness_Nm = 0.0, loss = 0.0;         // 面密度、曲げ剛性 D、損失係数
};
double panelMode(const Panel &panel, int m, int n);                    // 真空中の固有周波数 [Hz] (m, n は 1 から)
int panelModeCount(const Panel &panel, double upTo_Hz);                // それ以下のモードの数 (1000 を超えたら 1001)
// 板と空洞を両方向に連成させた応答。上と同じ 1 m の音圧との比。modes_Hz までの板のモードを使う
// (計算する周波数の 2 倍ほどが要る)。モードが 1 つも無いか 400 を超えるとき、2 点が条件に合わないときは NaN
std::complex<double> responseWithPanel(const Box &box, const Panel &panel, double frequency_Hz, double c_mps, double rho_kg_m3,
                                       const double src[3], const double rec[3], double modes_Hz);

// 1 方向の固有値 κ (ψ'' = −κ²ψ)。a, b: 両端の jkβ。低いほうから n 個。求められなければ空
std::vector<std::complex<double>> eigenvalues(double length_m, std::complex<double> a, std::complex<double> b, int n);

// 周波数応答を、low_Hz〜high_Hz だけを通すインパルス応答 (標本化 fs、長さは 2 の冪) にする。
// 直接音が時刻 (距離 / 音速) に来る。帯域を切るぶんの前鳴りは、末尾の lead 標本を先頭に回して残す
// (使う側は畳み込んだあと先頭の lead 標本を捨てる)。帯域の端は幅 10 Hz (下) と high_Hz の 1 割 (上) で滑らかに切る。
// 長さは、共鳴が鳴り終わるより長くとること。応答が有限でなければ空
std::vector<double> impulse(const std::function<std::complex<double>(double frequency_Hz)> &h, double fs, std::size_t length,
                            double low_Hz, double high_Hz, std::size_t lead);

} // namespace cavity
} // namespace acoustics
} // namespace ofd
