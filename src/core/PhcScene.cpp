// PhcScene.cpp
#include "PhcScene.h"

#include "Project.h"
#include "../I18n.h"
#include "../io/Touchstone.h"
#include "../optics/PhotonicBands.h"
#include "../optics/SlabMode.h"

#include <algorithm>
#include <cmath>

namespace ofd {

namespace {

const double kC = 2.99792458e8;

const bool kReg = [] {
    I18n::reg("phx_m_n", "フォトニック結晶 n=%1", "Photonic crystal n=%1");
    I18n::reg("phx_u_top", "板の上", "Above the slab");
    I18n::reg("phx_u_bottom", "板の下", "Below the slab");
    I18n::reg("phx_u_back", "円の外", "Outside the circles");
    I18n::reg("phx_u_circle", "円", "Circle");
    I18n::reg("phx_u_defect", "円 (欠陥)", "Circle (defect)");
    I18n::reg("phx_u_corner", "円 (曲がりの角)", "Circle (corner of the bend)");
    I18n::reg("phx_u_line", "円 (変えた列)", "Circle (changed row)");
    return true;
}();

} // namespace

PhcScene phcScene(const OpticalOpts &o)
{
    using Error = PhcScene::Error;
    namespace opt = ofd::optics;
    PhcScene s;
    const double a = o.phcA_nm * 1e-9, w = o.phcLineW, line = o.phcLineR;
    const int n = o.phcFdtdCells, length = o.phcFdtdLength, rows = o.phcFdtdRows;
    const bool tri = o.phcLattice == 0, h = o.phcSlabPol == 0, slab = o.phcFdtdSlab;
    const bool cavity = o.phcFdtdCavity;
    if (!(a > 0.0) || !(o.phcRoverA > 0.0) || !(o.phcNCircle > 0.0) || !(o.phcNBack > 0.0) || !(line >= 0.0)
        || n < 4 || length < 8 || length % 2 || rows < 1) return s;
    const auto fail = [&s](Error e) { s.error = e; return s; };
    if (o.phcLattice == 2) return fail(Error::Honeycomb);
    double inside = o.phcNCircle, outside = o.phcNBack;
    opt::PhotonicCrystal c{ o.phcLattice, o.phcRoverA, inside * inside, outside * outside };
    if (inside == outside) return fail(Error::SameIndex);
    if (!opt::isValidCrystal(c) || (cavity ? o.phcDefectR : line) > opt::phcTouchingRadius(c.lattice) * (1.0 + 1e-9)) return fail(Error::Overlap);
    if (cavity) {
        if (!(o.phcDefectR >= 0.0) || o.phcFdtdCavityCount < 1 || o.phcFdtdCavityCount % 2 == 0 || !(std::fabs(o.phcFdtdCavityShift) <= 0.5)) return s;
        if (o.phcDefectR == o.phcRoverA) return fail(Error::Same);
    } else if (w < std::min(1.0, opt::phcMinWidth(c, line)) || !(w <= 3.0)) return fail(Error::Width);
    if (!cavity && line == o.phcRoverA && w == 1.0) return fail(Error::Same);
    const bool bend = o.phcFdtdBend && !cavity;
    if (bend) {
        if (slab) return fail(Error::BendSlab);
        if (w != 1.0) return fail(Error::BendWidth);
        if (length < 10) return fail(Error::BendShort);
    }
    if (slab) {
        // 屈折率の大きい側が板の材料。周波数の見当だけは実効屈折率の結晶から取る
        const opt::Slab plate{ o.phcSlabCore, o.phcSlabTop, o.phcSlabBottom, o.phcSlabThick_nm };
        const double eff = opt::slabIndex(plate, o.phcSlabLambda_nm, h);
        double &high = inside > outside ? inside : outside;
        if (!(eff > std::min(inside, outside))) return fail(Error::NoSlabMode);
        (inside > outside ? c.epsCircle : c.epsBack) = eff * eff;
        high = o.phcSlabCore;
    }
    const opt::PhcBandSet bands = opt::phcBands(c, opt::phcPath(c.lattice, 12), 8, 5.0);
    const std::vector<opt::PhcGap> gaps = opt::phcGaps(h ? bands.h : bands.e, 0.02);
    if (gaps.empty()) return fail(Error::NoGap);
    s.fLo = gaps.front().lo * kC / a;
    s.fHi = gaps.front().hi * kC / a;

    // ── 格子。列の間隔が変わる所と余白との境を節点にする ──
    const double pitch = tri ? std::sqrt(3.0) / 2.0 : 1.0;
    const double X = (0.5 * length + 1.0) * a;
    const double inner = w * pitch * a, outer = (rows - 1 + w) * pitch * a, Y = outer + (1.0 + 0.5 * pitch) * a;
    const int row = std::max(1, int(std::lround(pitch * n)));
    // 波源を中心線にちょうど置くため、Ey (セルの中央) なら奇数、Ez (節点) なら偶数にする
    const int middle = 2 * std::max(1, int(std::lround(w * row))) + (h ? 1 : 0);
    const int margin = int(std::lround((1.0 + 0.5 * pitch) * n));
    s.mesh[0].nodes = { -X, X };
    s.mesh[0].divs = { (length + 2) * n };
    s.mesh[1].nodes = { -Y, -inner, inner, Y };
    s.mesh[1].divs = { margin + (rows - 1) * row, middle, margin + (rows - 1) * row };
    if (rows > 1) {
        s.mesh[1].nodes = { -Y, -outer, -inner, inner, outer, Y };
        s.mesh[1].divs = { margin, (rows - 1) * row, middle, (rows - 1) * row, margin };
    }
    // 曲がり: 原点から +x 側と +y 側へも結晶を広げる
    const double turnX = tri ? 0.5 : 0.0;                          // 曲がった先の向き (turnX, pitch)
    const double left = -length * a, right = (length * turnX + rows) * a, bottom = -rows * pitch * a, top = length * pitch * a;
    if (bend) {
        s.mesh[0].nodes = { left - a, right + a };
        s.mesh[0].divs = { int(std::lround((right - left) / a * n)) + 2 * n };
        const double half = h ? 0.5 * pitch * a / row : 0.0, edge = (1.0 + 0.5 * pitch) * a;   // Ey は中心線をセルの中央に
        s.mesh[1].nodes = { bottom - half - edge, bottom - half, top + half, top + half + edge };
        s.mesh[1].divs = { margin, (rows + length) * row + (h ? 1 : 0), margin };
    }
    const int reach = o.phcFdtdCavityCount / 2;                    // 変える円は −reach 〜 +reach
    if (cavity) {
        const int nx = int(std::lround((rows + reach + 1.5) * n)), ny = int(std::lround((rows * pitch + 1.5) / pitch * row));
        s.mesh[0].nodes = { -nx * a / n, nx * a / n };
        s.mesh[0].divs = { 2 * nx };
        s.mesh[1].nodes = { -ny * pitch * a / row, ny * pitch * a / row };
        s.mesh[1].divs = { 2 * ny };
    }
    double z0 = -0.5 * a, z1 = 0.5 * a;                            // 円と板の範囲
    double zTop = z1;
    if (slab) {
        z1 = 0.5 * o.phcSlabThick_nm * 1e-9;
        z0 = -z1;
        const double gap = kC / (0.5 * (s.fLo + s.fHi)) / 3.0;     // 上下のすき間 = 中心波長の 1/3
        zTop = z1 + gap;
        const int half = std::max(2, int(std::lround(z1 / a * n)));
        const int side = std::max(1, int(std::lround(gap / a * n)));
        s.mesh[2].nodes = { -zTop, z0, z1, zTop };
        s.mesh[2].divs = { side, 2 * half + (h ? 0 : 1), side };   // Ey は節点、Ez はセルの中央
    } else {
        s.mesh[2].nodes = { z0, z1 };
        s.mesh[2].divs = { 1 };
    }

    // ── 材料と形状。後の物が優先される ──
    const auto material = [&s](double index) {
        if (index == 1.0) return 0;
        for (int i = 0; i < s.materials.size(); ++i)
            if (s.materials[i].epsr == index * index) return 2 + i;
        Material m;
        m.epsr = index * index;
        m.name = I18n::tr("phx_m_n").arg(index);
        s.materials.push_back(m);
        return 1 + int(s.materials.size());
    };
    const auto add = [&s](int shape, int id, const char *name, double x1, double x2, double y1, double y2, double lo, double hi) {
        Geometry g;
        g.shape = shape;
        g.materialId = id;
        g.name = I18n::tr(name);
        const double v[] = { x1, x2, y1, y2, lo, hi };
        std::copy(v, v + 6, g.g);
        s.units.push_back(g);
    };
    if (slab) {
        const double x1 = s.mesh[0].min(), x2 = s.mesh[0].max(), y1 = s.mesh[1].min(), y2 = s.mesh[1].max();
        if (const int id = material(o.phcSlabBottom)) add(1, id, "phx_u_bottom", x1, x2, y1, y2, -zTop, z0);
        if (const int id = material(o.phcSlabTop)) add(1, id, "phx_u_top", x1, x2, y1, y2, z1, zTop);
    }
    const int back = material(outside), circle = material(inside);
    const double inset = slab ? 0.5 * a : 0.0;
    if (back) add(1, back, "phx_u_back", s.mesh[0].min() + inset, s.mesh[0].max() - inset, s.mesh[1].min() + inset, s.mesh[1].max() - inset, z0, z1);
    // 角の円。外側 = 二つの腕の間の狭いほうと反対の向き
    const double corner = o.phcFdtdCornerR > 0.0 ? o.phcFdtdCornerR : line;
    const double outX = tri ? 0.5 : std::sqrt(0.5), outY = tri ? -pitch : -std::sqrt(0.5);
    const double cornerX = o.phcFdtdCornerShift * outX, cornerY = o.phcFdtdCornerShift * outY;
    for (int q = -rows; bend && q <= length; ++q) {
        const bool shifted = tri && q % 2;
        for (int m = -length; m <= 2 * length + rows; ++m) {
            const double x = (m + (shifted ? 0.5 : 0.0)) * a, y = pitch * q * a;
            if (x > right + 1e-6 * a) break;
            const bool changed = q == 0 ? x < 1e-6 * a : q > 0 && std::fabs(x - q * turnX * a) < 1e-6 * a;
            const bool atCorner = q == 0 && std::fabs(x) < 1e-6 * a;
            const double r = (atCorner ? corner : changed ? line : o.phcRoverA) * a;
            if (!(r > 0.0)) continue;
            if (atCorner) {
                const double cx = cornerX * a, cy = cornerY * a;
                add(13, circle, "phx_u_corner", cx - r, cx + r, cy - r, cy + r, z0, z1);
                ++s.circles;
                continue;
            }
            if (corner > 0.0 && std::hypot(x / a - cornerX, y / a - cornerY) < corner + r / a - 1e-9) return fail(Error::Corner);
            add(13, circle, changed ? "phx_u_line" : "phx_u_circle", x - r, x + r, y - r, y + r, z0, z1);
            ++s.circles;
        }
    }
    for (int q = -rows; cavity && q <= rows; ++q)
        for (int m = -2 * rows - reach; m <= 2 * rows + reach; ++m) {
            double x = m + (tri && q % 2 ? 0.5 : 0.0);
            // 中央から rows 周目まで (三角格子は六角形、四角格子は正方形)
            if (std::max(0.0, std::fabs(x) - reach) + (tri ? 0.5 * std::abs(q) : 0.0) > rows + 1e-6) continue;
            const bool center = q == 0 && std::abs(m) <= reach;
            if (q == 0 && std::abs(m) == reach + 1) {              // 両隣
                x += m > 0 ? o.phcFdtdCavityShift : -o.phcFdtdCavityShift;
                const double next = rows > 1 ? reach + 2 - std::fabs(x) - o.phcRoverA : 1.0, last = std::fabs(x) - reach - o.phcDefectR;
                const double beside = tri ? std::hypot(0.5 - std::fabs(o.phcFdtdCavityShift), pitch) : 1.0;     // 隣の列
                if (next < o.phcRoverA - 1e-9 || beside < 2.0 * o.phcRoverA - 1e-9 || (o.phcDefectR > 0.0 && last < o.phcRoverA - 1e-9)) return fail(Error::CavityEnd);
            }
            const double r = (center ? o.phcDefectR : o.phcRoverA) * a, y = q * pitch * a;
            if (!(r > 0.0)) continue;
            add(13, circle, center ? "phx_u_defect" : "phx_u_circle", x * a - r, x * a + r, y - r, y + r, z0, z1);
            ++s.circles;
        }
    for (int q = -rows; !bend && !cavity && q <= rows; ++q) {
        const double r = (q ? o.phcRoverA : line) * a;
        if (!(r > 0.0)) continue;
        const double y = q == 0 ? 0.0 : pitch * a * (q + (q > 0 ? w - 1.0 : 1.0 - w));
        const bool shifted = tri && q % 2;
        for (int m = -length / 2; m <= length / 2 - (shifted ? 1 : 0); ++m) {
            const double x = (m + (shifted ? 0.5 : 0.0)) * a;
            add(13, circle, q ? "phx_u_circle" : "phx_u_line", x - r, x + r, y - r, y + r, z0, z1);
            ++s.circles;
        }
    }

    // ── 波源と観測点。どれも結晶の周期の同じ位置に置く ──
    const QChar dir = h ? 'Y' : 'Z';
    s.feed.dir = dir;
    s.feed.x = (2 - length / 2) * a;
    if (cavity) {
        s.feed.x = 0.2 * a;
        s.feed.y = 0.15 * a;
        for (int i = 0; i < 2; ++i) {
            Probe p;
            p.dir = dir;
            p.x = (i ? -0.15 : 0.2) * a;
            p.y = (i ? 0.25 : 0.15) * a;
            if (i == 0) p.propagation = QStringLiteral("+X");
            s.probes.push_back(p);
        }
    } else if (bend) {
        s.feed.x = (2 - length) * a;
        const int far = std::min(length - 4, 10);
        const auto probe = [&](double x, double y) {
            Probe p;
            p.dir = h && !tri && y > 0.0 ? QChar('X') : dir;       // 導波路に垂直な成分
            p.x = x * a;
            p.y = y * a;
            if (s.probes.isEmpty()) p.propagation = QStringLiteral("+X");
            s.probes.push_back(p);
        };
        probe(3 - length, 0.0);
        for (int m = far; m >= 3; --m) probe(-m, 0.0);
        for (int m = 3; m <= far; ++m) probe(m * turnX, m * pitch);
    } else for (int m : { 3 - length / 2, -3, -2, -1, 0, 1, 2, 3, length / 2 - 2 }) {
        if (!s.probes.isEmpty() && m * a <= s.probes.last().x) continue;   // 短い導波路では中央と重なる
        Probe p;
        p.dir = dir;
        p.x = m * a;
        if (s.probes.isEmpty()) p.propagation = QStringLiteral("+X");
        s.probes.push_back(p);
    }

    // 光が a/c の 300 倍の時間進むまで (曲がりは経路の長さに比例して延ばす)。刻みはカーネルと同じ式
    double inv = 0.0;
    for (const MeshAxis &m : s.mesh) inv += 1.0 / (m.minSpacing() * m.minSpacing());
    s.steps = int(std::ceil((cavity ? 400.0 : bend ? std::max(300.0, 25.0 * length) : 300.0) * a * std::sqrt(inv) / 1000.0)) * 1000;
    s.ringing = cavity;
    s.error = Error::None;
    return s;
}

void applyPhcScene(Project &p, const PhcScene &s)
{
    for (int i = int(p.geometries().size()) - 1; i >= 0; --i) {
        p.geometries().remove(i);
        p.geometryRemoved(i);                // 番号で形状を指す設定を追随させる
    }
    QVector<int> id{ 0, 1 };
    for (const Material &m : s.materials) {
        int found = -1;
        for (int i = 0; i < p.materials().size() && found < 0; ++i) {
            const Material &q = p.materials()[i];             // ファイルは 10 桁なので、厳密には一致しない
            if (q.type == 1 && std::fabs(q.epsr - m.epsr) <= 1e-8 * m.epsr && q.esgm == 0.0 && q.amur == 1.0 && q.msgm == 0.0) found = i;
        }
        if (found < 0) {
            found = int(p.materials().size());
            p.materials().push_back(m);
        }
        id.push_back(2 + found);
    }
    for (Geometry g : s.units) {
        g.materialId = id[g.materialId];
        p.geometries().push_back(g);
    }
    for (int i = 0; i < 3; ++i) p.mesh(i) = s.mesh[i];
    p.feeds() = { s.feed };
    p.probes() = s.probes;
    p.loads().clear();
    p.planewave().enabled = false;
    GeneralOpts &g = p.general();
    const bool flat = s.mesh[2].totalCells() == 1;
    g.pbcX = g.pbcY = false;
    g.pbcZ = flat;
    g.abc = flat ? 0 : 1;
    g.pmlL = 8;
    g.pmlM = 2.0;
    g.pmlR0 = 1e-5;
    g.dt = g.tw = g.rfeed = 0.0;
    g.f1min = s.fLo;
    g.f1max = s.fHi;
    g.f1div = 100;
    g.f2min = g.f2max = 0.5 * (s.fLo + s.fHi);
    g.f2div = 0;
    g.hasF1 = g.hasF2 = true;
    g.maxiter = s.steps;
    g.nout = s.steps / 20;
    g.converg = s.ringing ? 1e-12 : 1e-4;                // 共振は減衰の途中で止めない
    p.post().spara.enabled = true;
    Near2d n;
    n.cmp = "E";
    n.dir = 'Z';
    n.pos = 0.0;
    p.post().near2d = { n };
    p.optical().solver = OpticalSolver::FDTD;
}

bool matchesPhcScene(const Project &p, const PhcScene &s)
{
    if (s.error != PhcScene::Error::None || p.geometries().size() != s.units.size() || p.probes().size() != s.probes.size()) return false;
    const double tiny = 1e-6 * (s.mesh[0].max() - s.mesh[0].min());      // ファイルは 10 桁
    for (int i = 0; i < s.units.size(); ++i) {
        const Geometry &g = p.geometries()[i], &q = s.units[i];
        if (g.shape != q.shape || (g.materialId < 2) != (q.materialId < 2)) return false;
        for (int k = 0; k < 6; ++k)
            if (std::fabs(g.g[k] - q.g[k]) > tiny) return false;
        if (q.materialId < 2) continue;
        if (g.materialId - 2 >= p.materials().size()) return false;
        const Material &m = p.materials()[g.materialId - 2];
        const double want = s.materials[q.materialId - 2].epsr;
        if (m.type != 1 || std::fabs(m.epsr - want) > 1e-8 * want) return false;
    }
    for (int i = 0; i < s.probes.size(); ++i)
        if (p.probes()[i].dir != s.probes[i].dir || std::fabs(p.probes()[i].x - s.probes[i].x) > tiny
            || std::fabs(p.probes()[i].y - s.probes[i].y) > tiny) return false;
    return true;
}

PhcMeasured phcMeasure(const TouchstoneData &d, const QVector<Probe> &probes, double a)
{
    PhcMeasured out;
    if (d.ports != probes.size() || !(a > 0.0)) return out;
    QVector<int> center;                     // 前後に 1 周期離れた点がある観測点。S11 だけは電場の比ではないので除く
    for (int i = 2; i + 1 < probes.size(); ++i)
        if (std::fabs(probes[i].x - probes[i - 1].x - a) < 1e-3 * a && std::fabs(probes[i + 1].x - probes[i].x - a) < 1e-3 * a) center.push_back(i);
    if (center.isEmpty()) return out;
    for (int f = 0; f < d.freqHz.size(); ++f) {
        std::complex<double> cross = 0.0;
        double power = 0.0, rest = 0.0;
        for (int i : center) {
            const std::complex<double> u = d.at(f, i + 1, 1);
            cross += std::conj(u) * (d.at(f, i, 1) + d.at(f, i + 2, 1));
            power += std::norm(u);
        }
        const std::complex<double> c = power > 0.0 ? 0.5 * cross / power : 0.0;      // cos ka
        for (int i : center) rest += std::norm(0.5 * (d.at(f, i, 1) + d.at(f, i + 2, 1)) - c.real() * d.at(f, i + 1, 1));
        if (!(power > 0.0) || std::fabs(c.real()) > 1.0 || rest > 0.01 * power) {
            ++out.dropped;
            continue;
        }
        out.points.push_back({ std::acos(c.real()) / (2.0 * std::acos(-1.0)), d.freqHz[f] * a / kC });
    }
    return out;
}

PhcBend phcBend(const TouchstoneData &d, const QVector<Probe> &probes, double a)
{
    using Cd = std::complex<double>;
    PhcBend out;
    const int n = int(probes.size() - 1) / 2;            // 片方の腕の点の数
    if (d.ports != probes.size() || probes.size() != 2 * n + 1 || n < 3 || !(a > 0.0)) return out;
    const Probe &last = probes.last();
    if (!(last.y > 0.0) || std::fabs(probes[1].x + std::hypot(last.x, last.y)) > 1e-3 * a) return out;     // 曲がりの並びでない
    // 中心線の上では面内の電場は導波路に垂直なので、傾いた腕の Ey・Ex はその cos・sin 倍しかない
    const double along = last.dir == QChar('X') ? last.y : last.x;
    if (last.dir != QChar('Z') && !(along > 1e-3 * a)) return out;
    const double gain = last.dir == QChar('Z') ? 1.0 : std::hypot(last.x, last.y) / along;
    const double first = std::hypot(probes[n + 1].x, probes[n + 1].y) / a;
    for (int f = 0; f < d.freqHz.size(); ++f) {
        std::vector<Cd> u[2];                            // 曲がりから離れる順
        for (int i = 0; i < n; ++i) {
            u[0].push_back(d.at(f, n - i + 1, 1));
            u[1].push_back(gain * d.at(f, n + i + 2, 1));
        }
        double cross = 0.0, power = 0.0, rest = 0.0;
        for (const auto &v : u)
            for (int i = 1; i + 1 < n; ++i) {
                cross += 0.5 * (std::conj(v[i]) * (v[i - 1] + v[i + 1])).real();
                power += std::norm(v[i]);
            }
        const double c = power > 0.0 ? cross / power : 2.0;
        for (const auto &v : u)
            for (int i = 1; i + 1 < n; ++i) rest += std::norm(0.5 * (v[i - 1] + v[i + 1]) - c * v[i]);
        if (!(std::fabs(c) < 1.0) || rest > 0.01 * power) {
            ++out.dropped;
            continue;
        }
        const double ka = std::acos(c);
        Cd plus[2], minus[2];                            // exp(+ika s)、exp(−ika s) の係数 (最小二乗)
        for (int arm = 0; arm < 2; ++arm) {
            Cd p = 0.0, m = 0.0, g = 0.0;
            for (int i = 0; i < n; ++i) {
                const Cd e = std::polar(1.0, ka * (first + i));
                p += std::conj(e) * u[arm][i];
                m += e * u[arm][i];
                g += std::conj(e) * std::conj(e);
            }
            const double det = double(n) * n - std::norm(g);
            plus[arm] = (double(n) * p - g * m) / det;
            minus[arm] = (double(n) * m - std::conj(g) * p) / det;
        }
        // 後の腕では離れる波が主。どちらの符号が離れる波かは群速度の向きで
        // 変わるので、大きいほうを取る (損失が無ければ、逆に取っても R と T は同じ)
        const bool away = std::norm(plus[1]) > std::norm(minus[1]);
        const Cd in0 = away ? minus[0] : plus[0], in1 = away ? minus[1] : plus[1];
        const Cd out0 = away ? plus[0] : minus[0], out1 = away ? plus[1] : minus[1];
        const Cd even = (out0 + out1) / (in0 + in1), odd = (out0 - out1) / (in0 - in1);
        const double r = std::norm(0.5 * (even + odd)), t = std::norm(0.5 * (even - odd));
        if (!(r + t <= 1.1)) {                           // NaN も捨てる
            ++out.dropped;
            continue;
        }
        out.points.push_back({ d.freqHz[f] * a / kC, r, t });
    }
    return out;
}

QVector<PhcCorner> phcCorners(const OpticalOpts &o)
{
    OpticalOpts q = o;
    q.phcFdtdBend = true;
    q.phcFdtdCavity = false;
    QVector<PhcCorner> out;
    const auto tryOne = [&](double r, double shift) {
        q.phcFdtdCornerR = r;
        q.phcFdtdCornerShift = shift;
        if (phcScene(q).error == PhcScene::Error::None) out.push_back({ r, shift });
    };
    tryOne(0.0, 0.0);
    if (out.isEmpty()) return out;
    for (int third = 1; third <= 3; ++third)
        for (int shift = -1; shift <= 2; ++shift)
            tryOne(std::round(1000.0 * o.phcRoverA * third / 3.0) / 1000.0, 0.2 * shift);
    return out;
}

PhcBendMean phcBendMean(const PhcBend &b, double lo, double hi)
{
    PhcBendMean m;
    for (const PhcBend::Point &p : b.points) {
        if (p.frequency < lo || p.frequency > hi) continue;
        m.reflection += p.reflection;
        m.transmission += p.transmission;
        ++m.count;
    }
    if (m.count) {
        m.reflection /= m.count;
        m.transmission /= m.count;
    }
    return m;
}

QVector<int> phcRank(const QVector<PhcBendMean> &m)
{
    int most = 0;
    for (const PhcBendMean &q : m) most = std::max(most, q.count);
    QVector<int> order;
    for (int i = 0; i < m.size(); ++i)
        if (m[i].count > 0 && 10 * m[i].count >= 7 * most) order.push_back(i);
    std::stable_sort(order.begin(), order.end(), [&m](int x, int y) { return m[x].transmission > m[y].transmission; });
    return order;
}

} // namespace ofd
