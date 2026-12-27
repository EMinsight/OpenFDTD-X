// FilmFdtd.cpp — 薄膜の FDTD 検証: 入力の組み立てと S パラメータの表の読み取り
#include "optics/FilmFdtd.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <locale>
#include <map>
#include <sstream>

namespace ofd {
namespace optics {
namespace {

const double kPi   = 3.14159265358979323846;
const double kC    = 299792458.0;        // [m/s]
const double kEps0 = 8.8541878128e-12;   // [F/m]
const double kNm   = 1e-9;

// これより長い計算は始めない (手元の 1 コアで数分の目安)
const long long kMaxSteps = 5000000;
const double    kMaxWork  = 3.0e9;       // セル数 × ステップ数
// カーネルの材料番号は 1 バイト (0 = 空気, 1 = PEC)。余裕を見ておく
const size_t    kMaxMedia = 250;

struct Medium { double eps = 1.0, sigma = 0.0; };

struct Slab { double d = 0; int cells = 1; Medium m; };   // d [nm]

Medium mediumOf(double n, double k, double omega)
{
    Medium m;
    m.eps = n * n - k * k;
    m.sigma = 2.0 * n * k * omega * kEps0;
    return m;
}

// 透過係数 t (垂直入射) の位相
double transPhase(const StackSample &s, double lam)
{
    using cd = std::complex<double>;
    cd B(1.0, 0.0), C(s.nsub, 0.0);
    for (size_t j = s.layers.size(); j-- > 0; ) {
        const FilmLayer &L = s.layers[j];
        const cd N(L.n, -L.k), d = 2.0 * kPi * N * L.d_nm / lam;
        const cd c = std::cos(d), is = cd(0.0, 1.0) * std::sin(d);
        const cd B2 = c * B + is / N * C;
        C = is * N * B + c * C;
        B = B2;
    }
    return std::arg(1.0 / (s.n0 * B + C));
}

// 帯域とその少し外側での、膜の透過の群遅延の最大 [s]。鋭い共振では電界の減衰の
// 時定数に等しいので、鳴り終わるまでの時間の目安になる。
double maxDelay(const StackSample &s, double f0, double f1)
{
    const int n = 4000;
    const double a = f0 - 0.2 * (f1 - f0), b = f1 + 0.2 * (f1 - f0);
    const double lo = std::max(a, 0.5 * f0), df = (b - lo) / n;
    double best = 0.0, prev = 0.0;
    for (int i = 0; i <= n; ++i) {
        const double p = transPhase(s, kC / (lo + df * i) / kNm);
        if (i > 0) {
            // exp(+iωt) なので τ = −dφ/dω
            double dp = prev - p;
            while (dp < -kPi) dp += 2.0 * kPi;
            while (dp >  kPi) dp -= 2.0 * kPi;
            best = std::max(best, dp / (2.0 * kPi * df));
        }
        prev = p;
    }
    return best;
}

} // namespace

double filmFdtdRefWavelength(double lamMin_nm, double lamMax_nm)
{
    if (!(lamMin_nm > 0.0) || !(lamMax_nm > 0.0)) return 0.0;
    return 2.0 / (1.0 / lamMin_nm + 1.0 / lamMax_nm);
}

FilmResponse filmModelResponse(const StackSample &ref, double lamRef_nm,
                               double lambda_nm)
{
    std::vector<FilmLayer> layers = ref.layers;
    for (FilmLayer &L : layers) {
        // ε' は一定、ε'' は σ/(ωε0) ∝ λ
        const std::complex<double> e(L.n * L.n - L.k * L.k,
                                     -2.0 * L.n * L.k * lambda_nm / lamRef_nm);
        const std::complex<double> N = std::sqrt(e);
        L.n = N.real();
        L.k = std::max(0.0, -N.imag());
    }
    return filmResponse(ref.n0, layers, ref.nsub, ref.ksub, lambda_nm, 0.0, Pol::S);
}

FilmFdtdInput buildFilmFdtd(const StackSample &ref, double lamMin_nm,
                            double lamMax_nm, int cellsPerWave, int points)
{
    FilmFdtdInput out;
    const double lo = std::min(lamMin_nm, lamMax_nm);
    const double hi = std::max(lamMin_nm, lamMax_nm);
    if (!(lo > 0.0) || !(hi > lo) || !std::isfinite(hi) || cellsPerWave < 10
        || points < 2 || !std::isfinite(ref.n0) || !std::isfinite(ref.nsub))
        return out;

    out.lamRef_nm = filmFdtdRefWavelength(lo, hi);
    const double omega = 2.0 * kPi * kC / (out.lamRef_nm * kNm);
    if (ref.ksub > 0.0) { out.error = FilmFdtdError::LossyMedium; return out; }
    if (ref.n0 < 1.0 || ref.nsub < 1.0) {
        out.error = FilmFdtdError::LowEpsilon;
        return out;
    }

    // 入射媒質 | 層… | 基板。カーネルの給電はパルスのあいだ (2 Tw) だけ電界を
    // 固定する。膜の反射波がまだ通っているうちに固定が外れると段差ができ、格子の
    // 遮断周波数の揺れが 1e-3 の桁で長く残って T の誤差になる (実測 0.3〜1 %)。
    // 反射波がパルスの後に戻るよう、給電面を膜から c0·Tw/n0 (= 1.27 波長) 以上離す。
    std::vector<Slab> slabs;
    const auto add = [&](double d, double n, const Medium &m) {
        Slab s;
        s.d = d;
        s.cells = std::max(1, int(std::ceil(d * n * cellsPerWave / lo - 1e-9)));
        s.m = m;
        slabs.push_back(s);
    };
    add(1.4 * out.lamRef_nm / ref.n0 + 0.1 * lo, ref.n0,
        mediumOf(ref.n0, 0.0, omega));
    double maxN = std::max(ref.n0, ref.nsub);
    for (size_t j = 0; j < ref.layers.size(); ++j) {
        const FilmLayer &L = ref.layers[j];
        if (!std::isfinite(L.n) || !std::isfinite(L.k) || !std::isfinite(L.d_nm)
            || L.k < 0.0 || L.d_nm < 0.0)
            return out;
        if (L.d_nm == 0.0) continue;
        const Medium m = mediumOf(L.n, L.k, omega);
        if (!(m.eps >= 1.0)) {
            out.error = FilmFdtdError::LowEpsilon;
            out.layer = int(j);
            return out;
        }
        add(L.d_nm, L.n, m);
        maxN = std::max(maxN, L.n);
    }
    if (slabs.size() < 2) return out;            // 層が 1 つも無い
    add(0.4 * hi, ref.nsub, mediumOf(ref.nsub, 0.0, omega));

    std::vector<double> z(1, 0.0);
    double dzMin = slabs[0].d / slabs[0].cells;
    double cells = 0.0;
    for (const Slab &s : slabs) {
        z.push_back(z.back() + s.d);
        dzMin = std::min(dzMin, s.d / s.cells);
        cells += s.cells;
    }
    const double lat = lo / 4.0;                 // 横 1 セル (場は一様)

    // 時間: パルス (幅 Tw = 1.27/f0、中心が Tw) + 往復 + 膜の鳴り終わり
    const double f0 = kC / (hi * kNm), f1 = kC / (lo * kNm);
    const double dt = kNm / kC / std::sqrt(2.0 / (lat * lat) + 1.0 / (dzMin * dzMin));
    const double time = 2.5 * 1.27 / (0.5 * (f0 + f1))
                      + 3.0 * z.back() * kNm * maxN / kC
                      + 10.0 * maxDelay(ref, f0, f1);
    const double steps = std::ceil(time / dt / 100.0) * 100.0;
    if (!(steps <= double(kMaxSteps)) || !(steps * cells <= kMaxWork)) {
        out.error = FilmFdtdError::TooLong;
        return out;
    }
    out.cells = int(cells);
    out.steps = (long long)steps;

    std::ostringstream o;
    o.imbue(std::locale::classic());
    o.precision(12);
    o << "OpenFDTD 4 2\ntitle = thin film (normal incidence)\n";
    o << "xmesh = 0 1 " << lat * kNm << "\nymesh = 0 1 " << lat * kNm << "\nzmesh = 0";
    for (size_t i = 0; i < slabs.size(); ++i)
        o << ' ' << slabs[i].cells << ' ' << z[i + 1] * kNm;
    o << '\n';

    // 同じ材料は 1 つの番号にまとめる (層の数だけ番号を使わない)
    std::map<std::pair<double, double>, int> ids;
    std::ostringstream geo;
    geo.imbue(std::locale::classic());
    geo.precision(12);
    const auto box = [&](const Medium &m, double a, double b) {
        const std::pair<double, double> key(m.eps, m.sigma);
        auto it = ids.find(key);
        if (it == ids.end()) {
            it = ids.insert(std::make_pair(key, int(ids.size()) + 2)).first;
            o << "material = 1 " << m.eps << ' ' << m.sigma << " 1 0\n";
        }
        geo << "geometry = " << it->second << " 1 0 " << lat * kNm << " 0 "
            << lat * kNm << ' ' << a * kNm << ' ' << b * kNm << '\n';
    };
    for (size_t i = 0; i < slabs.size(); ++i) box(slabs[i].m, z[i], z[i + 1]);
    // 界面の節点だけを含む薄い箱 (あとの行が優先される)
    for (size_t i = 1; i < slabs.size(); ++i) {
        const double a = slabs[i - 1].d / slabs[i - 1].cells;
        const double b = slabs[i].d / slabs[i].cells;
        Medium m;
        m.eps   = (a * slabs[i - 1].m.eps   + b * slabs[i].m.eps)   / (a + b);
        m.sigma = (a * slabs[i - 1].m.sigma + b * slabs[i].m.sigma) / (a + b);
        const double h = 0.2 * std::min(a, b);
        box(m, z[i] - h, z[i] + h);
    }
    if (ids.size() > kMaxMedia) { out.error = FilmFdtdError::TooManyMedia; return out; }
    o << geo.str();

    const double da = slabs.front().d / slabs.front().cells;
    const double db = slabs.back().d / slabs.back().cells;
    const double zFeed = 2.0 * da;
    const double zRef  = double(slabs.front().cells / 2) * da;
    const double zOut  = z[z.size() - 2] + double(slabs.back().cells / 2) * db;
    const double xc = 0.5 * lat * kNm;
    o << "feed = X " << xc << " 0 " << zFeed * kNm << " 1 0 50\n";
    o << "point = X " << xc << " 0 " << zRef * kNm << " +Z\n";
    o << "point = X " << xc << " 0 " << zOut * kNm << '\n';
    o << "pbc = 1 1 0\nabc = 1 10 2 1e-5\n";
    o << "frequency1 = " << f0 << ' ' << f1 << ' ' << points - 1 << '\n';
    // 収束判定では止めない (パルスの直流分が残り、判定に届かない)
    o << "solver = " << out.steps << ' ' << std::max(100LL, out.steps / 100) << " 0\n";
    o << "hdf5 = 0\nend\n";
    out.text = o.str();
    out.error = FilmFdtdError::None;
    return out;
}

std::vector<FilmFdtdPoint> parseFilmFdtd(const std::string &log, double n0,
                                         double nsub)
{
    std::vector<FilmFdtdPoint> pts;
    const size_t at = log.find("=== S-parameters ===");
    if (at == std::string::npos || !(n0 > 0.0) || !(nsub > 0.0)) return pts;
    std::istringstream in(log.substr(at));
    std::string line;
    std::getline(in, line);                      // 見出し
    std::getline(in, line);                      // 列名
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        ls.imbue(std::locale::classic());
        double f, s11, p11, s21, p21;
        std::string rest;
        if (!(ls >> f >> s11 >> p11 >> s21 >> p21)) break;   // 表の終わり
        if (ls >> rest || !(f > 0.0) || !std::isfinite(s11) || !std::isfinite(s21))
            return std::vector<FilmFdtdPoint>();
        FilmFdtdPoint p;
        p.lambda_nm = kC / f / kNm;
        p.R = std::pow(10.0, s11 / 10.0);
        p.T = std::pow(10.0, s21 / 10.0) * nsub / n0;
        pts.push_back(p);
    }
    std::reverse(pts.begin(), pts.end());        // 周波数の昇順 → 波長の昇順
    return pts;
}

FilmFdtdDiff compareFilmFdtd(const std::vector<FilmFdtdPoint> &pts,
                             const StackSample &ref, double lamRef_nm)
{
    FilmFdtdDiff d;
    if (pts.empty() || !(lamRef_nm > 0.0)) return d;
    for (const FilmFdtdPoint &p : pts) {
        const FilmResponse m = filmModelResponse(ref, lamRef_nm, p.lambda_nm);
        if (!m.valid) return d;
        const double r = std::fabs(p.R - m.R), t = std::fabs(p.T - m.T);
        if (r >= d.maxDR) { d.maxDR = r; d.lamDR_nm = p.lambda_nm; }
        if (t >= d.maxDT) { d.maxDT = t; d.lamDT_nm = p.lambda_nm; }
        d.energy = std::max(d.energy, std::fabs(p.R + p.T + m.A - 1.0));
    }
    // FDTD の R(λ) をモデルの R(λ/(1+s)) に重ねる s を粗い走査 → 細かい走査で探す
    double best = -1.0, s0 = 0.0;
    const auto scan = [&](double a, double b, int n) {
        const double c = s0;
        for (int i = 0; i <= n; ++i) {
            const double s = c + a + (b - a) * i / n;
            double sum = 0.0, mx = 0.0;
            for (const FilmFdtdPoint &p : pts) {
                const double e = p.R - filmModelResponse(ref, lamRef_nm,
                                                         p.lambda_nm / (1.0 + s)).R;
                sum += e * e;
                mx = std::max(mx, std::fabs(e));
            }
            if (best < 0.0 || sum < best) { best = sum; s0 = s; d.maxDRshifted = mx; }
        }
    };
    scan(-0.03, 0.03, 300);
    scan(-2e-4, 2e-4, 40);
    d.shift_nm = s0 * lamRef_nm;
    d.valid = true;
    return d;
}

} // namespace optics
} // namespace ofd
