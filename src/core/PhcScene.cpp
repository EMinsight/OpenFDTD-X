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
    if (!(a > 0.0) || !(o.phcRoverA > 0.0) || !(o.phcNCircle > 0.0) || !(o.phcNBack > 0.0) || !(line >= 0.0)
        || n < 4 || length < 8 || length % 2 || rows < 1) return s;
    const auto fail = [&s](Error e) { s.error = e; return s; };
    if (o.phcLattice == 2) return fail(Error::Honeycomb);
    double inside = o.phcNCircle, outside = o.phcNBack;
    opt::PhotonicCrystal c{ o.phcLattice, o.phcRoverA, inside * inside, outside * outside };
    if (inside == outside) return fail(Error::SameIndex);
    if (!opt::isValidCrystal(c) || line > opt::phcTouchingRadius(c.lattice) * (1.0 + 1e-9)) return fail(Error::Overlap);
    if (w < std::min(1.0, opt::phcMinWidth(c, line)) || !(w <= 3.0)) return fail(Error::Width);
    if (line == o.phcRoverA && w == 1.0) return fail(Error::Same);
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
        if (const int id = material(o.phcSlabBottom)) add(1, id, "phx_u_bottom", -X, X, -Y, Y, -zTop, z0);
        if (const int id = material(o.phcSlabTop)) add(1, id, "phx_u_top", -X, X, -Y, Y, z1, zTop);
    }
    const int back = material(outside), circle = material(inside);
    const double inset = slab ? 0.5 * a : 0.0;
    if (back) add(1, back, "phx_u_back", -X + inset, X - inset, -Y + inset, Y - inset, z0, z1);
    for (int q = -rows; q <= rows; ++q) {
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
    for (int m : { 3 - length / 2, -3, -2, -1, 0, 1, 2, 3, length / 2 - 2 }) {
        if (!s.probes.isEmpty() && m * a <= s.probes.last().x) continue;   // 短い導波路では中央と重なる
        Probe p;
        p.dir = dir;
        p.x = m * a;
        if (s.probes.isEmpty()) p.propagation = QStringLiteral("+X");
        s.probes.push_back(p);
    }

    // 光が a/c の 300 倍の時間進むまで。刻みはカーネルと同じ式
    double inv = 0.0;
    for (const MeshAxis &m : s.mesh) inv += 1.0 / (m.minSpacing() * m.minSpacing());
    s.steps = int(std::ceil(300.0 * a * std::sqrt(inv) / 1000.0)) * 1000;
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
    g.converg = 1e-4;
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
        if (p.probes()[i].dir != s.probes[i].dir || std::fabs(p.probes()[i].x - s.probes[i].x) > tiny) return false;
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

} // namespace ofd
