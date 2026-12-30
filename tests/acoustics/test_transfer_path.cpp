// test_transfer_path.cpp — 伝達経路解析の寄与。期待値は手計算と恒等式。
#include "acoustics/core/TransferPath.h"
#include "test_common.h"

#include <cmath>

using namespace ofd::acoustics;
typedef std::complex<double> C;

int main()
{
    // 手計算: p = 3 + 4i − 1 = 2 + 4i、|p|² = 20
    const std::vector<std::vector<C>> one = { { C(3, 0) }, { C(0, 4) }, { C(-1, 0) } };
    auto r = tpa::split(one, 0, 1);
    CHECK(r.valid && r.parts.size() == 3);
    CHECK_NEAR(r.total_Pa2, 20.0, 1e-12);
    const double own[3] = { 9, 16, 1 }, share[3] = { 6.0 / 20, 16.0 / 20, -2.0 / 20 }, without[3] = { 17, 4, 25 };
    for (int i = 0; i < 3; ++i) {
        CHECK_NEAR(r.parts[std::size_t(i)].own_Pa2, own[i], 1e-12);
        CHECK_NEAR(r.parts[std::size_t(i)].share, share[i], 1e-12);
        CHECK_NEAR(r.parts[std::size_t(i)].without_Pa2, without[i], 1e-12);
    }
    // 乱数の 5 経路 × 40 本: 割合の和は 1、|p − p_i|² = |p|² (1 − 2·割合) + |p_i|²、共通の位相を回しても同じ
    unsigned seed = 4;
    std::vector<std::vector<C>> many(5, std::vector<C>(40)), turned = many;
    std::vector<double> weight(40);
    for (std::size_t k = 0; k < 40; ++k) {
        weight[k] = 1.1 + testutil::lcgUniform(seed);
        const C turn = std::polar(1.0, 3.0 * testutil::lcgUniform(seed));
        for (std::size_t i = 0; i < 5; ++i) {
            many[i][k] = C(testutil::lcgUniform(seed), testutil::lcgUniform(seed));
            turned[i][k] = many[i][k] * turn;
        }
    }
    r = tpa::split(many, 3, 31, weight);
    const auto t = tpa::split(turned, 3, 31, weight);
    double sum = 0, total = 0;
    for (std::size_t k = 3; k < 31; ++k) total += weight[k] * std::norm(many[0][k] + many[1][k] + many[2][k] + many[3][k] + many[4][k]);
    CHECK_NEAR(r.total_Pa2, total, 1e-12 * total);
    for (std::size_t i = 0; i < 5; ++i) {
        sum += r.parts[i].share;
        CHECK_NEAR(r.parts[i].without_Pa2, r.total_Pa2 * (1 - 2 * r.parts[i].share) + r.parts[i].own_Pa2, 1e-10 * total);
        CHECK_NEAR(t.parts[i].share, r.parts[i].share, 1e-12);
    }
    CHECK_NEAR(sum, 1.0, 1e-12);
    // 完全に打ち消し合うとき
    r = tpa::split({ { C(1, 0) }, { C(-1, 0) } }, 0, 1);
    CHECK(r.valid && r.total_Pa2 == 0.0 && r.parts[0].share == 0.0 && r.parts[0].without_Pa2 == 1.0);

    CHECK(!tpa::split({}, 0, 1).valid);
    CHECK(!tpa::split(one, 0, 0).valid);
    CHECK(!tpa::split(one, 0, 2).valid);
    CHECK(!tpa::split(many, 0, 40, std::vector<double>(3, 1.0)).valid);
    CHECK(!tpa::split({ { C(std::nan(""), 0) } }, 0, 1).valid);

    // A 特性: IEC 61672-1 の表の値 (0.1 dB に丸めたもの)。表は呼び値でなく正確な周波数 1000·10^(0.3k) の値
    const double table[] = { -39.4, -26.2, -16.1, -8.6, -3.2, 0.0, 1.2, 1.0, -1.1 };
    for (int k = 0; k < 9; ++k) CHECK_NEAR(10 * std::log10(tpa::aWeight(1000 * std::pow(10.0, 0.3 * (k - 5)))), table[k], 0.051);
    return testutil::summary("transfer_path");
}
