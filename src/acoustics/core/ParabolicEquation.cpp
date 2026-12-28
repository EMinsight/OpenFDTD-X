// ParabolicEquation.cpp — ParabolicEquation.h の実装
#include "ParabolicEquation.h"

#include <algorithm>
#include <cmath>

namespace ofd {
namespace acoustics {
namespace pe {

namespace {
typedef std::complex<double> Cplx;
const double kPi = 3.14159265358979323846;

// 昇順の折れ線。端の外は端の値
double line(const std::vector<std::pair<double, double>> &p, double x)
{
    if (x <= p.front().first) return p.front().second;
    if (x >= p.back().first) return p.back().second;
    const auto it = std::upper_bound(p.begin(), p.end(), x,
        [](double v, const std::pair<double, double> &q) { return v < q.first; });
    const auto a = it - 1;
    return a->second + (it->second - a->second) * (x - a->first) / (it->first - a->first);
}

struct Medium {
    double k0 = 0, omega = 0, waterLoss = 0;          // waterLoss: Im k [1/m]
    double sponge0 = 0, sponge1 = 0;
    const Input *in = nullptr;
    std::vector<std::pair<double, double>> speed;     // いま解いている距離の断面

    Cplx water(double z) const { return Cplx(omega / line(speed, z), waterLoss); }
    Cplx seabed(double z) const
    {
        double a = in->bottomAttenuation;             // 吸収層: 下へ行くほど強く
        if (z > sponge0) {
            const double t = (z - sponge0) / (sponge1 - sponge0);
            a += 3.0 * t * t;
        }
        return omega / in->bottomSpeed * Cplx(1.0, a / (40.0 * kPi * 0.43429448190325182765));
    }
};

// 1 区間ぶんの行列。X = M⁻¹A で、右辺は M + num A、左辺は M + den A。どちらも対称な
// 三重対角で、off[e] は節点 e−1 と e の間 (要素 e)。質量行列は有限要素と集中質量の平均
// (1/12, 10/12, 1/12) — 一様な所の位相誤差が 4 次になる
struct Operator {
    std::vector<double> massDiag, massOff;
    std::vector<Cplx> diag, off;
    std::vector<double> flux;                         // ⟨1/(ρc)⟩ (段差で保つ量の重み)
    std::vector<std::vector<Cplx>> pivot, left;       // 項ごとの LU (左辺の副対角)
    std::size_t first = 0;                            // 海面より下のいちばん上の節点
    // 海面の下の 1 点は、海面までの半端な長さの要素に合わせて書き換える。元の値
    bool   cut = false;
    double keptMass = 0.0;
    Cplx keptDiag = 0.0;
};

void build(const Medium &m, double dz, int cells, double depth, Operator *op)
{
    const double rb = m.in->bottomDensity, k02 = m.k0 * m.k0;
    const std::size_t n = std::size_t(cells) - 1;     // 内部の節点。両端は圧力 0
    std::vector<double> rho(cells), inv(cells), flux(cells);
    std::vector<Cplx> kk(cells);                      // 要素の平均: ρ、1/ρ、k²/ρ、1/(ρc)
    for (int e = 0; e < cells; ++e) {
        const double z0 = e * dz, z1 = z0 + dz;
        const double w = std::min(1.0, std::max(0.0, (depth - z0) / dz));   // 水の割合
        rho[e] = w + (1.0 - w) * rb;
        inv[e] = w + (1.0 - w) / rb;
        kk[e] = 0.0;
        flux[e] = 0.0;
        if (w > 0.0) {
            const Cplx k = m.water(z0 + 0.5 * w * dz);
            kk[e] += w * k * k;
            flux[e] += w * k.real();
        }
        if (w < 1.0) {
            const Cplx k = m.seabed(z1 - 0.5 * (1.0 - w) * dz);
            kk[e] += (1.0 - w) / rb * k * k;
            flux[e] += (1.0 - w) / rb * k.real();
        }
        // 要素の行列は、両端の流れを (1 − (k² − kr²) dz²/12) 倍に小さく見積もる。kr² の分は
        // 全要素に共通なので、要素ごとに違う k² の分だけ戻すと、海底との境でも精度が落ちない
        const double fix = 1.0 + ((kk[e] / inv[e]).real() - k02) * dz * dz / 12.0;
        rho[e] /= fix;
        inv[e] *= fix;
        kk[e] *= fix;
    }
    op->massDiag.resize(n);
    op->diag.resize(n);
    op->flux.resize(n);
    op->massOff.resize(cells);
    op->off.resize(cells);
    const double g = 1.0 / (k02 * dz * dz);
    for (int e = 0; e < cells; ++e) {
        op->massOff[e] = inv[e] / 12.0;
        op->off[e] = g / rho[e] + (kk[e] / k02 - inv[e]) / 12.0;
    }
    for (std::size_t i = 0; i < n; ++i) {
        op->massDiag[i] = 5.0 / 12.0 * (inv[i] + inv[i + 1]);
        op->diag[i] = 5.0 / 12.0 * (kk[i] + kk[i + 1]) / k02 - op->massDiag[i]
                    - g / rho[i] - g / rho[i + 1];
        op->flux[i] = 0.5 * (flux[i] + flux[i + 1]);
    }
}

// 海面 (圧力 0) を深さ top に置く。海面は水の中 (海底より十分上) にあるものとする
void placeSurface(const Medium &m, double dz, double top, Operator *op)
{
    std::size_t e = std::size_t(top / dz);
    double h = double(e + 1) * dz - top;              // 海面から、すぐ下の節点まで
    if (h < 0.1 * dz) { ++e; h += dz; }               // 近すぎる節点は飛ばす
    const Cplx k = m.water(top + 0.5 * h);
    const double k02 = m.k0 * m.k0, part = h / dz, g = 1.0 / (k02 * dz * dz);
    const double fix = 1.0 + ((k * k).real() - k02) * h * h / 12.0;
    op->first = e;
    op->cut = true;
    op->keptMass = op->massDiag[e];
    op->keptDiag = op->diag[e];
    // 節点の上半分だけ、長さ dz の要素から長さ h の要素に入れ替える
    const Cplx k0 = m.water((double(e) + 0.5) * dz);
    const double fix0 = 1.0 + ((k0 * k0).real() - k02) * dz * dz / 12.0;
    const double mass = 5.0 / 12.0 * (part * fix - fix0);
    op->massDiag[e] += mass;
    op->diag[e] += 5.0 / 12.0 * (part * fix * k * k - fix0 * k0 * k0) / k02 - mass - g * (fix / part - fix0);
}

void removeSurface(Operator *op)
{
    if (!op->cut) return;
    op->cut = false;
    op->massDiag[op->first] = op->keptMass;
    op->diag[op->first] = op->keptDiag;
    op->first = 0;
}

// 複素数の積。std::complex の * は無限大の検査が入り、内側のループでは遅い
inline Cplx mul(const Cplx &x, const Cplx &y)
{
    return Cplx(x.real() * y.real() - x.imag() * y.imag(), x.real() * y.imag() + x.imag() * y.real());
}

void factor(const std::vector<Term> &a, Operator *op)
{
    const std::size_t n = op->diag.size();
    op->pivot.resize(a.size());
    op->left.resize(a.size());
    for (std::size_t j = 0; j < a.size(); ++j) {
        const Cplx b = a[j].den;
        std::vector<Cplx> &p = op->pivot[j], &l = op->left[j];
        p.resize(n);
        l.resize(n + 1);
        for (std::size_t e = 0; e <= n; ++e) l[e] = op->massOff[e] + mul(b, op->off[e]);
        const std::size_t top = op->first;
        p[top] = 1.0 / (op->massDiag[top] + b * op->diag[top]);
        for (std::size_t i = top + 1; i < n; ++i)
            p[i] = 1.0 / (op->massDiag[i] + b * op->diag[i] - l[i] * l[i] * p[i - 1]);
    }
}

void advance(const std::vector<Term> &a, const Operator &op, std::vector<Cplx> *field)
{
    std::vector<Cplx> &f = *field;
    const std::size_t n = f.size(), top = op.first;
    for (std::size_t j = 0; j < a.size(); ++j) {
        const Cplx num = a[j].num;
        const std::vector<Cplx> &p = op.pivot[j], &l = op.left[j];
        Cplx above = 0.0, y = 0.0;                    // 1 つ上の節点の、元の値と前進代入の値
        for (std::size_t i = top; i < n; ++i) {
            const Cplx here = f[i], next = i + 1 < n ? f[i + 1] : Cplx(0.0);
            const Cplx af = mul(op.off[i], above) + mul(op.diag[i], here) + mul(op.off[i + 1], next);
            const Cplx mf = op.massOff[i] * above + op.massDiag[i] * here + op.massOff[i + 1] * next;
            y = mul(mf + mul(num, af) - (i > top ? mul(l[i], y) : Cplx(0.0)), p[i]);
            f[i] = y;
            above = here;
        }
        for (std::size_t i = n - 1; i-- > top;) f[i] -= mul(mul(l[i + 1], p[i]), f[i + 1]);
    }
}

Medium medium(const Input &in)
{
    Medium m;
    m.in = &in;
    m.speed = in.speed;
    m.omega = 2.0 * kPi * in.freq_Hz;
    m.k0 = m.omega / line(in.speed, in.sourceDepth_m);
    if (in.thorp) m.waterLoss = thorpAttenuation_dBpkm(in.freq_Hz) / 1000.0 / 8.6858896380650365;
    return m;
}

// Thomson の初期場: 一様な水の中の点音源を、水平に進む成分だけの和で表す
std::vector<Cplx> starter(const Input &in, const Medium &m, double dz, int cells, double top)
{
    const double h = cells * dz, zs = in.sourceDepth_m - top;      // top: 音源の真上の海面
    const double limit = std::sin(in.maxAngle_deg * kPi / 180.0);
    std::vector<Cplx> f(std::size_t(cells) - 1, Cplx(0.0));
    for (int q = 1;; ++q) {
        const double kz = q * kPi / h, s = kz / m.k0;
        if (s >= limit) break;
        // 端の 1 割で滑らかに 0 へ (急に切ると音源の近くに縞が出る)
        const double edge = (limit - s) / (0.1 * limit);
        const double taper = edge >= 1.0 ? 1.0 : 0.5 * (1.0 - std::cos(kPi * edge));
        const double w = taper / std::sqrt(m.k0 * std::sqrt(1.0 - s * s));
        const double deg = std::asin(s) * 180.0 / kPi;
        const double down = in.pattern ? in.pattern(deg) : 1.0, up = in.pattern ? in.pattern(-deg) : 1.0;
        // 直接波と海面の鏡像を足した 4 つの進行波。down = up なら sin·sin になる
        const Cplx ds = std::exp(Cplx(0.0, -kz * zs)), step = std::exp(Cplx(0.0, kz * dz));
        const Cplx plus = 0.25 * w * (down * ds - up * std::conj(ds));       // e^{+i kz z} の係数
        const Cplx minus = 0.25 * w * (up * std::conj(ds) - down * ds);      // e^{−i kz z} の係数
        Cplx e = top > 0.0 ? std::exp(Cplx(0.0, -kz * top)) : Cplx(1.0);
        for (std::size_t i = 0; i < f.size(); ++i) {
            e = i % 64 == 63 ? std::exp(Cplx(0.0, kz * (dz * double(i + 1) - top))) : mul(e, step);
            f[i] += mul(plus, e) + mul(minus, std::conj(e));
        }
    }
    const Cplx scale = Cplx(0.0, 2.0 * kPi / h) * std::sqrt(2.0 / kPi) * std::exp(Cplx(0.0, -0.25 * kPi));
    for (std::size_t i = 0; i < f.size(); ++i) f[i] *= dz * double(i + 1) > top ? scale : Cplx(0.0);
    return f;
}

// いちばん高い波の山が、平均の海面より上にある高さ
double crest(const Input &in)
{
    double h = 0.0;
    for (const auto &s : in.surface) h = std::max(h, -s.second);
    return h;
}

// 全体を h だけ下げて、計算の上の端をいちばん高い山に合わせる
Input lowered(Input in, double h)
{
    for (auto &s : in.surface) s.second += h;
    for (auto &s : in.speed) s.first += h;
    for (auto &b : in.bottom) b.second += h;
    for (double &d : in.depths) d += h;
    in.sourceDepth_m += h;
    return in;
}
} // namespace

double seabedDepth(const Input &in, double range_m) { return line(in.bottom, range_m); }

std::vector<std::pair<double, double>> speedProfile(const Input &in, double range_m)
{
    std::vector<std::pair<double, double>> out = in.speed;
    double r0 = 0.0;
    for (std::size_t k = 0; k < in.along.size(); ++k) {
        const Profile &q = in.along[k];
        if (range_m <= r0) break;
        const double t = std::min(1.0, (range_m - r0) / (q.range_m - r0));
        for (std::size_t i = 0; i < out.size(); ++i) {
            const double from = k == 0 ? in.speed[i].second : in.along[k - 1].speed[i];
            out[i].second = from + t * (q.speed[i] - from);
        }
        r0 = q.range_m;
    }
    return out;
}

// 距離 x から先で、断面を 1 つの音速で置き換えてよい長さ。区間の中の位相のずれ
// k |dc/dr| / c · L² / 8 を 0.01 rad 以下にし、断面を測った位置はまたがない
static double constantStretch(const Input &in, double omega, double x)
{
    double r0 = 0.0;
    for (std::size_t k = 0; k < in.along.size(); ++k) {
        const Profile &q = in.along[k];
        if (x < q.range_m * (1.0 - 1e-12)) {
            double slope = 0.0;
            for (std::size_t i = 0; i < q.speed.size(); ++i) {
                const double from = k == 0 ? in.speed[i].second : in.along[k - 1].speed[i];
                const double c = std::min(from, q.speed[i]);
                slope = std::max(slope, std::fabs(q.speed[i] - from) / (q.range_m - r0) / (c * c));
            }
            const double left = q.range_m - x;
            return slope > 0.0 ? std::min(left, std::sqrt(0.08 / (omega * slope))) : left;
        }
        r0 = q.range_m;
    }
    return 1e30;
}

double thorpAttenuation_dBpkm(double freq_Hz)
{
    const double f2 = freq_Hz * freq_Hz * 1e-6;
    return 3.3e-3 + 0.11 * f2 / (1.0 + f2) + 44.0 * f2 / (4100.0 + f2) + 3.0e-4 * f2;
}

// 1 + c1 y + … + cn y^n = Π (1 + b_j y) の b (同時反復)
static std::vector<Cplx> factors(const std::vector<Cplx> &c)
{
    const int n = int(c.size()) - 1;
    std::vector<Cplx> b(n);
    for (int i = 0; i < n; ++i) b[i] = std::pow(Cplx(0.4, 0.9), i) * std::max(1.0, std::abs(c[1]) / n);
    for (int it = 0; it < 500; ++it) {
        double move = 0.0;
        for (int i = 0; i < n; ++i) {
            Cplx p = 1.0, d = 1.0;                    // b^n − c1 b^(n−1) + c2 b^(n−2) − …
            for (int j = 1; j <= n; ++j) p = p * b[i] + (j % 2 ? -1.0 : 1.0) * c[j];
            for (int j = 0; j < n; ++j)
                if (j != i) d *= b[i] - b[j];
            const Cplx step = p / d;
            b[i] -= step;
            move = std::max(move, std::abs(step) / std::max(1e-30, std::abs(b[i])));
        }
        if (move < 1e-14) break;
    }
    return b;
}

std::vector<Term> padeTerms(double sigma, int terms)
{
    // テイラー係数: 4(1+X) f'' + 2 f' + σ² f = 0 の漸化式。X = s·Y と縮めて桁をそろえる
    const int n = terms, m = 2 * n;
    const double s = 4.0 / std::max(1.0, sigma);
    std::vector<Cplx> c(std::size_t(m) + 1);
    c[0] = 1.0;
    c[1] = Cplx(0.0, 0.5 * sigma) * s;
    for (int k = 0; k + 2 <= m; ++k)
        c[k + 2] = -((4.0 * k + 2.0) * (k + 1) * s * c[k + 1] + sigma * sigma * s * s * c[k])
                 / (4.0 * (k + 2) * (k + 1));
    // 未知数は分子 p_1..p_n と分母 q_1..q_n。テイラー級数の一致に、X < −1 (水平に進まない
    // 成分) を消す条件「X = −3 と −1.5 で 0」を加える。これが無いと海底の段差で生じた
    // 急な成分が減らずに残る
    std::vector<std::vector<Cplx>> a(m, std::vector<Cplx>(std::size_t(m) + 1, Cplx(0.0)));
    for (int r = 0; r < m - 2; ++r) {
        const int order = r + 1;                      // p_k − Σ q_j c_{k−j} = c_k
        if (order <= n) a[r][order - 1] = 1.0;
        for (int j = 1; j <= std::min(order, n); ++j) a[r][n + j - 1] = -c[order - j];
        a[r][m] = c[order];
    }
    for (int r = 0; r < 2; ++r) {
        const double y = (r == 0 ? -3.0 : -1.5) / s;
        double v = 1.0;
        for (int j = 1; j <= n; ++j) a[m - 2 + r][j - 1] = v *= y;
        a[m - 2 + r][m] = -1.0;
        for (Cplx &x : a[m - 2 + r]) x /= std::max(1.0, std::fabs(v));
    }
    for (int i = 0; i < m; ++i) {
        int best = i;
        for (int r = i + 1; r < m; ++r)
            if (std::abs(a[r][i]) > std::abs(a[best][i])) best = r;
        std::swap(a[i], a[best]);
        for (int r = 0; r < m; ++r) {
            if (r == i) continue;
            const Cplx w = a[r][i] / a[i][i];
            for (int k = i; k <= m; ++k) a[r][k] -= w * a[i][k];
        }
    }
    std::vector<Cplx> p(std::size_t(n) + 1), q(std::size_t(n) + 1);
    p[0] = q[0] = 1.0;
    for (int i = 0; i < n; ++i) {
        p[i + 1] = a[i][m] / a[i][i];
        q[i + 1] = a[n + i][m] / a[n + i][n + i];
    }
    const std::vector<Cplx> num = factors(p), den = factors(q);
    std::vector<Term> out(n);
    for (int i = 0; i < n; ++i) out[i] = Term{ num[i] / s, den[i] / s };
    return out;
}

Cplx propagator(const std::vector<Term> &terms, double X)
{
    Cplx r = 1.0;
    for (const Term &t : terms) r *= (1.0 + t.num * X) / (1.0 + t.den * X);
    return r;
}

std::vector<Term> stableTerms(double sigma)
{
    // 刻みが短い (σ < 0.6 ほど) と、高い次数の係数は桁落ちで崩れ、水平に進まない成分 (X < −1) が
    // 1 刻みごとに増える。増えないことを確かめながら、使える中でいちばん多い項数を選ぶ
    for (int n = kTerms; n > 1; --n) {
        const std::vector<Term> a = padeTerms(sigma, n);
        bool grows = false;
        for (double x = 0.0; x < 1e6 && !grows; x = x < 8.0 ? x + 0.002 : x * 1.02)
            grows = !(std::abs(propagator(a, -x)) <= 1.0 + 1e-6);
        if (!grows) return a;
    }
    return padeTerms(sigma, 1);
}

bool valid(const Input &in)
{
    const auto up = [](const std::vector<double> &v) {
        for (std::size_t i = 0; i < v.size(); ++i)
            if (!std::isfinite(v[i]) || v[i] < 0.0 || (i && !(v[i] > v[i - 1]))) return false;
        return !v.empty();
    };
    if (!(in.freq_Hz > 0.0) || !(in.maxAngle_deg >= 1.0 && in.maxAngle_deg < 90.0)) return false;
    if (in.speed.empty() || in.bottom.empty() || !(in.bottomSpeed > 0.0) || !(in.bottomDensity > 0.0)
        || !(in.bottomAttenuation >= 0.0) || !(in.quality > 0.0)) return false;
    for (std::size_t i = 0; i < in.speed.size(); ++i)
        if (!(in.speed[i].second > 0.0) || (i && !(in.speed[i].first > in.speed[i - 1].first))) return false;
    double from = 0.0;
    for (const Profile &q : in.along) {
        if (!std::isfinite(q.range_m) || !(q.range_m > from) || q.speed.size() != in.speed.size()) return false;
        for (const double c : q.speed)
            if (!std::isfinite(c) || !(c > 0.0)) return false;
        from = q.range_m;
    }
    for (std::size_t i = 0; i < in.bottom.size(); ++i)
        if (!(in.bottom[i].second > 0.0) || (i && !(in.bottom[i].first > in.bottom[i - 1].first))) return false;
    double deepest = 0.0;                             // 海面のいちばん低い所
    for (std::size_t i = 0; i < in.surface.size(); ++i) {
        const auto &s = in.surface[i];
        if (!std::isfinite(s.first) || !std::isfinite(s.second) || (i && !(s.first > in.surface[i - 1].first))) return false;
        deepest = std::max(deepest, s.second);
    }
    for (const auto &b : in.bottom)
        if (!(b.second > deepest)) return false;
    if (!in.surface.empty() && !(in.sourceDepth_m > line(in.surface, 0.0))) return false;
    return in.sourceDepth_m > 0.0 && in.sourceDepth_m < line(in.bottom, 0.0) && up(in.depths) && up(in.ranges);
}

Grid plan(const Input &in)
{
    Grid g;
    if (!valid(in)) return g;
    if (crest(in) > 0.0) return plan(lowered(in, crest(in)));
    const double k0 = medium(in).k0, wave = 2.0 * kPi / k0;
    double deepest = 0.0;
    for (const auto &b : in.bottom) deepest = std::max(deepest, b.second);
    // 海底に閉じ込められて遠くまで残る角度。これより急な波は海底へ抜ける
    const double c = line(in.speed, in.sourceDepth_m);
    const double critical = in.bottomSpeed > c ? std::acos(c / in.bottomSpeed) : 0.0;
    const double angle = std::min(std::max(critical, 10.0 * kPi / 180.0), in.maxAngle_deg * kPi / 180.0);
    // 差分の位相誤差 kz⁶ dz⁴ r / (480 k) を 0.05 rad 以下に。遠くまで残る角度は全区間、
    // いちばん急な角度は海底まで 2 往復する間で見る
    const double steep = in.maxAngle_deg * kPi / 180.0;
    const double r1 = std::max(in.ranges.back(), wave), r2 = std::min(r1, 4.0 * deepest / std::tan(steep));
    const double growth = std::max(std::pow(std::sin(angle), 6.0) * r1, std::pow(std::sin(steep), 6.0) * r2)
                        * std::pow(k0, 5.0) / 480.0;
    g.dz = std::min(std::max(std::pow(0.05 / growth, 0.25), wave / 40.0), wave / 8.0) / in.quality;
    g.dz = in.bottom.front().second / std::ceil(in.bottom.front().second / g.dz);   // 海底を節点に置く
    // 距離の刻み: 遠くまで残る角度では全体の誤差、急な角度では 1 刻みの誤差で決める
    const auto error = [&](double dr, double theta) {
        const double x = -std::pow(std::sin(theta), 2.0), sigma = k0 * dr;
        return std::abs(propagator(padeTerms(sigma, kTerms), x) - std::exp(Cplx(0.0, sigma * (std::sqrt(1.0 + x) - 1.0))));
    };
    for (double n : { 6.0, 5.0, 4.0, 3.0, 2.0, 1.5, 1.0, 0.7, 0.5 }) {
        g.dr = n * wave;
        if (error(g.dr, angle) * in.ranges.back() / g.dr < 0.02
            && error(g.dr, steep) < 0.01) break;
    }
    for (std::size_t i = 1; i < in.surface.size(); ++i)
        g.dr = std::min(g.dr, in.surface[i].first - in.surface[i - 1].first);
    g.dr /= in.quality;
    g.depth_m = deepest + 16.0 * in.bottomSpeed / in.freq_Hz;
    const double cells = std::ceil(g.depth_m / g.dz);
    g.cells = cells < 2.0e9 ? int(cells) : 2000000000;
    g.depth_m = g.cells * g.dz;
    double at = 0.0;
    for (double r : in.ranges) {
        g.steps += static_cast<long long>(std::ceil((r - at) / g.dr - 1e-9));
        at = r;
    }
    return g;
}

Result solve(const Input &in, const std::function<bool(double)> &progress)
{
    Result out;
    if (!valid(in)) return out;
    if (crest(in) > 0.0) return solve(lowered(in, crest(in)), progress);
    const Grid g = out.grid = plan(in);
    Medium m = medium(in);
    double deepest = 0.0;
    for (const auto &b : in.bottom) deepest = std::max(deepest, b.second);
    m.sponge0 = deepest + 4.0 * in.bottomSpeed / in.freq_Hz;
    m.sponge1 = g.depth_m;

    std::vector<Cplx> field = starter(in, m, g.dz, g.cells, in.surface.empty() ? 0.0 : line(in.surface, 0.0));
    Operator op;
    double depth = line(in.bottom, 0.0), at = 0.0, lastStep = -1.0;
    build(m, g.dz, g.cells, depth, &op);
    std::vector<Term> a;
    out.pressure.assign(in.depths.size() * in.ranges.size(), std::complex<float>(0.0f, 0.0f));
    long long done = 0;
    int held = 0;                                     // いまの音速の断面をあと何刻み使うか
    for (std::size_t j = 0; j < in.ranges.size(); ++j) {
        const double span = in.ranges[j] - at;
        const int n = int(std::ceil(span / g.dr - 1e-9));
        if (n > 0) {
            const double dr = span / n;
            bool stale = false;
            if (std::fabs(dr - lastStep) > 1e-9 * dr) {
                a = stableTerms(m.k0 * dr);
                lastStep = dr;
                stale = true;
            }
            for (int i = 0; i < n; ++i) {
                const double d = line(in.bottom, at + (i + 0.5) * dr);
                bool moved = false;                   // 音速の断面を取り替えたか
                if (held > 0) --held;
                else if (!in.along.empty()) {
                    const double x = at + i * dr;
                    const int steps = int(std::max(1.0, std::min(double(n - i), std::floor(constantStretch(in, m.omega, x) / dr + 1e-9))));
                    std::vector<std::pair<double, double>> next = speedProfile(in, x + 0.5 * steps * dr);
                    held = steps - 1;
                    moved = next != m.speed;
                    m.speed.swap(next);
                }
                const bool waves = !in.surface.empty();
                if (waves) removeSurface(&op);
                if (moved || std::fabs(d - depth) > 1e-6 * g.dz) {
                    const std::vector<double> before = op.flux;
                    build(m, g.dz, g.cells, depth = d, &op);
                    for (std::size_t q = 0; q < field.size(); ++q)
                        if (before[q] != op.flux[q]) field[q] *= std::sqrt(before[q] / op.flux[q]);
                    stale = true;
                }
                if (waves) {
                    placeSurface(m, g.dz, line(in.surface, at + (i + 0.5) * dr), &op);
                    for (std::size_t q = 0; q < op.first; ++q) field[q] = 0.0;
                    stale = true;
                }
                if (stale) factor(a, &op);
                stale = false;
                advance(a, op, &field);
                ++done;
                if (progress && done % 16 == 0 && !progress(double(done) / double(g.steps))) {
                    out.cancelled = true;
                    return out;
                }
            }
            at = in.ranges[j];
        }
        if (!(in.ranges[j] > 0.0)) continue;          // 音源の真上・真下は求まらない
        const Cplx carrier = std::exp(Cplx(0.0, std::fmod(m.k0 * at, 2.0 * kPi))) / std::sqrt(at);
        for (std::size_t i = 0; i < in.depths.size(); ++i) {
            const double x = in.depths[i] / g.dz;
            const std::size_t q = std::size_t(x);
            if (q + 1 > field.size()) continue;
            const double t = x - double(q);
            const Cplx p0 = q == 0 ? Cplx(0.0) : field[q - 1], p1 = q < field.size() ? field[q] : Cplx(0.0);
            const Cplx p = carrier * (p0 * (1.0 - t) + p1 * t);
            out.pressure[i * in.ranges.size() + j] = std::complex<float>(float(p.real()), float(p.imag()));
        }
    }
    out.valid = true;
    return out;
}

} // namespace pe
} // namespace acoustics
} // namespace ofd
