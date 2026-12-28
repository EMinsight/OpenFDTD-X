// test_cavity.cpp — 吸音する壁を持つ直方体の応答。
// 式と別に作った 3 つ (剛い壁のモードの 3 重和、差分法の直接解、どの方向を閉形式にしても同じ値) と比べる。
#include "acoustics/core/CavityResponse.h"
#include "test_common.h"

#include <algorithm>

#include <cmath>
#include <random>
#include <vector>

using namespace ofd::acoustics;

namespace {

const double kPi = 3.14159265358979323846;
typedef std::complex<double> cplx;

void coefficients()
{
    // 斜め入射 α(θ) = 4 β cosθ / (cosθ + β)² を拡散入射で平均した数値積分
    for (double y : { 1e-4, 5e-4, 0.01, 0.1, 0.3, 0.638 }) {
        double sum = 0.0;
        const int n = 200000;
        for (int i = 0; i < n; ++i) {
            const double c = (i + 0.5) / n;
            sum += 4.0 * y * c / ((c + y) * (c + y)) * 2.0 * c / n;
        }
        CHECK_NEAR(cavity::absorption(y) / sum, 1.0, 1e-4);
        CHECK_NEAR(cavity::admittance(cavity::absorption(y)), y, 1e-3 * y);
    }
    CHECK_NEAR(cavity::absorption(0.638), 0.951, 1e-3);
    CHECK(cavity::absorption(0.6) < cavity::absorption(0.638) && cavity::absorption(0.68) < cavity::absorption(0.638));
    CHECK(cavity::admittance(0.0) == 0.0 && cavity::admittance(1.0) == cavity::admittance(0.96));
}

// 剛い壁。共振から離れた周波数で、教科書のモードの 3 重和と比べる
void rigid()
{
    const cavity::Box box = { { 2.4, 1.45, 1.15 }, { { 0, 0 }, { 0, 0 }, { 0, 0 } } };
    const double s[3] = { 0.3, 0.4, 0.2 }, r[3] = { 1.5, 1.1, 0.95 };
    for (double k : { 0.4, 2.0, 3.3 }) {
        double sum = 0.0;
        const int n = 200;                             // 1/κ² の裾は、交互に打ち消し合って速く小さくなる
        for (int a = 0; a < n; ++a)
            for (int b = 0; b < n; ++b)
                for (int c = 0; c < n; ++c) {
                    const double x = a * kPi / 2.4, y = b * kPi / 1.45, z = c * kPi / 1.15, t = x * x + y * y + z * z;
                    // なめらかに打ち切る (箱で切ると裾が振動する)
                    const double soft = std::exp(-t / (90.0 * 90.0));
                    const double w = (a ? 2 : 1) * (b ? 2 : 1) * (c ? 2 : 1) / (2.4 * 1.45 * 1.15);
                    if (soft < 1e-9) break;
                    sum += soft * w * std::cos(x * 0.3) * std::cos(x * 1.5) * std::cos(y * 0.4) * std::cos(y * 1.1)
                        * std::cos(z * 0.2) * std::cos(z * 0.95) / (t - k * k);
                }
        const cplx p = cavity::response(box, k, s, r);
        CHECK_NEAR(p.real() / (4.0 * kPi * sum), 1.0, 2e-3);         // 打ち切りの分
        CHECK(std::abs(p.imag()) < 1e-9 * std::abs(p));
    }
}

// どの軸を閉形式にしても、音源と受音点を入れ替えても同じ。固有値を 1 つでも取り違えると合わない
void axes()
{
    std::mt19937 random(3);
    const auto u = [&random] { return (double(random()) + 0.5) / 4294967296.0; };
    double worst = 0.0;
    for (int n = 0; n < 60; ++n) {
        cavity::Box box;
        double s[3], r[3];
        for (int d = 0; d < 3; ++d) {
            box.size_m[d] = 0.8 + 2.5 * u();
            for (int e = 0; e < 2; ++e) box.admittance[d][e] = n % 5 == 0 ? 0.638 * u() : 0.2 * u() * u();
            s[d] = 0.2 * u() * box.size_m[d];
            r[d] = (0.7 + 0.3 * u()) * box.size_m[d];
        }
        const double k = 0.3 + 9.0 * u();
        const cplx p = cavity::response(box, k, s, r, 0);
        CHECK(std::isfinite(p.real()));
        for (int d = 1; d < 3; ++d) worst = std::max(worst, std::abs(cavity::response(box, k, s, r, d) - p) / std::abs(p));
        worst = std::max(worst, std::abs(cavity::response(box, k, r, s, 0) - p) / std::abs(p));
    }
    std::printf("  axes: %.2e\n", worst);
    CHECK(worst < 1e-5);
}

// 差分法。壁の面は格子の端のセルの外側にあり、∂p/∂n = −jkβp を面で課す。帯行列を直接解く
cplx differences(const cavity::Box &box, double k, const int n[3], const int s[3], const int r[3])
{
    const double h[3] = { box.size_m[0] / n[0], box.size_m[1] / n[1], box.size_m[2] / n[2] };
    const int band = n[1] * n[2], total = n[0] * band, width = 2 * band + 1;
    std::vector<cplx> a(std::size_t(total) * width, 0.0), f(total, 0.0);
    const int stride[3] = { n[1] * n[2], n[2], 1 };
    for (int i = 0; i < total; ++i) {
        const int at[3] = { i / stride[0], i / stride[1] % n[1], i % n[2] };
        cplx d = k * k;
        for (int e = 0; e < 3; ++e) {
            const double g = 1.0 / (h[e] * h[e]);
            for (int side = 0; side < 2; ++side) {
                if (at[e] == (side ? n[e] - 1 : 0)) {
                    const cplx y = cplx(0.0, k * box.admittance[e][side]);
                    d -= y / (1.0 + 0.5 * h[e] * y) / h[e];
                } else {
                    d -= g;
                    a[std::size_t(i) * width + band + (side ? stride[e] : -stride[e])] = g;
                }
            }
        }
        a[std::size_t(i) * width + band] = d;
    }
    f[s[0] * stride[0] + s[1] * stride[1] + s[2]] = -1.0 / (h[0] * h[1] * h[2]);
    for (int i = 0; i < total; ++i)
        for (int j = i + 1; j <= std::min(total - 1, i + band); ++j) {
            const cplx w = a[std::size_t(j) * width + band + i - j] / a[std::size_t(i) * width + band];
            if (w == 0.0) continue;
            for (int c = 0; c <= band && i + c < total; ++c)
                a[std::size_t(j) * width + band + i - j + c] -= w * a[std::size_t(i) * width + band + c];
            f[j] -= w * f[i];
        }
    for (int i = total - 1; i >= 0; --i) {
        for (int c = 1; c <= band && i + c < total; ++c) f[i] -= a[std::size_t(i) * width + band + c] * f[i + c];
        f[i] /= a[std::size_t(i) * width + band];
    }
    return 4.0 * kPi * f[r[0] * stride[0] + r[1] * stride[1] + r[2]];
}

void againstDifferences()
{
    const cavity::Box box = { { 1.2, 0.9, 0.6 }, { { 0.02, 0.3 }, { 0.0, 0.1 }, { 0.15, 0.05 } } };
    for (double k : { 1.0, 3.6, 5.5 }) {
        cplx p[2];
        cplx want = 0.0;
        for (int fine = 0; fine < 2; ++fine) {
            // 3 倍に細かくすると、粗い格子のセルの中心が細かい格子の中心にも来る
            const int m = fine ? 3 : 1, n[3] = { 8 * m, 6 * m, 4 * m };
            const int s[3] = { fine ? 4 : 1, fine ? 4 : 1, fine ? 1 : 0 }, r[3] = { fine ? 19 : 6, fine ? 13 : 4, fine ? 7 : 2 };
            p[fine] = differences(box, k, n, s, r);
            const double x[3] = { 0.225, 0.225, 0.075 }, y[3] = { 0.975, 0.675, 0.375 };
            want = cavity::response(box, k, x, y);
        }
        const cplx limit = p[1] + (p[1] - p[0]) / 8.0;          // 2 次の誤差を消す
        std::printf("  differences k %.1f: %.4f (without extrapolation %.4f)\n", k, std::abs(limit - want) / std::abs(want),
                    std::abs(p[1] - want) / std::abs(want));
        CHECK(std::abs(limit - want) < 0.01 * std::abs(want));
    }
}

// 板との連成を、空洞も板も差分で離散化した別の解き方と比べる。板は天井の 4 × 4 セル (0.6 m 角)
cplx panelDifferences(const cavity::Box &box, const cavity::Panel &panel, double k, double c, double rho, int fine)
{
    const int m = fine ? 3 : 1, n[3] = { 8 * m, 6 * m, 4 * m }, band = n[1] * n[2], total = n[0] * band, width = 2 * band + 1;
    const double h = 0.15 / m, omega = k * c;
    const int stride[3] = { band, n[2], 1 };
    std::vector<cplx> a(std::size_t(total) * width, 0.0);
    for (int i = 0; i < total; ++i) {
        const int at[3] = { i / stride[0], i / stride[1] % n[1], i % n[2] };
        cplx d = k * k;
        for (int e = 0; e < 3; ++e)
            for (int side = 0; side < 2; ++side) {
                const cplx y = cplx(0.0, k * box.admittance[e][side]);
                if (at[e] == (side ? n[e] - 1 : 0)) { d -= y / (1.0 + 0.5 * h * y) / h; continue; }
                d -= 1.0 / (h * h);
                a[std::size_t(i) * width + band + (side ? stride[e] : -stride[e])] = 1.0 / (h * h);
            }
        a[std::size_t(i) * width + band] = d;
    }
    // LU (軸選択なし、下三角も残す)
    for (int i = 0; i < total; ++i)
        for (int j = i + 1; j <= std::min(total - 1, i + band); ++j) {
            cplx &w = a[std::size_t(j) * width + band + i - j];
            if (w == 0.0) continue;
            w /= a[std::size_t(i) * width + band];
            for (int q = 1; q <= band && i + q < total; ++q) a[std::size_t(j) * width + band + i - j + q] -= w * a[std::size_t(i) * width + band + q];
        }
    const auto solve = [&](std::vector<cplx> f) {
        for (int i = 0; i < total; ++i)
            for (int j = std::max(0, i - band); j < i; ++j) f[i] -= a[std::size_t(i) * width + band + j - i] * f[j];
        for (int i = total - 1; i >= 0; --i) {
            for (int j = i + 1; j <= std::min(total - 1, i + band); ++j) f[i] -= a[std::size_t(i) * width + band + j - i] * f[j];
            f[i] /= a[std::size_t(i) * width + band];
        }
        return f;
    };
    const auto cell = [&](int x, int y, int z) { return x * stride[0] + y * stride[1] + z; };
    const int w = 4 * m, count = w * w;                    // 板のセル。左手前の角は (0.15, 0.15)
    const auto roof = [&](int p) { return cell(m + p / w, m + p % w, n[2] - 1); };
    const cplx jw(0.0, omega), y(0.0, k * box.admittance[2][1]), film = 1.0 + 0.5 * h * y;
    std::vector<cplx> f(total, 0.0);
    f[fine ? cell(4, 4, 1) : cell(1, 1, 0)] = -4.0 * kPi / (h * h * h);
    const std::vector<cplx> open = solve(f);
    std::vector<std::vector<cplx>> from;
    for (int p = 0; p < count; ++p) {                    // そのセルの板が外へ 1 m/s
        std::fill(f.begin(), f.end(), 0.0);
        f[roof(p)] = jw * rho / film / h;
        from.push_back(solve(f));
    }
    std::vector<double> lap(std::size_t(count) * count, 0.0);          // 縁で 0 (外側のセルは逆符号)
    for (int p = 0; p < count; ++p)
        for (int e = 0; e < 4; ++e) {
            const int x = p / w + (e == 0) - (e == 1), z = p % w + (e == 2) - (e == 3);
            lap[std::size_t(p * count + p)] -= 1.0 / (h * h);
            if (x < 0 || z < 0 || x >= w || z >= w) lap[std::size_t(p * count + p)] -= 1.0 / (h * h);
            else lap[std::size_t(p * count + x * w + z)] += 1.0 / (h * h);
        }
    std::vector<cplx> g(std::size_t(count) * count), v(count);
    for (int p = 0; p < count; ++p) {
        v[p] = open[roof(p)] / film;
        for (int q = 0; q < count; ++q) {
            double twice = 0.0;
            for (int l = 0; l < count; ++l) twice += lap[std::size_t(p * count + l)] * lap[std::size_t(l * count + q)];
            g[std::size_t(p * count + q)] = panel.stiffness_Nm * cplx(1.0, panel.loss) * twice / jw - from[q][roof(p)] / film;
            if (p == q) g[std::size_t(p * count + q)] += jw * panel.mass_kg_m2 + 0.5 * h * jw * rho / film;
        }
    }
    for (int i = 0; i < count; ++i) {                    // 軸選択つきの掃き出し
        int best = i;
        for (int r = i; r < count; ++r) if (std::abs(g[std::size_t(r * count + i)]) > std::abs(g[std::size_t(best * count + i)])) best = r;
        for (int q = 0; q < count; ++q) std::swap(g[std::size_t(i * count + q)], g[std::size_t(best * count + q)]);
        std::swap(v[i], v[best]);
        for (int r = 0; r < count; ++r) {
            if (r == i) continue;
            const cplx s = g[std::size_t(r * count + i)] / g[std::size_t(i * count + i)];
            for (int q = i; q < count; ++q) g[std::size_t(r * count + q)] -= s * g[std::size_t(i * count + q)];
            v[r] -= s * v[i];
        }
    }
    const int rec = fine ? cell(19, 13, 7) : cell(6, 4, 2);
    cplx p = open[rec];
    for (int q = 0; q < count; ++q) p += from[q][rec] * v[q] / g[std::size_t(q * count + q)];
    return p;
}

void panels()
{
    const cavity::Box box = { { 1.2, 0.9, 0.6 }, { { 0.4, 0.1 }, { 0.3, 0.1 }, { 0.35, 0.08 } } };
    const double s[3] = { 0.225, 0.225, 0.075 }, r[3] = { 0.975, 0.675, 0.375 }, c = 343.0, rho = 1.2;
    cavity::Panel panel;
    panel.from_m[0] = panel.from_m[1] = 0.15;
    panel.size_m[0] = panel.size_m[1] = 0.6;
    panel.mass_kg_m2 = 2.0;
    panel.loss = 0.4;             // 差分の板の固有周波数は粗い格子で 1 割ずれるので、共鳴を鈍らせて比べる
    panel.stiffness_Nm = 2.0 * std::pow(2 * kPi * 60.0 / (2 * std::pow(kPi / 0.6, 2)), 2);      // 1 次が 60 Hz
    CHECK_NEAR(cavity::panelMode(panel, 1, 1), 60.0, 1e-9);
    CHECK_NEAR(cavity::panelMode(panel, 1, 2), 150.0, 1e-9);
    CHECK(cavity::panelModeCount(panel, 59) == 0 && cavity::panelModeCount(panel, 61) == 1 && cavity::panelModeCount(panel, 151) == 3);
    for (double f : { 40.0, 63.0, 90.0, 146.0, 170.0 }) {
        const double k = 2 * kPi * f / c;
        const cplx p = cavity::responseWithPanel(box, panel, f, c, rho, s, r, 3000), stiff = cavity::response(box, k, s, r);
        const cplx a = panelDifferences(box, panel, k, c, rho, 0), b = panelDifferences(box, panel, k, c, rho, 1), limit = b + (b - a) / 8.0;
        std::printf("  panel %g Hz: %.4f (one grid %.4f), effect of the panel %.2f\n", f, std::abs(limit - p) / std::abs(p), std::abs(b - p) / std::abs(p),
                    std::abs(p - stiff) / std::abs(stiff));
        CHECK(std::abs(limit - p) < 0.02 * std::abs(p));
        CHECK(std::abs(p - cavity::responseWithPanel(box, panel, f, c, rho, r, s, 3000)) < 1e-6 * std::abs(p));       // 相反
        CHECK(std::abs(p - cavity::responseWithPanel(box, panel, f, c, rho, s, r, 1000)) < 0.01 * std::abs(p));
        cavity::Panel heavy = panel;
        heavy.mass_kg_m2 *= 1e7;
        heavy.stiffness_Nm *= 1e7;
        CHECK(std::abs(cavity::responseWithPanel(box, heavy, f, c, rho, s, r, 1000) - stiff) < 1e-4 * std::abs(stiff));
    }
    CHECK(!std::isfinite(cavity::responseWithPanel(box, panel, 50, c, rho, s, r, 50).real()));       // モードが無い
    CHECK(!std::isfinite(cavity::responseWithPanel(box, panel, 50, c, rho, s, r, 1e5).real()));      // 多すぎる
    panel.from_m[0] = 0.7;
    CHECK(!std::isfinite(cavity::responseWithPanel(box, panel, 50, c, rho, s, r, 1000).real()));     // はみ出す
}

void refused()
{
    cavity::Box box = { { 2, 1.5, 1.2 }, { { 0.1, 0.1 }, { 0.1, 0.1 }, { 0.1, 0.1 } } };
    const double s[3] = { 0.5, 0.5, 0.5 }, near[3] = { 0.505, 0.505, 0.505 }, out[3] = { 2.1, 0.5, 0.5 }, far[3] = { 1.8, 1.0, 1.0 };
    CHECK(std::isfinite(cavity::response(box, 3.0, s, far).real()));
    CHECK(!std::isfinite(cavity::response(box, 3.0, s, near).real()));
    CHECK(!std::isfinite(cavity::response(box, 3.0, s, out).real()));
    CHECK(!std::isfinite(cavity::response(box, 0.0, s, far).real()));
    box.admittance[1][0] = -0.1;
    CHECK(!cavity::valid(box) && !std::isfinite(cavity::response(box, 3.0, s, far).real()));
}

} // namespace

// インパルス応答: 1 つの遅れと、音源から受音点までの応答そのもの
void impulses()
{
    const double fs = 8000, pi = 3.14159265358979323846;
    const std::size_t n = 32768, lead = 2000;          // 余白は画面の書き出しと同じ 0.25 秒
    // 100 標本の遅れ・大きさ 0.5。帯域内の正弦波は 0.5 倍で 100 標本遅れる
    const auto delay = [&](double f) { return std::polar(0.5, -2 * pi * f * 100 / fs); };
    const std::vector<double> d = cavity::impulse(delay, fs, n, 20, 1000, lead);
    CHECK(d.size() == n);
    CHECK(std::max_element(d.begin(), d.end()) - d.begin() == std::ptrdiff_t(lead + 100));
    cavity::Box b = { { 2.4, 1.45, 1.15 }, { { 0.05, 0.05 }, { 0.1, 0.1 }, { 0.2, 0.15 } } };
    const double src[3] = { 0.1, 0.7, 0.2 }, rec[3] = { 1.2, 1.05, 0.95 };
    const auto h = [&](double f) { return cavity::response(b, 2 * pi * f / 343.0, src, rec); };
    const std::vector<double> x = cavity::impulse(h, fs, n, 20, 1000, lead);
    double all = 0, before = 0, late = 0;
    for (std::size_t i = 0; i < n; ++i) {
        all += x[i] * x[i];
        if (i < 200) before += x[i] * x[i];
        if (i > n - 800) late += x[i] * x[i];
    }
    std::printf("  impulse: before %.2e, late %.2e\n", before / all, late / all);
    CHECK(before < 1e-4 * all && late < 1e-6 * all);       // 前鳴りは余白に収まり、鳴り終わっている
    for (double f : { 60.0, 143.3, 310.0, 777.0 }) {          // 標本の間の周波数でも、和をとれば元の応答
        std::complex<double> sum(0, 0);
        for (std::size_t i = 0; i < n; ++i) sum += x[i] * std::polar(1.0, -2 * pi * f * (double(i) - double(lead)) / fs);
        std::printf("  impulse %g Hz: %.2e\n", f, std::abs(sum - h(f)) / std::abs(h(f)));
        CHECK(std::abs(sum - h(f)) < 3e-3 * std::abs(h(f)));
    }
    CHECK(cavity::impulse(h, fs, 1000, 20, 1000, 10).empty());
    CHECK(cavity::impulse(h, 2100, n, 20, 1000, 10).empty());
    CHECK(cavity::impulse([](double) { return std::complex<double>(std::nan(""), 0); }, fs, n, 20, 1000, 10).empty());
}

int main()
{
    impulses();
    coefficients();
    rigid();
    axes();
    againstDifferences();
    panels();
    refused();
    return testutil::summary("cavity");
}
