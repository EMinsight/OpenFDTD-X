// LineJunction.h — 1 点でつながった N 本の線路の N ポート S パラメータ。
// Qt 非依存 / C++17。TransmissionLineTab の 3 ポート以上の計算実体。
//
//   端子 1 ──線路 1──┬──線路 2── 端子 2 ──r──┐
//                    ├──線路 3── 端子 3 ──r──┤ (浮いた共通点)
//                    └──線路 N── 端子 N ──r──┘
//
// 等分の線路と 1/4 波長で電力分配器になる。出力側の端子を抵抗 r で共通点へ
// つなぐと Wilkinson 分配器 (2 出力なら出力間に 2r の抵抗 1 本と同じ)。
//
// 端子ごとに縦続行列 (cosh, Z·sinh, sinh/Z, cosh) を立て、接合点の電圧と各線路の
// 電流を連立で解く。アドミタンス行列は無損失の半波長で発散するので使わない。
// 接合部そのものの寄生成分 (T 分岐の C・L) は入れない — それは core/Discontinuity。
#ifndef OFD_CORE_LINEJUNCTION_H
#define OFD_CORE_LINEJUNCTION_H

#include <complex>
#include <vector>

namespace ofd {
namespace tline {

struct JunctionArm {
    std::complex<double> z0;        // 特性インピーダンス
    std::complex<double> gammaL;    // γℓ (実部 = 減衰、虚部 = 位相)
};

// 行優先 N×N の S。isolation_ohm = 端子 2 以降から共通点への抵抗 r (0 = 無し)。
// 腕が 2 本未満、基準が正でない、解けないときは空
std::vector<std::complex<double>> junctionS(const std::vector<JunctionArm> &arms,
                                            double zRef_ohm, double isolation_ohm = 0.0);

} // namespace tline
} // namespace ofd

#endif // OFD_CORE_LINEJUNCTION_H
