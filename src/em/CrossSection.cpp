// CrossSection.cpp — CrossSection.h の実装
#include "CrossSection.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace ofd {
namespace em {

namespace {
const double kPi = 3.14159265358979323846;
const double kE0 = 8.8541878128e-12, kM0 = 1.25663706212e-6;
typedef std::complex<double> C;

struct Pt { double x, y; };
struct Panel {
    Pt a, b;                            // 進行方向の左が外 (法線)
    Pt n, mid;
    double len;
    int  conductor;                     // −1 は誘電体の境
    bool sheet;                         // 厚み 0 (両面に電界がある)
    int  outer, inner;                  // 法線の側と反対側の層 (導体の中は使わない)
    double square;                      // 角の近くで、電荷の 2 乗の平均が平均の 2 乗の何倍か
};

// 区間 [0, len] を両端から等比に刻む
std::vector<double> grade(double len, double h0, double h1, double growth, double cap)
{
    std::vector<double> left(1, 0.0), right(1, len);
    double a = std::min(h0, len / 2), b = std::min(h1, len / 2);
    while (right.back() - left.back() > 1.5 * std::min(a, b) + 1e-12 * len) {
        const double rest = right.back() - left.back();
        if (a <= b) {
            left.push_back(left.back() + std::min(a, rest / 2));
            a = std::min(a * growth, cap);
        } else {
            right.push_back(right.back() - std::min(b, rest / 2));
            b = std::min(b * growth, cap);
        }
    }
    for (std::size_t i = right.size(); i-- > 0;)
        if (right[i] > left.back() + 1e-9 * len) left.push_back(right[i]);
    return left;
}

double topOf(const XsConductor &c) { return c.y_m + (c.round ? c.width_m : c.thickness_m); }
double topWidth(const XsConductor &c) { return c.topWidth_m > 0.0 ? c.topWidth_m : c.width_m; }

// 高さ y で導体が占める幅の半分 (無ければ負)
double halfWidth(const XsConductor &c, double y)
{
    const double t = topOf(c) - c.y_m, tol = 1e-9 * std::max(t, c.width_m);
    if (y < c.y_m - tol || y > c.y_m + t + tol) return -1.0;
    if (c.round) {
        const double r = c.width_m / 2, d = y - c.y_m - r;
        return d * d < r * r ? std::sqrt(r * r - d * d) : -1.0;
    }
    const double s = t > 0.0 ? std::min(1.0, std::max(0.0, (y - c.y_m) / t)) : 0.0;
    return 0.5 * (c.width_m + (topWidth(c) - c.width_m) * s);
}

struct Mesh {
    std::vector<Panel> panels;
    std::vector<double> er, tanD;       // 層。最後が空気 (下の地板が無ければ先頭も空気)
    std::vector<double> top;            // 各層の上面 (最後は +∞)
    std::vector<XsConductor> all;       // 上の地板を足したもの
};

int layerAt(const Mesh &m, double y)
{
    int k = 0;
    while (k + 1 < int(m.top.size()) && y > m.top[std::size_t(k)]) ++k;
    return k;
}

void add(Mesh *m, Pt a, Pt b, int conductor, bool sheet)
{
    Panel p;
    p.a = a;
    p.b = b;
    p.len = std::hypot(b.x - a.x, b.y - a.y);
    p.n = Pt{ -(b.y - a.y) / p.len, (b.x - a.x) / p.len };
    p.mid = Pt{ 0.5 * (a.x + b.x), 0.5 * (a.y + b.y) };
    p.conductor = conductor;
    p.sheet = sheet;
    const double d = 1e-6 * p.len;
    p.outer = layerAt(*m, p.mid.y + d * p.n.y);
    p.inner = layerAt(*m, p.mid.y - d * p.n.y);
    p.square = 1.0;
    m->panels.push_back(p);
}

// 角からの距離 s0〜s1 で電荷が s^p のとき、2 乗の平均 / 平均の 2 乗
double squareRatio(double s0, double s1, double p)
{
    const double mean = (std::pow(s1, p + 1) - std::pow(s0, p + 1)) / (p + 1);
    return (std::pow(s1, 2 * p + 1) - std::pow(s0, 2 * p + 1)) / (2 * p + 1) * (s1 - s0) / (mean * mean);
}

// 線分 a→b を刻んで足す。層の境をまたぐ所では必ず切る。
// pa・pb は両端の角の電荷の強まり方 (距離の何乗か)
void edge(Mesh *m, Pt a, Pt b, int conductor, bool sheet, double h, double growth, double cap,
          double pa = 0.0, double pb = 0.0)
{
    const double len = std::hypot(b.x - a.x, b.y - a.y);
    cap = std::min(cap, (growth - 1.0) / 4.5 * len);
    std::vector<double> cut(1, 0.0);
    for (double y : m->top) {
        if (!std::isfinite(y) || std::fabs(b.y - a.y) < 1e-12 * len) continue;
        const double s = (y - a.y) / (b.y - a.y);
        if (s > 1e-9 && s < 1 - 1e-9) cut.push_back(s * len);
    }
    cut.push_back(len);
    std::sort(cut.begin(), cut.end());
    for (std::size_t i = 0; i + 1 < cut.size(); ++i) {
        const std::vector<double> g = grade(cut[i + 1] - cut[i], h, h, growth, cap);
        for (std::size_t j = 0; j + 1 < g.size(); ++j) {
            const double s = (cut[i] + g[j]) / len, e = (cut[i] + g[j + 1]) / len;
            add(m, Pt{ a.x + (b.x - a.x) * s, a.y + (b.y - a.y) * s },
                Pt{ a.x + (b.x - a.x) * e, a.y + (b.y - a.y) * e }, conductor, sheet);
            m->panels.back().square = s + e < 1.0 ? squareRatio(s, e, pa) : squareRatio(1 - e, 1 - s, pb);
        }
    }
}

double gapBetween(const XsConductor &a, const XsConductor &b)
{
    const double wa = std::max(a.width_m, topWidth(a)) / 2, wb = std::max(b.width_m, topWidth(b)) / 2;
    if (a.round && b.round)
        return std::hypot(a.x_m - b.x_m, a.y_m + a.width_m / 2 - b.y_m - b.width_m / 2) - (a.width_m + b.width_m) / 2;
    const double dx = std::fabs(a.x_m - b.x_m) - wa - wb;
    const double dy = std::max(b.y_m - topOf(a), a.y_m - topOf(b));
    return dx > 0.0 && dy > 0.0 ? std::hypot(dx, dy) : std::max(dx, dy);
}

double stackTop(const XsInput &in)
{
    double y = 0.0;
    for (const XsLayer &l : in.layers) y += l.thickness_m;
    return y;
}

Mesh build(const XsInput &in)
{
    Mesh m;
    m.all = in.conductors;
    double size = 0.0, right = 0.0, left = 0.0;
    for (const XsConductor &c : in.conductors) {
        const double w = std::max(c.width_m, topWidth(c)) / 2;
        right = std::max(right, c.x_m + w);
        left = std::min(left, c.x_m - w);
        size = std::max(size, topOf(c));
    }
    size = std::max(size, stackTop(in));
    const double span = right - left, mid = 0.5 * (left + right);
    if (in.topPlane) {
        XsConductor c;
        c.x_m = mid;
        c.y_m = stackTop(in);
        c.width_m = span + 24.0 * c.y_m;
        c.net = 0;
        m.all.push_back(c);
    }
    double y = 0.0;
    if (!in.bottomPlane) {
        m.er.push_back(1.0);
        m.tanD.push_back(0.0);
        m.top.push_back(0.0);
    }
    for (const XsLayer &l : in.layers) {
        m.er.push_back(l.er);
        m.tanD.push_back(l.tanD);
        m.top.push_back(y += l.thickness_m);
    }
    m.er.push_back(1.0);
    m.tanD.push_back(0.0);
    m.top.push_back(std::numeric_limits<double>::infinity());

    const double q = in.quality, growth = 1.0 + 0.45 / q;
    std::vector<double> fine(m.all.size());           // 縁の刻み
    for (std::size_t i = 0; i < m.all.size(); ++i) {
        const XsConductor &c = m.all[i];
        double gap = in.bottomPlane && c.y_m > 0.0 ? c.y_m : 1e300;
        for (std::size_t j = 0; j < m.all.size(); ++j)
            if (j != i) gap = std::min(gap, gapBetween(c, m.all[j]));
        if (c.round) {
            const double r = c.width_m / 2, yc = c.y_m + r;
            const int n = int(std::ceil(q * std::max(64.0, std::min(3.0 * kPi * r / gap, 600.0))));
            const double R = r / std::sqrt(std::cos(kPi / n));       // 多角形の内接と外接の間
            std::vector<double> angle;
            for (int k = 0; k <= n; ++k) angle.push_back(2.0 * kPi * k / n);
            for (double t : m.top)                    // 層の境で切る
                if (std::isfinite(t) && std::fabs(t - yc) < r * (1 - 1e-9)) {
                    const double s = std::asin((t - yc) / r);
                    angle.push_back(s < 0 ? s + 2.0 * kPi : s);
                    angle.push_back(kPi - s);
                }
            std::sort(angle.begin(), angle.end());
            for (std::size_t k = 0; k + 1 < angle.size(); ++k)
                if (angle[k + 1] - angle[k] > 1e-6 / n)              // 時計回り = 左が外
                    add(&m, Pt{ c.x_m + R * std::cos(angle[k + 1]), yc + R * std::sin(angle[k + 1]) },
                        Pt{ c.x_m + R * std::cos(angle[k]), yc + R * std::sin(angle[k]) }, int(i), false);
            fine[i] = 2.0 * kPi * r / n;
            continue;
        }
        const double cap = gap / 1.5 / q;
        const double b = c.width_m / 2, t = topWidth(c) / 2, y1 = c.y_m + c.thickness_m;
        const double h = fine[i] = std::min({ c.width_m / 300.0, gap / 12.0,
                                              c.thickness_m > 0.0 ? c.thickness_m / 8.0 : 1e300 }) / q;
        const Pt bl{ c.x_m - b, c.y_m }, br{ c.x_m + b, c.y_m }, tr{ c.x_m + t, y1 }, tl{ c.x_m - t, y1 };
        if (c.thickness_m > 0.0) {
            const double low = std::atan2(c.thickness_m, b - t), up = kPi - low;   // 導体の内側の角度
            const double pl = kPi / (2 * kPi - low) - 1, pu = kPi / (2 * kPi - up) - 1;
            edge(&m, tl, tr, int(i), false, h, growth, cap, pu, pu);
            edge(&m, tr, br, int(i), false, h, growth, cap, pu, pl);
            edge(&m, br, bl, int(i), false, h, growth, cap, pl, pl);
            edge(&m, bl, tl, int(i), false, h, growth, cap, pl, pu);
        } else {
            edge(&m, bl, br, int(i), true, h, growth, cap);
        }
    }
    // 誘電体の境。導体が覆う所は除く
    const double reach = 60.0 * std::max(size, span);
    for (std::size_t k = 0; k + 1 < m.er.size(); ++k) {
        const double at = m.top[k];
        if (m.er[k] == m.er[k + 1] && m.tanD[k] == m.tanD[k + 1]) continue;
        struct Hole { double a, b, h; };
        std::vector<Hole> holes;
        for (std::size_t i = 0; i < m.all.size(); ++i) {
            const double w = halfWidth(m.all[i], at);
            if (w > 0.0) holes.push_back(Hole{ m.all[i].x_m - w, m.all[i].x_m + w, fine[i] });
        }
        std::sort(holes.begin(), holes.end(), [](const Hole &a, const Hole &b) { return a.a < b.a; });
        double nearest = 1e300;                          // 境に埋もれて近い導体までの距離
        for (const XsConductor &c : m.all) {
            const double d = std::max(c.y_m - at, at - topOf(c));
            if (d > 0.0) nearest = std::min(nearest, d);
        }
        if (in.bottomPlane && at > 0.0) nearest = std::min(nearest, at);
        const double rough = std::min(nearest, size) / 2.0 / q;
        double from = mid - reach, hs = reach / 10;
        const auto run = [&](double a, double b, double h0, double h1, double cap) {
            if (b - a < 1e-9 * size) return;
            const std::vector<double> g = grade(b - a, h0, h1, growth, cap);
            for (std::size_t j = 0; j + 1 < g.size(); ++j) add(&m, Pt{ a + g[j], at }, Pt{ a + g[j + 1], at }, -1, false);
        };
        if (holes.empty()) {                          // 境の上に導体が無い: 導体の範囲は等間隔
            const double x0 = mid - span / 2 - 2 * size, x1 = mid + span / 2 + 2 * size;
            run(from, x0, hs, rough, reach);
            run(x0, x1, rough, rough, rough);
            run(x1, mid + reach, rough, hs, reach);
            continue;
        }
        for (const Hole &o : holes) {
            run(from, o.a, hs, o.h, from < mid - reach / 2 ? reach : std::max(rough, (o.a - from) / 8));
            from = std::max(from, o.b);
            hs = o.h;
        }
        run(from, mid + reach, hs, reach / 10, reach);
    }
    return m;
}

// 一様な電荷 1 の線分が点 p につくる −∫ln r と ∫(p − s)/r²
void influence(const Panel &s, Pt p, double *phi, Pt *field)
{
    const double tx = (s.b.x - s.a.x) / s.len, ty = (s.b.y - s.a.y) / s.len;
    const double u = (p.x - s.a.x) * tx + (p.y - s.a.y) * ty;
    double v = (p.x - s.a.x) * s.n.x + (p.y - s.a.y) * s.n.y;
    if (std::fabs(v) < 1e-12 * s.len) v = 0.0;
    const double x0 = -u, x1 = s.len - u;
    const double r0 = x0 * x0 + v * v, r1 = x1 * x1 + v * v;
    const double l0 = r0 > 0.0 ? std::log(r0) : 0.0, l1 = r1 > 0.0 ? std::log(r1) : 0.0;
    const double ang = v != 0.0 ? std::atan2(x1, std::fabs(v)) - std::atan2(x0, std::fabs(v)) : 0.0;
    *phi = -(0.5 * (x1 * l1 - x0 * l0) - s.len + std::fabs(v) * ang);
    const double et = -0.5 * (l1 - l0), en = v > 0.0 ? ang : -ang;
    *field = Pt{ et * tx + en * s.n.x, et * ty + en * s.n.y };
}

typedef std::vector<double> Dense;                    // n × n、行優先

struct Kernels { std::size_t n; Dense phi, field; };  // 電位と法線電界 (σ/ε0 = 1 あたり)

Kernels kernels(const Mesh &m, bool image)
{
    Kernels k;
    const std::size_t n = k.n = m.panels.size();
    k.phi.resize(n * n);
    k.field.resize(n * n);
    for (std::size_t i = 0; i < n; ++i) {
        const Panel &p = m.panels[i];
        for (std::size_t j = 0; j < n; ++j) {
            double f;
            Pt e;
            influence(m.panels[j], p.mid, &f, &e);
            if (image) {                              // 地板の鏡像: 観測点を裏返して引く
                double g;
                Pt h;
                influence(m.panels[j], Pt{ p.mid.x, -p.mid.y }, &g, &h);
                f -= g;
                e.x -= h.x;
                e.y += h.y;
            }
            k.phi[i * n + j] = f / (2.0 * kPi);
            k.field[i * n + j] = (e.x * p.n.x + e.y * p.n.y) / (2.0 * kPi);
        }
    }
    return k;
}

bool solve(std::vector<double> a, std::size_t n, std::vector<std::vector<double>> *rhs)
{
    std::vector<std::vector<double>> &b = *rhs;
    for (std::size_t i = 0; i < n; ++i) {
        std::size_t best = i;
        for (std::size_t r = i + 1; r < n; ++r)
            if (std::fabs(a[r * n + i]) > std::fabs(a[best * n + i])) best = r;
        if (!(std::fabs(a[best * n + i]) > 0.0)) return false;
        if (best != i) {
            for (std::size_t c = 0; c < n; ++c) std::swap(a[i * n + c], a[best * n + c]);
            for (std::vector<double> &x : b) std::swap(x[i], x[best]);
        }
        const double *pi = &a[i * n];
        for (std::size_t r = i + 1; r < n; ++r) {
            double *pr = &a[r * n];
            const double w = pr[i] / pi[i];
            if (w == 0.0) continue;
            for (std::size_t c = i + 1; c < n; ++c) pr[c] -= w * pi[c];
            for (std::vector<double> &x : b) x[r] -= w * x[i];
        }
    }
    for (std::vector<double> &x : b)
        for (std::size_t i = n; i-- > 0;) {
            double s = x[i];
            for (std::size_t c = i + 1; c < n; ++c) s -= a[i * n + c] * x[c];
            x[i] = s / a[i * n + i];
        }
    return true;
}

// 層の誘電率 er での、各信号線を 1 V にしたときの電荷 σ/ε0 と容量行列 [F/m]
bool charges(const Mesh &m, const Kernels &k, bool plane, int nets, const std::vector<double> &er,
             XsMatrix *cap, std::vector<std::vector<double>> *sigma)
{
    std::vector<std::size_t> use;                     // 誘電率が同じ境は未知数から外す
    for (std::size_t i = 0; i < k.n; ++i)
        if (m.panels[i].conductor >= 0 || er[std::size_t(m.panels[i].outer)] != er[std::size_t(m.panels[i].inner)])
            use.push_back(i);
    const std::size_t extra = plane ? 0 : 1, n = use.size() + extra;
    std::vector<double> a(n * n, 0.0);
    std::vector<std::vector<double>> x(std::size_t(nets), std::vector<double>(n, 0.0));
    for (std::size_t i = 0; i < use.size(); ++i) {
        const Panel &p = m.panels[use[i]];
        for (std::size_t j = 0; j < use.size(); ++j)
            a[i * n + j] = p.conductor >= 0 ? k.phi[use[i] * k.n + use[j]]
                : (er[std::size_t(p.outer)] - er[std::size_t(p.inner)]) * k.field[use[i] * k.n + use[j]];
        if (p.conductor < 0) a[i * n + i] += 0.5 * (er[std::size_t(p.outer)] + er[std::size_t(p.inner)]);
        else {
            if (extra) a[i * n + n - 1] = 1.0;        // 無限遠の電位
            const int net = m.all[std::size_t(p.conductor)].net;
            if (net > 0) x[std::size_t(net) - 1][i] = 1.0;
        }
        if (extra) a[(n - 1) * n + i] = p.len;        // 電荷の合計は 0
    }
    if (!solve(a, n, &x)) return false;
    cap->assign(std::size_t(nets), std::vector<double>(std::size_t(nets), 0.0));
    sigma->assign(std::size_t(nets), std::vector<double>(k.n, 0.0));
    for (std::size_t v = 0; v < std::size_t(nets); ++v) {
        for (std::size_t j = 0; j < use.size(); ++j) (*sigma)[v][use[j]] = x[v][j];
        for (std::size_t j = 0; j < use.size(); ++j) {
            const Panel &p = m.panels[use[j]];
            if (p.conductor < 0) continue;
            const int net = m.all[std::size_t(p.conductor)].net;
            if (net < 1) continue;
            const double eo = er[std::size_t(p.outer)], ei = er[std::size_t(p.inner)];
            double d = eo * x[v][j];
            if (p.sheet) {                            // 両面の電束の差
                double e = 0.0;
                for (std::size_t i = 0; i < use.size(); ++i) e += k.field[use[j] * k.n + use[i]] * x[v][i];
                d = 0.5 * (eo + ei) * x[v][j] + (eo - ei) * e;
            }
            (*cap)[std::size_t(net) - 1][v] += kE0 * d * p.len;
        }
    }
    return true;
}

XsMatrix inverse(const XsMatrix &a)
{
    const std::size_t n = a.size();
    std::vector<double> d(n * n);
    std::vector<std::vector<double>> b(n, std::vector<double>(n, 0.0));
    for (std::size_t i = 0; i < n; ++i) {
        b[i][i] = 1.0;
        for (std::size_t j = 0; j < n; ++j) d[i * n + j] = a[i][j];
    }
    solve(d, n, &b);
    XsMatrix out(n, std::vector<double>(n));
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = 0; j < n; ++j) out[i][j] = b[j][i];
    return out;
}

// ── 小さな複素行列 (行優先) ────────────────────────────────────────────────
typedef std::vector<C> Cm;

Cm mul(const Cm &a, const Cm &b, std::size_t n)
{
    Cm c(n * n, C(0.0));
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t k = 0; k < n; ++k)
            for (std::size_t j = 0; j < n; ++j) c[i * n + j] += a[i * n + k] * b[k * n + j];
    return c;
}

Cm divide(Cm a, Cm b, std::size_t n, std::size_t cols)  // a⁻¹ b
{
    for (std::size_t i = 0; i < n; ++i) {
        std::size_t best = i;
        for (std::size_t r = i + 1; r < n; ++r)
            if (std::abs(a[r * n + i]) > std::abs(a[best * n + i])) best = r;
        for (std::size_t c = 0; c < n; ++c) std::swap(a[i * n + c], a[best * n + c]);
        for (std::size_t c = 0; c < cols; ++c) std::swap(b[i * cols + c], b[best * cols + c]);
        for (std::size_t r = 0; r < n; ++r) {
            if (r == i) continue;
            const C w = a[r * n + i] / a[i * n + i];
            for (std::size_t c = i; c < n; ++c) a[r * n + c] -= w * a[i * n + c];
            for (std::size_t c = 0; c < cols; ++c) b[r * cols + c] -= w * b[i * cols + c];
        }
    }
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t c = 0; c < cols; ++c) b[i * cols + c] /= a[i * n + i];
    return b;
}

// 導体の内部インピーダンス。低い周波数では直流抵抗、高い周波数では (1 + j)a に移る
C internal(const XsResult &r, double f, std::size_t i, std::size_t j)
{
    if (r.rSkin.empty()) return 0.0;
    const double a = r.rSkin[i][j] * std::sqrt(f), d = r.rDc[i][j];
    return a * d > 0.0 ? std::sqrt(C(d * d, 2.0 * a * a)) : d + C(a, a);
}

void perLength(const XsResult &r, double f, Cm *z, Cm *y)
{
    const std::size_t n = std::size_t(r.nets);
    const double w = 2.0 * kPi * f;
    z->assign(n * n, C(0.0));
    y->assign(n * n, C(0.0));
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = 0; j < n; ++j) {
            (*z)[i * n + j] = C(0.0, w * r.L[i][j]) + internal(r, f, i, j);
            (*y)[i * n + j] = C(w * r.lossC[i][j], w * r.C[i][j]);
        }
}

Cm inverseRoot(const Cm &a, std::size_t n)            // a^(−1/2)、Denman–Beavers の反復
{
    Cm y = a, z(n * n, C(0.0)), one(n * n, C(0.0));
    for (std::size_t i = 0; i < n; ++i) z[i * n + i] = one[i * n + i] = 1.0;
    for (int it = 0; it < 60; ++it) {
        const Cm yi = divide(y, one, n, n), zi = divide(z, one, n, n);
        double move = 0.0, big = 0.0;
        for (std::size_t i = 0; i < n * n; ++i) {
            const C ny = 0.5 * (y[i] + zi[i]), nz = 0.5 * (z[i] + yi[i]);
            move = std::max(move, std::abs(ny - y[i]));
            big = std::max(big, std::abs(ny));
            y[i] = ny;
            z[i] = nz;
        }
        if (move < 1e-14 * big) break;
    }
    return z;
}
} // namespace

XsIssue checkCrossSection(const XsInput &in)
{
    const double top = stackTop(in);
    for (const XsLayer &l : in.layers)
        if (!(l.thickness_m > 0.0) || !(l.er >= 1.0) || !(l.tanD >= 0.0 && l.tanD < 1.0)) return XsIssue::BadLayer;
    if (in.topPlane && !(top > 0.0)) return XsIssue::BadLayer;
    std::vector<bool> seen(1, in.bottomPlane || in.topPlane);
    for (std::size_t i = 0; i < in.conductors.size(); ++i) {
        const XsConductor &c = in.conductors[i];
        if (!(c.width_m > 0.0) || !(c.thickness_m >= 0.0) || !(c.topWidth_m >= 0.0) || c.net < 0 || c.net > 16
            || !std::isfinite(c.x_m) || !(c.y_m >= 0.0 || !in.bottomPlane)) return XsIssue::BadConductor;
        // 地板に触れてよいのは基準の導体だけ
        const double tol = 1e-6 * c.width_m;
        if (c.net > 0 && ((in.bottomPlane && c.y_m < tol) || (in.topPlane && topOf(c) > top - tol))) return XsIssue::Overlap;
        if (in.topPlane && topOf(c) > top + tol) return XsIssue::Overlap;
        if (in.bottomPlane && c.net == 0 && c.y_m < tol) return XsIssue::Overlap;
        for (std::size_t j = 0; j < i; ++j)
            if (!(gapBetween(c, in.conductors[j]) > tol)) return XsIssue::Overlap;
        if (std::size_t(c.net) >= seen.size()) seen.resize(std::size_t(c.net) + 1, false);
        seen[std::size_t(c.net)] = true;
    }
    if (!seen[0]) return XsIssue::NoReference;
    if (seen.size() < 2) return XsIssue::NoSignal;
    for (bool s : seen)
        if (!s) return XsIssue::NoSignal;             // 番号の抜け
    return XsIssue::None;
}

XsResult solveCrossSection(const XsInput &in)
{
    XsResult r;
    if ((r.issue = checkCrossSection(in)) != XsIssue::None) return r;
    for (const XsConductor &c : in.conductors) r.nets = std::max(r.nets, c.net);
    const Mesh m = build(in);
    r.panels = int(m.panels.size());
    if (m.panels.size() > 3000) {
        r.issue = XsIssue::TooLarge;
        return r;
    }
    const Kernels k = kernels(m, in.bottomPlane);
    std::vector<std::vector<double>> s, s0;
    const std::vector<double> vacuum(m.er.size(), 1.0);
    if (!charges(m, k, in.bottomPlane, r.nets, m.er, &r.C, &s) || !charges(m, k, in.bottomPlane, r.nets, vacuum, &r.C0, &s0)) {
        r.issue = XsIssue::BadConductor;
        return r;
    }
    const std::size_t n = std::size_t(r.nets);
    const auto symmetric = [&](XsMatrix *a) {
        double worst = 0.0;
        for (std::size_t i = 0; i < n; ++i)
            for (std::size_t j = 0; j < i; ++j) {
                worst = std::max(worst, std::fabs((*a)[i][j] - (*a)[j][i]) / (*a)[i][i]);
                (*a)[i][j] = (*a)[j][i] = 0.5 * ((*a)[i][j] + (*a)[j][i]);
            }
        return worst;
    };
    r.asymmetry = std::max(symmetric(&r.C), symmetric(&r.C0));
    const XsMatrix inv = inverse(r.C0);
    r.L = inv;
    for (std::vector<double> &row : r.L)
        for (double &v : row) v *= kM0 * kE0;

    // C(ε(1 − j tanδ)) の虚部 = 損失正接の向きの微分
    r.lossC.assign(n, std::vector<double>(n, 0.0));
    if (std::any_of(m.tanD.begin(), m.tanD.end(), [](double t) { return t > 0.0; })) {
        XsMatrix side[2];
        const double h = 1e-2;
        for (int d = 0; d < 2; ++d) {
            std::vector<double> er = m.er;
            for (std::size_t i = 0; i < er.size(); ++i) er[i] *= 1.0 + (d ? h : -h) * m.tanD[i];
            charges(m, k, in.bottomPlane, r.nets, er, &side[d], &s);
            symmetric(&side[d]);
        }
        for (std::size_t i = 0; i < n; ++i)
            for (std::size_t j = 0; j < n; ++j) r.lossC[i][j] = (side[1][i][j] - side[0][i][j]) / (2.0 * h);
    }

    // 表皮効果: 誘電体の無い断面の電荷と表面電流は同じ形
    if (!(in.sigma_Spm > 0.0)) return r;
    std::vector<double> siemens(n + 1, 0.0);          // 直流のコンダクタンス。先頭は基準
    for (const XsConductor &c : in.conductors) {
        if (!c.round && !(c.thickness_m > 0.0)) return r;
        siemens[std::size_t(c.net)] += in.sigma_Spm
            * (c.round ? kPi * c.width_m * c.width_m / 4 : 0.5 * (c.width_m + topWidth(c)) * c.thickness_m);
    }
    r.rDc.assign(n, std::vector<double>(n, in.bottomPlane || in.topPlane ? 0.0 : 1.0 / siemens[0]));
    for (std::size_t i = 0; i < n; ++i) r.rDc[i][i] += 1.0 / siemens[i + 1];
    const double rs = std::sqrt(kPi * kM0 / in.sigma_Spm);   // Rs / √f
    std::vector<std::vector<double>> cur(n, std::vector<double>(k.n, 0.0));   // 各線に 1 A
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t v = 0; v < n; ++v)
            for (std::size_t j = 0; j < k.n; ++j) cur[i][j] += kE0 * s0[v][j] * inv[v][i];
    r.rSkin.assign(n, std::vector<double>(n, 0.0));
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = 0; j < n; ++j) {
            double sum = 0.0;
            for (std::size_t p = 0; p < k.n; ++p)
                if (m.panels[p].conductor >= 0) sum += cur[i][p] * cur[j][p] * m.panels[p].len * m.panels[p].square;
            r.rSkin[i][j] = rs * sum;
        }
    if (in.bottomPlane) {                             // 地板に返る電流
        double x0 = 1e300, x1 = -1e300, low = 1e300;
        for (const XsConductor &c : in.conductors) {
            x0 = std::min(x0, c.x_m - c.width_m / 2);
            x1 = std::max(x1, c.x_m + c.width_m / 2);
            low = std::min(low, c.y_m);
        }
        const double reach = 200.0 * std::max(low, stackTop(in)) + (x1 - x0), h = low / 8.0;
        std::vector<double> x;
        for (double v : grade(reach, reach / 10, h, 1.2, reach)) x.push_back(x0 - reach + v);
        const int inner = int(std::ceil((x1 - x0) / h));
        for (int i = 1; i <= inner; ++i) x.push_back(x0 + (x1 - x0) * i / inner);
        for (double v : grade(reach, h, reach / 10, 1.2, reach)) if (v > 0.0) x.push_back(x1 + v);
        std::vector<double> kx(n);
        for (std::size_t a = 0; a + 1 < x.size(); ++a) {
            std::fill(kx.begin(), kx.end(), 0.0);
            for (std::size_t p = 0; p < k.n; ++p) {
                if (m.panels[p].conductor < 0) continue;
                double f;
                Pt e;
                influence(m.panels[p], Pt{ 0.5 * (x[a] + x[a + 1]), 0.0 }, &f, &e);
                for (std::size_t i = 0; i < n; ++i) kx[i] += e.y / kPi * cur[i][p];
            }
            for (std::size_t i = 0; i < n; ++i)
                for (std::size_t j = 0; j < n; ++j) r.rSkin[i][j] += rs * kx[i] * kx[j] * (x[a + 1] - x[a]);
        }
    }
    return r;
}

double xsResistance(const XsResult &r, double freq_Hz, std::size_t i, std::size_t j)
{
    return internal(r, freq_Hz, i, j).real();
}

XsComplex xsImpedance(const XsResult &r, double freq_Hz)
{
    if (!r.valid() || !(freq_Hz > 0.0)) return XsComplex();
    const std::size_t n = std::size_t(r.nets);
    Cm z, y;
    perLength(r, freq_Hz, &z, &y);
    Cm a = mul(z, y, n);                              // 固有値は負の実数の近く。−1 倍してから根をとる
    const double scale = std::abs(a[0]);
    for (C &v : a) v /= -scale;
    a = mul(inverseRoot(a, n), z, n);
    for (C &v : a) v *= C(0.0, -1.0 / std::sqrt(scale));
    return a;
}

std::vector<XsMode> xsModes(const XsResult &r, double freq_Hz)
{
    std::vector<XsMode> out;
    if (!r.valid() || !(freq_Hz > 0.0)) return out;
    const std::size_t n = std::size_t(r.nets);
    Cm z, y, g(n * n, C(0.0));
    perLength(r, freq_Hz, &z, &y);
    // Z = G Gᵀ と分けると GᵀYG は複素対称で、固有値は ZY と同じ
    for (std::size_t j = 0; j < n; ++j)
        for (std::size_t i = j; i < n; ++i) {
            C s = z[i * n + j];
            for (std::size_t k = 0; k < j; ++k) s -= g[i * n + k] * g[j * n + k];
            g[i * n + j] = i == j ? std::sqrt(s) : s / g[j * n + j];
        }
    Cm gt(n * n);
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = 0; j < n; ++j) gt[i * n + j] = g[j * n + i];
    Cm a = mul(mul(gt, y, n), g, n), v = g;
    for (int sweep = 0; sweep < 40; ++sweep) {        // 複素の Jacobi 法
        double off = 0.0, diag = 0.0;
        for (std::size_t i = 0; i < n; ++i)
            for (std::size_t j = 0; j < n; ++j) (i == j ? diag : off) += std::norm(a[i * n + j]);
        if (off <= 1e-30 * diag) break;
        for (std::size_t p = 0; p < n; ++p)
            for (std::size_t q = p + 1; q < n; ++q) {
                if (std::abs(a[p * n + q]) == 0.0) continue;
                const C tau = (a[q * n + q] - a[p * n + p]) / (2.0 * a[p * n + q]);
                const C root = std::sqrt(1.0 + tau * tau);
                const C t = 1.0 / (std::abs(tau + root) > std::abs(tau - root) ? tau + root : tau - root);
                const C c = 1.0 / std::sqrt(1.0 + t * t), s = t * c;
                for (std::size_t k = 0; k < n; ++k) {
                    const C x = a[k * n + p], w = a[k * n + q];
                    a[k * n + p] = c * x - s * w;
                    a[k * n + q] = s * x + c * w;
                    const C vp = v[k * n + p], vq = v[k * n + q];
                    v[k * n + p] = c * vp - s * vq;
                    v[k * n + q] = s * vp + c * vq;
                }
                for (std::size_t k = 0; k < n; ++k) {
                    const C x = a[p * n + k], w = a[q * n + k];
                    a[p * n + k] = c * x - s * w;
                    a[q * n + k] = s * x + c * w;
                }
            }
    }
    for (std::size_t m = 0; m < n; ++m) {
        XsMode mode;
        mode.gamma = std::sqrt(a[m * n + m]);
        if (mode.gamma.imag() < 0.0) mode.gamma = -mode.gamma;
        C big = 0.0;
        for (std::size_t k = 0; k < n; ++k)
            if (std::abs(v[k * n + m]) > std::abs(big) * (1.0 + 1e-6)) big = v[k * n + m];
        for (std::size_t k = 0; k < n; ++k) mode.voltage.push_back((v[k * n + m] / big).real());
        const auto first = std::find_if(mode.voltage.begin(), mode.voltage.end(), [](double x) { return std::fabs(x) > 1e-3; });
        if (*first < 0.0)
            for (double &x : mode.voltage) x = -x;
        out.push_back(mode);
    }
    std::sort(out.begin(), out.end(), [](const XsMode &u, const XsMode &w) { return u.gamma.imag() > w.gamma.imag(); });
    return out;
}

XsComplex xsSParameters(const XsResult &r, double freq_Hz, double length_m, double z0_ohm)
{
    if (!r.valid() || !(freq_Hz > 0.0) || !(length_m >= 0.0) || !(z0_ohm > 0.0)) return XsComplex();
    const std::size_t n = std::size_t(r.nets), m = 2 * n;
    Cm z, y;
    perLength(r, freq_Hz, &z, &y);
    // 縦続行列 exp([[0, Z/z0], [Y z0, 0]] ℓ) (電流は z0 を掛けて電圧にそろえる)
    Cm a(m * m, C(0.0)), sum(m * m, C(0.0));
    double big = 0.0;
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = 0; j < n; ++j) {
            a[i * m + n + j] = z[i * n + j] * length_m / z0_ohm;
            a[(n + i) * m + j] = y[i * n + j] * length_m * z0_ohm;
            big = std::max({ big, std::abs(a[i * m + n + j]), std::abs(a[(n + i) * m + j]) });
        }
    int halves = 0;
    while (big * double(n) > 0.25) { big /= 2; ++halves; }
    for (C &v : a) v /= std::ldexp(1.0, halves);
    Cm term(m * m, C(0.0));
    for (std::size_t i = 0; i < m; ++i) term[i * m + i] = sum[i * m + i] = 1.0;
    for (int k = 1; k <= 14; ++k) {
        term = mul(term, a, m);
        for (std::size_t i = 0; i < m * m; ++i) sum[i] += term[i] /= double(k);
    }
    for (int k = 0; k < halves; ++k) sum = mul(sum, sum, m);
    // V1 = A V2 − B I2、I1 = C V2 − D I2 に V = a + b、I = a − b を入れて b について解く
    Cm left(m * m, C(0.0)), right(m * m, C(0.0));
    for (std::size_t i = 0; i < n; ++i) {
        left[i * m + i] = 1.0;
        left[(n + i) * m + i] = -1.0;
        right[i * m + i] = right[(n + i) * m + i] = -1.0;
        for (std::size_t j = 0; j < n; ++j) {
            const C A = sum[i * m + j], B = sum[i * m + n + j], Cc = sum[(n + i) * m + j], D = sum[(n + i) * m + n + j];
            left[i * m + n + j] = -(A + B);
            left[(n + i) * m + n + j] = -(Cc + D);
            right[i * m + n + j] = A - B;
            right[(n + i) * m + n + j] = Cc - D;
        }
    }
    return divide(left, right, m, m);
}

} // namespace em
} // namespace ofd
