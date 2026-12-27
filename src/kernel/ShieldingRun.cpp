// ShieldingRun.cpp
#include "ShieldingRun.h"
#include "../core/Project.h"

#include <QDir>
#include <QRegularExpression>
#include <cmath>

namespace ofd {

namespace {
constexpr double kEta0 = 376.730313668;          // 真空の波動インピーダンス [Ω]
}

void prepareShieldingRun(Project &p)
{
    PostOpts po;
    po.plotiter = false;
    for (const Probe &q : p.probes())
        for (const char *cmp : { "E", "H" }) {
            Near1d n;
            n.cmp = QLatin1String(cmp);
            n.dir = 'X';                         // X 方向の線は (y, z) で指定する
            n.pos1 = q.y;
            n.pos2 = q.z;
            po.near1d.push_back(n);
        }
    p.post() = po;                               // near1dNoinc = false (入射を含む)
}

SweepConfig shieldingSweep(const Project &p)
{
    SweepConfig c;
    SweepColumn col;
    col.param = SweepParam::PlaneWavePol;
    c.columns.push_back(col);
    c.samples = { { double(p.planewave().pol == 2 ? 2 : 1) } };
    c.prepare = &prepareShieldingRun;
    return c;
}

QVector<ShieldingPoint> shieldingPoints(const QVector<PostTable> &near1d,
                                        const QVector<Probe> &probes)
{
    // 見出し "#N : frequency[Hz] = f" の N は plotnear1d の番号 (1 起点)
    static const QRegularExpression head(
        QStringLiteral("^#(\\d+)\\s*:\\s*frequency\\[Hz\\]\\s*=\\s*([-+0-9.eE]+)"));
    struct Value { int line; double freq, abs; };
    QVector<Value> all;
    for (const PostTable &t : near1d) {
        const QRegularExpressionMatch m = head.match(t.title);
        if (!m.hasMatch() || !t.isValid()
            || !t.xName.startsWith(QLatin1String("X["))) return {};
        const int line = m.captured(1).toInt() - 1;
        if (line < 0 || line >= 2 * probes.size()) return {};
        // 先頭の列が |E| または |H|
        const QChar want = line % 2 ? 'H' : 'E';
        if (!t.yNames.first().startsWith(QString(want) + '[')) return {};
        int best = 0;
        for (int i = 1; i < t.x.size(); ++i)
            if (std::fabs(t.x[i] - probes[line / 2].x)
                < std::fabs(t.x[best] - probes[line / 2].x)) best = i;
        all.push_back({ line, m.captured(2).toDouble(), t.y.first()[best] });
    }
    QVector<ShieldingPoint> out;
    for (const Value &e : all) {
        if (e.line % 2) continue;
        const Value *h = nullptr;
        for (const Value &v : all)
            if (v.line == e.line + 1 && v.freq == e.freq) h = &v;
        if (!h) return {};
        ShieldingPoint s;
        s.probe = e.line / 2;
        s.freqHz = e.freq;
        // 完全導体の中など厳密な 0 は +∞ になる (表示側で «∞» にする)
        s.seE_dB = -20.0 * std::log10(e.abs);
        s.seH_dB = -20.0 * std::log10(h->abs * kEta0);
        out.push_back(s);
    }
    return out;
}

QVector<ShieldingPoint> shieldingPoints(const SweepResult &r,
                                        const QVector<Probe> &probes)
{
    if (!r.ok) return {};
    return shieldingPoints(KernelResultReader::readPostTables(
        QDir(r.dir).filePath(QStringLiteral("near1d.log"))), probes);
}

} // namespace ofd
