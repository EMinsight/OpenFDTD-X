// PhotonicNetlistIO.cpp — 光回路のネットリスト (gdsfactory / SiEPIC .spi)
#include "PhotonicNetlistIO.h"

#include "../core/PhotonicElements.h"

#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

using namespace ofd;

namespace {

// ── YAML (部分集合) ─────────────────────────────────────────────────────────
struct Line { int indent; QString text; int no; };

// 引用符・括弧の外にある最初の c の位置
int findOutside(const QString &s, QChar c, bool needSpace)
{
    QChar q;
    int depth = 0;
    for (int i = 0; i < s.size(); ++i) {
        const QChar x = s[i];
        if (!q.isNull()) { if (x == q) q = QChar(); continue; }
        if (x == '"' || x == '\'') { q = x; continue; }
        if (depth == 0 && x == c
            && (!needSpace || i + 1 == s.size() || s[i + 1] == ' '))
            return i;
        if (x == '[' || x == '{') ++depth;
        if (x == ']' || x == '}') --depth;
    }
    return -1;
}

class Yaml {
public:
    bool run(const QByteArray &t, QVariant &out, QString *err)
    {
        int no = 0;
        for (QString s : QString::fromUtf8(t).split('\n')) {
            ++no;
            if (s.endsWith('\r')) s.chop(1);
            // 注釈は行頭か空白の後の #
            for (int i = -1; (i = s.indexOf('#', i + 1)) >= 0;)
                if (i == 0 || s[i - 1] == ' ') {
                    const QString head = s.left(i);
                    if (head.count('"') % 2 == 0 && head.count('\'') % 2 == 0) {
                        s = head;
                        break;
                    }
                }
            int ind = 0;
            while (ind < s.size() && s[ind] == ' ') ++ind;
            const QString body = s.mid(ind).trimmed();
            if (body.isEmpty() || body == QLatin1String("---")) continue;
            if (s.mid(ind).startsWith('\t')) return fail(no, "tab", err);
            m_l.push_back({ ind, body, no });
        }
        if (m_l.isEmpty()) return fail(0, "empty", err);
        out = block(m_l[0].indent);
        if (!m_bad && m_i < m_l.size()) bad(m_l[m_i].no, "indent");
        if (m_bad && err)
            *err = QStringLiteral("YAML line %1: %2").arg(m_badLine).arg(m_why);
        return !m_bad;
    }

private:
    bool fail(int no, const char *why, QString *err)
    {
        if (err) *err = QStringLiteral("YAML line %1: %2").arg(no).arg(QLatin1String(why));
        return false;
    }
    void bad(int no, const char *why)
    {
        if (!m_bad) { m_bad = true; m_badLine = no; m_why = QLatin1String(why); }
    }
    QVariant block(int indent)
    {
        if (m_l[m_i].text.startsWith(QLatin1String("- "))
            || m_l[m_i].text == QLatin1String("-"))
            return sequence(indent);
        return mapping(indent);
    }
    QVariant sequence(int indent)
    {
        QVariantList out;
        while (!m_bad && m_i < m_l.size() && m_l[m_i].indent == indent
               && (m_l[m_i].text.startsWith(QLatin1String("- "))
                   || m_l[m_i].text == QLatin1String("-"))) {
            const QString full = m_l[m_i].text;
            QString rest = full.mid(1);
            int pad = 1;
            while (!rest.isEmpty() && rest[0] == ' ') { rest.remove(0, 1); ++pad; }
            if (rest.isEmpty()) {
                ++m_i;
                out << (m_i < m_l.size() && m_l[m_i].indent > indent
                            ? block(m_l[m_i].indent) : QVariant());
            } else if (rest[0] != '{' && rest[0] != '['
                       && findOutside(rest, ':', true) >= 0) {
                m_l[m_i].text = rest;            // "- p1: …" は続きの行と同じ対応
                m_l[m_i].indent = indent + pad;
                out << mapping(indent + pad);
            } else {
                out << scalar(rest, m_l[m_i].no);
                ++m_i;
            }
        }
        return out;
    }
    QVariant mapping(int indent)
    {
        QVariantMap out;
        while (!m_bad && m_i < m_l.size() && m_l[m_i].indent == indent) {
            const Line l = m_l[m_i];
            const int c = findOutside(l.text, ':', true);
            if (c < 0) { bad(l.no, "expected 'key: value'"); break; }
            const QString key = scalar(l.text.left(c).trimmed(), l.no).toString();
            const QString val = l.text.mid(c + 1).trimmed();
            ++m_i;
            if (!val.isEmpty()) { out.insert(key, scalar(val, l.no)); continue; }
            const bool deeper = m_i < m_l.size() && m_l[m_i].indent > indent;
            const bool seq = m_i < m_l.size() && m_l[m_i].indent == indent
                             && m_l[m_i].text.startsWith('-');
            if (deeper) out.insert(key, block(m_l[m_i].indent));
            else if (seq) out.insert(key, sequence(indent));
            else out.insert(key, QVariant());
        }
        if (!m_bad && m_i < m_l.size() && m_l[m_i].indent > indent)
            bad(m_l[m_i].no, "indent");
        return out;
    }
    QVariant scalar(const QString &s, int no)
    {
        if (s.isEmpty()) return QString();
        const QChar f = s[0], e = s[s.size() - 1];
        if (f == '"' || f == '\'') {
            if (s.size() < 2 || e != f) { bad(no, "quote"); return {}; }
            return s.mid(1, s.size() - 2);
        }
        if (f == '{' || f == '[') {
            if (e != (f == '{' ? '}' : ']')) { bad(no, "multi-line flow style"); return {}; }
            QString in = s.mid(1, s.size() - 2).trimmed();
            QVariantMap map;
            QVariantList list;
            while (!in.isEmpty()) {
                const int k = findOutside(in, ',', false);
                const QString item = (k < 0 ? in : in.left(k)).trimmed();
                in = k < 0 ? QString() : in.mid(k + 1).trimmed();
                if (f == '[') { list << scalar(item, no); continue; }
                const int c = findOutside(item, ':', false);
                if (c < 0) { bad(no, "flow mapping"); return {}; }
                map.insert(scalar(item.left(c).trimmed(), no).toString(),
                           scalar(item.mid(c + 1).trimmed(), no));
            }
            return f == '{' ? QVariant(map) : QVariant(list);
        }
        if (f == '&' || f == '*' || f == '|' || f == '>' || f == '!') {
            bad(no, "unsupported YAML feature");
            return {};
        }
        return s;
    }

    QVector<Line> m_l;
    int  m_i = 0;
    bool m_bad = false;
    int  m_badLine = 0;
    QString m_why;
};

// ── 接続の向き付け ──────────────────────────────────────────────────────────
struct Pin {
    QString node, port;
    QString text() const { return port.isEmpty() ? node : node + QLatin1Char('.') + port; }
};
struct Edge { Pin a, b; };

// 表の書式は「素子.端子」なので、素子名の中のドットは置き換える
QString nodeName(QString s) { return s.trimmed().replace('.', '_'); }

// 素子の種類は部品名から推測し、長さはファイルにあるものだけを入れる
void addElement(const QString &name, const QString &component,
                const QMap<QString, double> &v, PhotonicNetlist &out)
{
    PhotonicElementRow r = pelem::guess(nodeName(name), component);
    const optics::PartKind k = pelem::kindOf(r.type);
    if (k == optics::PartKind::Waveguide) r.length_um = v.value(QStringLiteral("length"), r.length_um);
    if (k == optics::PartKind::Mzi) r.length_um = v.value(QStringLiteral("delta"), r.length_um);
    if (k == optics::PartKind::Unknown && !component.isEmpty())
        out.warnings << QStringLiteral("素子 %1 の種類 (%2) が分かりません。表で選んでください")
                            .arg(r.name, component);
    out.elements << r;
}

void finish(QVector<Edge> edges, const QVector<QPair<QString, Pin>> &ports,
            PhotonicNetlist &out)
{
    // 外部端子も 1 つの節として足す。素子と同じ名前なら区別する
    QSet<QString> names;
    for (const Edge &e : edges) names << e.a.node << e.b.node;
    for (const auto &p : ports) names << p.second.node;
    static const QRegularExpression inName(
        QStringLiteral("(^|_)(in|input|laser|src|source)\\d*(_|$)"),
        QRegularExpression::CaseInsensitiveOption);
    QStringList roots;
    int best = -1;
    for (const auto &p : ports) {
        QString n = nodeName(p.first);
        if (names.contains(n)) n += QStringLiteral("_port");
        edges.push_back({ Pin{ n, QString() }, p.second });
        if (best < 0 && inName.match(n).hasMatch()) best = roots.size();
        roots << n;
    }
    if (best > 0) roots.move(best, 0);
    if (!roots.isEmpty()) out.input = roots.first();

    QHash<QString, QVector<int>> at;
    QStringList order;
    for (int i = 0; i < edges.size(); ++i)
        for (const QString &n : { edges[i].a.node, edges[i].b.node }) {
            if (!at.contains(n)) order << n;
            at[n] << i;
        }
    // 入力から近い順に番号を付け、近い方 → 遠い方の向きにそろえる
    QHash<QString, int> depth;
    for (const QString &r : roots + order) {
        if (depth.contains(r) || !at.contains(r)) continue;
        depth.insert(r, 0);
        QStringList q{ r };
        for (int k = 0; k < q.size(); ++k) {
            const QString cur = q[k];
            for (int i : at.value(cur)) {
                const QString o = edges[i].a.node == cur ? edges[i].b.node
                                                         : edges[i].a.node;
                if (depth.contains(o)) continue;
                depth.insert(o, depth.value(cur) + 1);
                q << o;
            }
        }
    }
    for (Edge &e : edges)
        if (depth.value(e.a.node) > depth.value(e.b.node)) std::swap(e.a, e.b);
    std::stable_sort(edges.begin(), edges.end(), [&](const Edge &x, const Edge &y) {
        return depth.value(x.a.node) < depth.value(y.a.node);
    });
    for (const Edge &e : edges) {
        PhotonicNetRow r;
        r.from = e.a.text();
        r.to = e.b.text();
        r.wavelength = QString::fromUtf8("—");
        out.rows << r;
    }
}

// ── gdsfactory ──────────────────────────────────────────────────────────────
bool pinOf(const QVariant &v, Pin &p)
{
    const QString s = v.toString();
    const int c = s.lastIndexOf(',');
    if (c <= 0 || c + 1 >= s.size()) return false;
    p.node = nodeName(s.left(c));
    p.port = s.mid(c + 1).trimmed();
    return true;
}

bool fromTree(const QVariant &root, PhotonicNetlist &out, QString *err)
{
    QVariantMap m = root.toMap();
    if (!m.contains(QStringLiteral("instances")) && !m.isEmpty()) {
        // 階層つき: セル名 → ネットリスト。ほかから使われていない最初のもの
        QSet<QString> used;
        QStringList cells;
        for (auto it = m.cbegin(); it != m.cend(); ++it) {
            const QVariantMap c = it.value().toMap();
            if (!c.contains(QStringLiteral("instances"))) continue;
            cells << it.key();
            for (const QVariant &i : c.value(QStringLiteral("instances")).toMap())
                used << i.toMap().value(QStringLiteral("component")).toString();
        }
        for (const QString &c : cells)
            if (!used.contains(c)) { out.cell = c; break; }
        if (out.cell.isEmpty() && !cells.isEmpty()) out.cell = cells.first();
        if (cells.size() > 1)
            out.warnings << QStringLiteral("回路が %1 個あり、最上位の %2 を読みました")
                                .arg(cells.size()).arg(out.cell);
        m = m.value(out.cell).toMap();
    }
    if (!m.contains(QStringLiteral("instances"))) {
        if (err) *err = QStringLiteral("no 'instances' section");
        return false;
    }
    if (out.cell.isEmpty()) out.cell = m.value(QStringLiteral("name")).toString();
    const QVariantMap inst = m.value(QStringLiteral("instances")).toMap();
    out.instances = inst.size();
    for (auto it = inst.cbegin(); it != inst.cend(); ++it) {
        const QVariantMap i = it.value().toMap();
        const QVariantMap info = i.value(QStringLiteral("info")).toMap();
        const QVariantMap set = i.value(QStringLiteral("settings")).toMap();
        QMap<QString, double> v;           // gdsfactory の長さは μm
        const auto num = [&v](const QVariantMap &from, const char *key, const char *to) {
            bool ok = false;
            const double d = from.value(QString::fromLatin1(key)).toDouble(&ok);
            if (ok && !v.contains(QString::fromLatin1(to))) v[QString::fromLatin1(to)] = d;
        };
        num(info, "length", "length");
        num(set, "length", "length");
        num(set, "delta_length", "delta");
        addElement(it.key(), i.value(QStringLiteral("component")).toString(), v, out);
    }
    QVector<Edge> edges;
    int badPins = 0;
    auto add = [&](const QVariant &a, const QVariant &b) {
        Edge e;
        if (pinOf(a, e.a) && pinOf(b, e.b)) edges << e; else ++badPins;
    };
    for (const QVariant &n : m.value(QStringLiteral("nets")).toList())
        add(n.toMap().value(QStringLiteral("p1")), n.toMap().value(QStringLiteral("p2")));
    const QVariantMap conn = m.value(QStringLiteral("connections")).toMap();
    for (auto it = conn.cbegin(); it != conn.cend(); ++it) add(it.key(), it.value());
    for (const QVariant &r : m.value(QStringLiteral("routes")).toMap()) {
        const QVariantMap l = r.toMap().value(QStringLiteral("links")).toMap();
        for (auto it = l.cbegin(); it != l.cend(); ++it) add(it.key(), it.value());
    }
    QVector<QPair<QString, Pin>> ports;
    const QVariantMap pm = m.value(QStringLiteral("ports")).toMap();
    for (auto it = pm.cbegin(); it != pm.cend(); ++it) {
        Pin p;
        if (pinOf(it.value(), p)) ports << qMakePair(it.key(), p); else ++badPins;
    }
    if (badPins)
        out.warnings << QStringLiteral("「素子,端子」の形でない接続を %1 個読み飛ばしました")
                            .arg(badPins);
    finish(edges, ports, out);
    return true;
}

// ── SPICE 形式 (.spi) ───────────────────────────────────────────────────────
bool fromSpice(const QByteArray &text, PhotonicNetlist &out, QString *err)
{
    struct Inst { QString name, model; QStringList nets; double length_m; };
    struct Cell { QString name; QStringList ports; QVector<Inst> inst; };
    QStringList lines;
    for (QString s : QString::fromUtf8(text).split('\n')) {
        s = s.trimmed();
        if (s.isEmpty() || s.startsWith('*')) continue;
        if (s.startsWith('+') && !lines.isEmpty()) lines.last() += ' ' + s.mid(1);
        else lines << s;
    }
    static const QRegularExpression par(
        QStringLiteral("\\s+[\\w.:-]+\\s*=\\s*(\"[^\"]*\"|'[^']*'|\\[[^\\]]*\\]|\\S+)"));
    static const QRegularExpression ws(QStringLiteral("\\s+"));
    QVector<Cell> cells{ Cell() };             // 先頭 = .subckt の外
    QVector<int> stack{ 0 };
    for (const QString &l : lines) {
        const QStringList t = QString(l).replace(par, QStringLiteral(" "))
                                  .split(ws, Qt::SkipEmptyParts);
        if (t.isEmpty()) continue;
        const QString head = t[0].toLower();
        if (head == QLatin1String(".subckt") && t.size() > 1) {
            Cell c;
            c.name = t[1];
            c.ports = t.mid(2);
            cells << c;
            stack << cells.size() - 1;
        } else if (head == QLatin1String(".ends")) {
            if (stack.size() > 1) stack.removeLast();
        } else if (!head.startsWith('.') && t.size() >= 3) {
            // 長さは m (SPICE の接尾辞が付くことがある)
            static const QRegularExpression len(
                QStringLiteral("\\s(?:wg_)?length\\s*=\\s*\"?([-+.\\deE]+)([umn]?)\\b"));
            const QRegularExpressionMatch lm = len.match(l);
            const QString unit = lm.captured(2);
            const double scale = unit == "u" ? 1e-6 : unit == "n" ? 1e-9
                                 : unit == "m" ? 1e-3 : 1.0;
            bool ok = false;
            const double d = lm.captured(1).toDouble(&ok) * scale;
            cells[stack.last()].inst << Inst{ t[0], t.last(), t.mid(1, t.size() - 2),
                                              ok ? d : -1.0 };
        }
    }
    QSet<QString> used;
    for (const Cell &c : cells)
        for (const Inst &i : c.inst) used << i.model;
    int top = -1;
    for (int k = 0; k < cells.size(); ++k)     // 使われていない中で最も大きいもの
        if (!cells[k].inst.isEmpty() && (k == 0 || !used.contains(cells[k].name))
            && (top < 0 || cells[k].inst.size() > cells[top].inst.size()))
            top = k;
    if (top < 0) {
        if (err) *err = QStringLiteral("no element lines");
        return false;
    }
    const Cell &c = cells[top];
    out.cell = c.name;
    out.instances = c.inst.size();
    for (const Inst &i : c.inst) {
        QMap<QString, double> v;
        if (i.length_m >= 0.0) v[QStringLiteral("length")] = i.length_m * 1e6;
        addElement(i.name, i.model, v, out);
    }
    QHash<QString, QVector<Pin>> net;
    QStringList order;
    for (const Inst &i : c.inst)
        for (int k = 0; k < i.nets.size(); ++k) {
            if (!net.contains(i.nets[k])) order << i.nets[k];
            net[i.nets[k]] << Pin{ nodeName(i.name), QString::number(k + 1) };
        }
    QVector<Edge> edges;
    QVector<QPair<QString, Pin>> ports;
    int open = 0, shared = 0;
    for (const QString &p : c.ports)
        if (net.value(p).size() == 1) ports << qMakePair(p, net.value(p).first());
    for (const QString &n : order) {
        const QVector<Pin> &p = net[n];
        const bool ext = c.ports.contains(n);
        if (p.size() == 2 && !ext) edges << Edge{ p[0], p[1] };
        else if (p.size() == 1 && !ext) ++open;
        else if (p.size() + (ext ? 1 : 0) > 2) ++shared;
    }
    if (open)
        out.warnings << QStringLiteral("どこにもつながっていない端子が %1 個あります").arg(open);
    if (shared)
        out.warnings << QStringLiteral("3 つ以上の端子が共有するネット %1 個は、光の 1 対 1 の"
                                       "接続ではないので読み飛ばしました").arg(shared);
    out.warnings << QStringLiteral("この書式には端子の名前が無いので、並び順の番号で表しています");
    finish(edges, ports, out);
    return true;
}

} // namespace

bool PhotonicNetlistIO::parseYaml(const QByteArray &text, QVariant &out, QString *err)
{
    return Yaml().run(text, out, err);
}

bool PhotonicNetlistIO::parse(const QByteArray &text, PhotonicNetlist &out, QString *err)
{
    out = PhotonicNetlist();
    const QByteArray t = text.trimmed();
    static const QRegularExpression yaml(QStringLiteral("(^|\\n)\\s*instances:"));
    bool ok = false;
    if (t.startsWith('{')) {
        QJsonParseError e;
        const QJsonDocument d = QJsonDocument::fromJson(t, &e);
        if (d.isNull()) {
            if (err) *err = e.errorString();
            return false;
        }
        ok = fromTree(d.toVariant(), out, err);
    } else if (yaml.match(QString::fromUtf8(t)).hasMatch()) {
        QVariant v;
        ok = parseYaml(text, v, err) && fromTree(v, out, err);
    } else {
        ok = fromSpice(text, out, err);
    }
    if (ok && out.rows.isEmpty()) {
        if (err) *err = QStringLiteral("no connections");
        return false;
    }
    return ok;
}

bool PhotonicNetlistIO::load(const QString &path, PhotonicNetlist &out, QString *err)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (err) *err = f.errorString();
        return false;
    }
    return parse(f.readAll(), out, err);
}
