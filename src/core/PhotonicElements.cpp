// PhotonicElements.cpp
#include "PhotonicElements.h"

#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <limits>

#include "../I18n.h"

namespace ofd {
namespace pelem {

using optics::PartKind;

namespace {

const double kNone = std::numeric_limits<double>::quiet_NaN();

const bool kReg = [] {
    I18n::reg("pel_kind", "%1: 種類を選んでください", "%1: choose the element type");
    I18n::reg("pel_length", "%1: 長さを入れてください", "%1: enter the length");
    I18n::reg("pel_ratio", "%1: 割合を 0〜1 で入れてください",
              "%1: enter the ratio (0 to 1)");
    I18n::reg("pel_loss", "%1: 損失を 0 以上で入れてください",
              "%1: enter the loss (0 dB or more)");
    I18n::reg("pel_phase", "%1: 位相を入れてください", "%1: enter the phase");
    I18n::reg("pel_port", "%1: 端子 %2 がどれに当たるか分かりません (%3)",
              "%1: cannot tell which port %2 is (%3)");
    I18n::reg("pel_joint",
              "%1: 1 つの端子に 2 本以上つながっているか、端子が足りません",
              "%1: more than one connection on a port, or too many ports");
    I18n::reg("pel_term", "光を入れる端子 (光源・外部端子) がありません",
              "There is no terminal (source or external port) to launch light into");
    I18n::reg("pel_empty", "有効な接続がありません", "There are no enabled connections");
    return true;
}();

struct Key { PartKind kind; const char *key; };
const Key kKeys[] = {
    { PartKind::Unknown, "" },
    { PartKind::Terminal, "terminal" },
    { PartKind::Waveguide, "waveguide" },
    { PartKind::Phase, "phase" },
    { PartKind::Loss, "loss" },
    { PartKind::Reflector, "reflector" },
    { PartKind::Splitter, "splitter" },
    { PartKind::Coupler, "coupler" },
    { PartKind::Mzi, "mzi" },
    { PartKind::RingAllPass, "ring_allpass" },
    { PartKind::RingAddDrop, "ring_adddrop" },
};

struct End { QString node, port; };

// 有効な接続の両端。端子名が無ければ From 側は out、To 側は in とみなす
QVector<QPair<End, End>> links(const Project &p)
{
    QVector<QPair<End, End>> out;
    const auto end = [](const QString &text, const char *fallback) {
        const QString t = text.trimmed();
        const int dot = t.indexOf('.');
        End e{ dot < 0 ? t : t.left(dot).trimmed(),
               dot < 0 ? QString() : t.mid(dot + 1).trimmed() };
        if (e.port.isEmpty()) e.port = QString::fromLatin1(fallback);
        return e;
    };
    for (const PhotonicNetRow &r : p.photonicNetlist()) {
        if (!r.enabled) continue;
        const End a = end(r.from, "out"), b = end(r.to, "in");
        if (!a.node.isEmpty() && !b.node.isEmpty()) out << qMakePair(a, b);
    }
    return out;
}

// 素子の端子名 → 並びの番号 (決められなければ −1)
QVector<QPair<QString, int>> slotsOf(const QVector<QPair<End, End>> &net,
                                     const PhotonicElementRow &row, PartKind kind)
{
    QStringList names;
    for (const auto &l : net)
        for (const End *e : { &l.first, &l.second })
            if (e->node == row.name && !names.contains(e->port)) names << e->port;
    std::vector<std::string> plain;
    for (const QString &n : names) plain.push_back(n.toStdString());
    const std::vector<int> found = optics::assignPorts(kind, plain);
    QVector<QPair<QString, int>> out;
    for (int i = 0; i < names.size(); ++i) out << qMakePair(names[i], found[size_t(i)]);
    // 利用者の指定「in=o1, out1=o2」で上書きする
    static const QRegularExpression sep(QStringLiteral("[,;\\s]+"));
    for (const QString &w : row.ports.split(sep, Qt::SkipEmptyParts)) {
        const int eq = w.indexOf('=');
        if (eq < 1) continue;
        for (int k = 0; k < optics::partPortCount(kind); ++k)
            if (w.left(eq) == QLatin1String(optics::partPortName(kind, k)))
                for (auto &o : out) {
                    if (o.first == w.mid(eq + 1)) o.second = k;
                    else if (o.second == k) o.second = -1;
                }
    }
    return out;
}

} // namespace

QString kindKey(PartKind k)
{
    for (const Key &e : kKeys)
        if (e.kind == k) return QString::fromLatin1(e.key);
    return QString();
}

PartKind kindOf(const QString &key)
{
    for (const Key &e : kKeys)
        if (key == QLatin1String(e.key)) return e.kind;
    return PartKind::Unknown;
}

PhotonicElementRow guess(const QString &name, const QString &component)
{
    PhotonicElementRow r;
    r.name = name;
    const QString s = (component.isEmpty() ? name : component).toLower();
    const auto has = [&s](const char *pattern) {
        return s.contains(QRegularExpression(QString::fromLatin1(pattern)));
    };
    PartKind k = PartKind::Unknown;
    // 具体的なものから先に見る (grating_coupler は結合器ではない、など)
    if (has("grating|edge_?coupler|(^|_)gc(\\d|_|$)|ssc")) {
        k = PartKind::Loss;
        r.loss_dB = kNone;                       // 0 dB と見せない
    } else if (has("laser|source|detector|photodiode|^pd\\d*$|^in(put)?\\d*$|^out(put)?\\d*$"
                   "|(^|_)term")) {
        k = PartKind::Terminal;
    } else if (has("ring_double|add_?drop")) {
        k = PartKind::RingAddDrop;
    } else if (has("ring|mrr")) {
        k = component.isEmpty() ? PartKind::RingAddDrop : PartKind::RingAllPass;
    } else if (has("mzi|mach")) {
        k = PartKind::Mzi;
    } else if (has("1x2|splitter|y_?branch|y_?junction|ebeam_y|^y\\d*$")) {
        k = PartKind::Splitter;
        r.ratio = 0.5;
    } else if (has("mmi2x2|2x2|3db|bdc|(^|_)dc(\\d|_|$)|coupler")) {
        k = PartKind::Coupler;
        if (has("mmi2x2|3db|bdc")) r.ratio = 0.5;
    } else if (has("heater|phase|(^|_)ps\\d*$")) {
        k = PartKind::Phase;
    } else if (has("mirror|bragg|dbr|facet")) {
        k = PartKind::Reflector;
    } else if (has("(^|_)wg|waveguide|straight|bend|route|spiral|^wire")) {
        k = PartKind::Waveguide;
    }
    r.type = kindKey(k);
    return r;
}

QVector<PhotonicElementRow> elements(const Project &p)
{
    QVector<PhotonicElementRow> out;
    QStringList seen;
    const auto net = links(p);
    // 端子名の無い節 (取り込んだファイルの外部端子) は端末とみなす
    QStringList bare;
    for (const PhotonicNetRow &r : p.photonicNetlist())
        for (const QString &t : { r.from.trimmed(), r.to.trimmed() })
            if (r.enabled && !t.contains('.')) bare << t;
    for (const auto &l : net)
        for (const End *e : { &l.first, &l.second }) {
            if (seen.contains(e->node)) continue;
            seen << e->node;
            const PhotonicElementRow *saved = nullptr;
            for (const PhotonicElementRow &r : p.photonicElements())
                if (r.name == e->node) saved = &r;
            PhotonicElementRow row = saved ? *saved : guess(e->node);
            if (!saved && kindOf(row.type) == PartKind::Unknown
                && bare.count(e->node) == 1) {
                int uses = 0;
                for (const auto &m : net)
                    uses += (m.first.node == e->node) + (m.second.node == e->node);
                if (uses == 1) row.type = kindKey(PartKind::Terminal);
            }
            out << row;
        }
    return out;
}

QString portText(const Project &p, const PhotonicElementRow &row)
{
    const PartKind kind = kindOf(row.type);
    if (optics::partPortCount(kind) < 3) return QString();
    QVector<QPair<QString, int>> slots_ = slotsOf(links(p), row, kind);
    std::stable_sort(slots_.begin(), slots_.end(), [](const auto &a, const auto &b) {
        return (a.second < 0 ? 99 : a.second) < (b.second < 0 ? 99 : b.second);
    });
    QStringList out;
    for (const auto &s : slots_)
        out << (s.second < 0 ? QStringLiteral("?")
                             : QString::fromLatin1(optics::partPortName(kind, s.second)))
                   + '=' + s.first;
    return out.join(QStringLiteral(", "));
}

Circuit circuit(const Project &p)
{
    Circuit c;
    const auto net = links(p);
    if (net.isEmpty()) { c.problems << I18n::tr("pel_empty"); return c; }
    const QVector<PhotonicElementRow> rows = elements(p);
    QVector<QVector<QPair<QString, int>>> ports;
    QStringList names;
    for (const PhotonicElementRow &r : rows) {
        optics::NetPart part;
        part.name = r.name.toStdString();
        part.kind = kindOf(r.type);
        const auto need = [&](bool used, double v, double lo, double hi,
                              const char *key, double &to) {
            if (!used) return;
            if (std::isfinite(v) && v >= lo && v <= hi) to = v;
            else c.problems << I18n::tr(key).arg(r.name);
        };
        names << r.name;
        ports << QVector<QPair<QString, int>>();
        if (part.kind == PartKind::Unknown) {
            c.problems << I18n::tr("pel_kind").arg(r.name);
        } else {
            const bool ring = part.kind == PartKind::RingAllPass
                              || part.kind == PartKind::RingAddDrop;
            need(optics::partUsesLength(part.kind), r.length_um, ring ? 1e-9 : 0.0,
                 1e12, "pel_length", part.length_um);
            need(optics::partUsesRatio(part.kind), r.ratio, 0.0, 1.0, "pel_ratio",
                 part.ratio);
            need(optics::partUsesPhase(part.kind), r.phase_rad, -1e9, 1e9, "pel_phase",
                 part.phase_rad);
            need(part.kind != PartKind::Terminal, r.loss_dB, 0.0, 1e6, "pel_loss",
                 part.loss_dB);
            ports.last() = slotsOf(net, r, part.kind);
            QStringList known;
            for (int k = 0; k < optics::partPortCount(part.kind); ++k)
                known << QString::fromLatin1(optics::partPortName(part.kind, k));
            for (const auto &s : ports.last())
                if (s.second < 0)
                    c.problems << (known.size() > 2
                        ? I18n::tr("pel_port").arg(r.name, s.first, known.join(QStringLiteral(" / ")))
                        : I18n::tr("pel_joint").arg(r.name));
        }
        if (part.kind == PartKind::Terminal) c.terminals << r.name;
        c.parts.push_back(part);
    }
    if (c.terminals.isEmpty()) c.problems << I18n::tr("pel_term");
    if (!c.problems.isEmpty()) return c;
    const auto slot = [&](const End &e, int &part) {
        part = names.indexOf(e.node);
        for (const auto &s : ports[part])
            if (s.first == e.port) return s.second;
        return -1;
    };
    for (const auto &l : net) {
        optics::NetJoint j;
        j.portA = slot(l.first, j.partA);
        j.portB = slot(l.second, j.partB);
        c.joints.push_back(j);
    }
    std::string why;
    if (!optics::PhotonicNetwork().build(c.parts, c.joints, &why))
        c.problems << I18n::tr("pel_joint").arg(QString::fromStdString(why));
    return c;
}

} // namespace pelem
} // namespace ofd
