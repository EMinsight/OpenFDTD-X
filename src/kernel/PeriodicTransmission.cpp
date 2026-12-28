// PeriodicTransmission.cpp
#include "PeriodicTransmission.h"
#include "../core/MeshTargets.h"
#include "../core/Project.h"
#include "PolarimetricRcs.h"

#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QTextStream>
#include <cmath>
#include <complex>

namespace ofd {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kC  = 2.99792458e8;
using cd = std::complex<double>;
}

FssSetup fssSetup(const Project &p)
{
    FssSetup s;
    switch (polarimetricBlock(p)) {
    case PolRunBlock::NotFdtd:     s.block = FssBlock::NotFdtd;     return s;
    case PolRunBlock::NoPlaneWave: s.block = FssBlock::NoPlaneWave; return s;
    case PolRunBlock::HasFeed:     s.block = FssBlock::HasFeed;     return s;
    case PolRunBlock::NoFreq2:     s.block = FssBlock::NoFreq2;     return s;
    default: break;                              // 周期境界はここでは要るもの
    }
    const PlaneWave &pw = p.planewave();
    s.pol = pw.pol == 2 ? 2 : 1;
    const double t = pw.theta * kPi / 180.0, f = pw.phi * kPi / 180.0;
    // カーネルの設定と同じ: 進行方向 −r̂、V は −θ̂、H は +φ̂
    const double r[3] = { std::sin(t) * std::cos(f), std::sin(t) * std::sin(f),
                          std::cos(t) };
    const double th[3] = { std::cos(t) * std::cos(f), std::cos(t) * std::sin(f),
                           -std::sin(t) };
    const double ph[3] = { -std::sin(f), std::cos(f), 0.0 };
    s.axis = -1;
    for (int a = 0; a < 3; ++a) {
        s.dir[a] = -r[a];
        s.e[a] = s.pol == 2 ? ph[a] : -th[a];
        if (std::fabs(r[a]) > 1.0 - 1e-9) s.axis = a;
    }
    if (s.axis < 0) {
        s.axis = 2;
        s.block = FssBlock::NotNormal;
        return s;
    }
    const GeneralOpts &g = p.general();
    const bool pbc[3] = { g.pbcX, g.pbcY, g.pbcZ };
    for (int a = 0; a < 3; ++a) {
        const MeshAxis &m = p.mesh(a);
        if (!m.isValid() || pbc[a] == (a == s.axis)) {
            s.block = FssBlock::BadPbc;
            return s;
        }
        s.center[a] = 0.5 * (m.min() + m.max());
        if (a == s.axis) continue;
        if (m.totalCells() < 2) { s.block = FssBlock::OneCell; return s; }
        s.period = std::max(s.period, m.max() - m.min());
    }
    // 面は物体から 3 セル離す。遠いほど、格子を伝わる散乱波と解析式の入射波の
    // 位相がずれて T が狂う (実測)。領域の端の節点は使わない
    const MeshAxis &m = p.mesh(s.axis);
    QVector<double> z { m.nodes[0] };
    for (int i = 0; i < m.divs.size(); ++i)
        for (int k = 1; k <= m.divs[i]; ++k)
            z << m.nodes[i] + (m.nodes[i + 1] - m.nodes[i]) * k / m.divs[i];
    s.block = FssBlock::NoRoom;
    const int last = z.size() - 2;               // 使える節点は 1 … last
    if (last < 2) return s;
    double a = s.center[s.axis], b = a;
    for (int i = 0; i < p.geometries().size(); ++i) {
        double u = 0, v = 0;
        if (!unitBounds(p.geometries()[i], s.axis, &u, &v)) return s;
        a = i ? std::min(a, u) : u;
        b = i ? std::max(b, v) : v;
    }
    if (a <= z[1] || b >= z[last]) return s;
    int i0 = last, i1 = 1;                       // 物体の外側の最初の節点
    while (z[i0] >= a) --i0;
    while (z[i1] <= b) ++i1;
    const double lo = z[std::max(1, i0 - 2)], hi = z[std::min(last, i1 + 2)];
    const bool down = s.dir[s.axis] < 0;         // 高い側から来る
    s.front = down ? hi : lo;
    s.back  = down ? lo : hi;
    s.block = FssBlock::Ok;
    return s;
}

SweepConfig fssSweep(const FssSetup &s)
{
    SweepConfig c;
    SweepColumn col;
    col.param = SweepParam::PlaneWavePol;
    c.columns.push_back(col);
    c.samples = { { double(s.pol) } };
    c.prepare = [s](Project &p) {
        PostOpts po;
        po.plotiter = false;
        for (double pos : { s.front, s.back }) {
            Near2d n;
            n.cmp = "E";
            n.dir = QLatin1Char("XYZ"[s.axis]);
            n.pos = pos;
            po.near2d.push_back(n);
        }
        po.near2dDim[0] = po.near2dDim[1] = 0;   // 図は要らない
        po.near2dObj = 0;
        p.post() = po;                           // near2dNoinc = false (全界)
    };
    return c;
}

namespace {

// 1 面 × 1 周波数の、面内 2 成分の複素平均 (台形則)
struct PlaneMean {
    int    plane = 0;            // 1 = 手前、2 = 奥
    double freq = 0, pos = 0;
    cd     mean[3];
};

class PlaneReader {
public:
    explicit PlaneReader(int axis) : m_a(axis), m_u(axis == 0 ? 1 : 0),
                                     m_v(axis == 2 ? 1 : 2) {}

    bool feed(const QString &line)
    {
        static const QRegularExpression head(
            QStringLiteral("^#(\\d+)\\s*:\\s*frequency\\[Hz\\]\\s*=\\s*([-+0-9.eE]+)"));
        const QRegularExpressionMatch m = head.match(line);
        if (m.hasMatch()) {
            if (!flush()) return false;
            m_cur = PlaneMean();
            m_cur.plane = m.captured(1).toInt();
            m_cur.freq = m.captured(2).toDouble();
            m_open = true;
            return true;
        }
        const QStringList t = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (!m_open || t.isEmpty()) return true;
        if (t.first() == QLatin1String("No."))   // 列名。E の表だけを読む
            return line.contains(QLatin1String("Ex[V/m]"));
        if (t.size() != 12) return false;
        double v[12];
        for (int i = 0; i < 12; ++i) {
            bool ok = false;
            v[i] = t[i].toDouble(&ok);
            if (!ok || !std::isfinite(v[i])) return false;
        }
        Row r;
        r.i = int(v[0]);
        r.j = int(v[1]);
        r.u = v[2 + m_u];
        r.w = v[2 + m_v];
        m_cur.pos = v[2 + m_a];
        for (int c = 0; c < 3; ++c)
            r.e[c] = std::polar(v[6 + 2 * c], v[7 + 2 * c] * kPi / 180.0);
        m_rows.push_back(r);
        return true;
    }

    bool finish() { return flush(); }
    const QVector<PlaneMean> &planes() const { return m_out; }

private:
    struct Row { int i = 0, j = 0; double u = 0, w = 0; cd e[3]; };

    bool flush()
    {
        if (!m_open) return true;
        const int nv = m_rows.isEmpty() ? 0 : m_rows.last().j + 1;
        const int nu = m_rows.isEmpty() ? 0 : m_rows.last().i + 1;
        if (nu < 2 || nv < 2 || m_rows.size() != qsizetype(nu) * nv) return false;
        // 台形則の重み。両端の節点は周期で同じ点なので、半分ずつで 1 点になる
        const auto weight = [this](int k, int n, int step, bool first) {
            const auto x = [&](int q) {
                const Row &r = m_rows[q * step];
                return first ? r.u : r.w;
            };
            return 0.5 * (x(std::min(k + 1, n - 1)) - x(std::max(k - 1, 0)));
        };
        double sum = 0;
        for (int i = 0; i < nu; ++i) {
            const double wu = weight(i, nu, nv, true);
            for (int j = 0; j < nv; ++j) {
                const Row &r = m_rows[i * nv + j];
                if (r.i != i || r.j != j) return false;
                const double w = wu * weight(j, nv, 1, false);
                sum += w;
                for (int c = 0; c < 3; ++c) m_cur.mean[c] += w * r.e[c];
            }
        }
        if (!(sum > 0)) return false;
        for (cd &c : m_cur.mean) c /= sum;
        m_out.push_back(m_cur);
        m_rows.clear();
        m_open = false;
        return true;
    }

    int m_a, m_u, m_v;
    bool m_open = false;
    PlaneMean m_cur;
    QVector<Row> m_rows;
    QVector<PlaneMean> m_out;
};

QVector<FssPoint> pointsFrom(const QVector<PlaneMean> &planes, const FssSetup &s)
{
    QVector<FssPoint> out;
    for (const PlaneMean &f : planes) {
        if (f.plane != 1) continue;
        const PlaneMean *b = nullptr;
        for (const PlaneMean &q : planes)
            if (q.plane == 2 && q.freq == f.freq) b = &q;
        if (!b) return {};
        FssPoint pt;
        pt.freqHz = f.freq;
        // 入射波の位相はカーネルと同じく領域の中心が基準。面の座標は表の
        // 4 桁ではなく設定の値を使う
        const double k = 2.0 * kPi * f.freq / kC;
        const cd inc = std::polar(1.0, -k * (s.front - s.center[s.axis])
                                           * s.dir[s.axis]);
        cd tc = 0, rc = 0;                       // 入射と同じ偏波
        for (int c = 0; c < 3; ++c) {
            if (c == s.axis) continue;
            const cd r = f.mean[c] - s.e[c] * inc, t = b->mean[c];
            pt.R += std::norm(r);
            pt.T += std::norm(t);
            rc += r * s.e[c];
            tc += t * s.e[c];
        }
        pt.Rcross = std::max(0.0, pt.R - std::norm(rc));
        pt.Tcross = std::max(0.0, pt.T - std::norm(tc));
        pt.higherOrders = s.period * f.freq >= kC;
        out.push_back(pt);
    }
    return out;
}

QVector<FssPoint> readPlanes(QTextStream &in, const FssSetup &s)
{
    PlaneReader r(s.axis);
    QString line;
    while (in.readLineInto(&line))
        if (!r.feed(line)) return {};
    return r.finish() ? pointsFrom(r.planes(), s) : QVector<FssPoint>();
}

} // namespace

QVector<FssPoint> fssPoints(const QString &text, const FssSetup &s)
{
    QString copy = text;
    QTextStream in(&copy, QIODevice::ReadOnly);
    return readPlanes(in, s);
}

QVector<FssPoint> fssPoints(const SweepResult &r, const FssSetup &s)
{
    if (!r.ok) return {};
    QFile f(QDir(r.dir).filePath(QStringLiteral("near2d.log")));
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    QTextStream in(&f);
    return readPlanes(in, s);
}

} // namespace ofd
