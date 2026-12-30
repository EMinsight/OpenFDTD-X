// SoundSpeedCsv.cpp
#include "SoundSpeedCsv.h"

#include <QFile>
#include <QRegularExpression>
#include <QStringList>
#include <algorithm>
#include <cmath>

namespace ofd {
namespace sspcsv {

namespace {
enum Column { Range, Depth, Speed, Temperature, Salinity, Columns };

QStringList cells(const QString &line)
{
    QStringList out;
    if (line.contains(',') || line.contains('\t') || line.contains(';'))
        out = line.split(QRegularExpression(QStringLiteral("[,;\t]")));
    else
        out = line.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    for (QString &s : out) s = s.trimmed().remove('"');
    while (!out.isEmpty() && out.last().isEmpty()) out.removeLast();
    return out;
}

// 見出しの 1 語 → 列。分からなければ −1
int columnOf(const QString &name)
{
    const QString s = name.toLower();
    const auto any = [&s](std::initializer_list<const char *> words) {
        for (const char *w : words)
            if (s.contains(QString::fromUtf8(w))) return true;
        return false;
    };
    const QString bare = s.section(QRegularExpression(QStringLiteral("[^a-z]")), 0, 0);
    if (any({ "距離", "range", "dist" }) || bare == QLatin1String("r")) return Range;
    if (any({ "水温", "温度", "temp" }) || bare == QLatin1String("t")) return Temperature;
    if (any({ "塩分", "sal", "psu" }) || bare == QLatin1String("s")) return Salinity;
    if (any({ "音速", "speed", "sound", "velocity" }) || bare == QLatin1String("c")) return Speed;
    if (any({ "深", "depth" }) || bare == QLatin1String("z")) return Depth;
    return -1;
}

bool inMetres(const QString &name)
{
    return QRegularExpression(QStringLiteral("([\\[(/_ ]|^)m([\\])]|$)")).match(name.toLower()).hasMatch();
}
} // namespace

double mackenzie(double T, double S, double D)
{
    return 1448.96 + 4.591 * T - 5.304e-2 * T * T + 2.374e-4 * T * T * T + 1.340 * (S - 35.0)
         + 1.630e-2 * D + 1.675e-7 * D * D - 1.025e-2 * T * (S - 35.0) - 7.139e-13 * T * D * D * D;
}

Result parse(const QString &text)
{
    Result r;
    const auto fail = [&r](Error e, int line) {
        r.sections.clear();
        r.points = 0;
        r.error = e;
        r.line = line;
        return r;
    };
    int at[Columns] = { -1, -1, -1, -1, -1 };
    double rangeScale = 1.0;
    int count = 0, lineNo = 0;                        // count = 列の数 (最初のデータか見出しで決まる)
    const QStringList lines = QString(text).remove(QChar(0xfeff)).split(QRegularExpression(QStringLiteral("\r\n|\r|\n")));
    for (const QString &raw : lines) {
        ++lineNo;
        const QString line = raw.trimmed();
        if (line.isEmpty() || line.startsWith('#') || line.startsWith('!') || line.startsWith(QLatin1String("//"))) continue;
        const QStringList c = cells(line);
        if (count == 0) {
            bool number = false;
            c.value(0).toDouble(&number);
            if (!number) {                            // 見出し
                for (int i = 0; i < c.size(); ++i) {
                    const int k = columnOf(c[i]);
                    if (k < 0) continue;
                    if (at[k] >= 0) return fail(Error::Columns, lineNo);
                    at[k] = i;
                    if (k == Range && inMetres(c[i])) rangeScale = 1e-3;
                }
                if (at[Depth] < 0 || (at[Speed] < 0 && (at[Temperature] < 0 || at[Salinity] < 0)))
                    return fail(Error::Columns, lineNo);
                count = *std::max_element(at, at + Columns) + 1;
                continue;
            }
            if (c.size() == 2) { at[Depth] = 0; at[Speed] = 1; }
            else if (c.size() == 3) { at[Range] = 0; at[Depth] = 1; at[Speed] = 2; }
            else if (c.size() == 4) { at[Range] = 0; at[Depth] = 1; at[Temperature] = 2; at[Salinity] = 3; }
            else return fail(Error::Columns, lineNo);
            count = int(c.size());
        }
        double v[Columns] = { 0.0, 0.0, 0.0, 0.0, 0.0 };
        if (c.size() < count) return fail(Error::Columns, lineNo);
        for (int k = 0; k < Columns; ++k) {
            if (at[k] < 0) continue;
            bool ok = false;
            v[k] = c[at[k]].toDouble(&ok);
            if (!ok || !std::isfinite(v[k])) return fail(Error::Number, lineNo);
        }
        v[Range] *= rangeScale;
        if (!(v[Range] >= 0.0 && v[Range] <= 2.0e4)) return fail(Error::Range, lineNo);
        if (!(v[Depth] >= 0.0 && v[Depth] <= 1.2e4)) return fail(Error::Depth, lineNo);
        if (at[Speed] < 0) {
            if (!(v[Temperature] >= -4.0 && v[Temperature] <= 45.0 && v[Salinity] >= 0.0 && v[Salinity] <= 45.0))
                return fail(Error::Water, lineNo);
            v[Speed] = mackenzie(v[Temperature], v[Salinity], v[Depth]);
            r.computed = true;
        } else if (!(v[Speed] >= 1000.0 && v[Speed] <= 2000.0)) {
            return fail(Error::Speed, lineNo);
        }
        qsizetype i = 0;
        while (i < r.sections.size() && std::fabs(r.sections[i].range_km - v[Range]) >= 1e-3) ++i;
        if (i == r.sections.size()) r.sections.push_back({ v[Range], {} });
        r.sections[i].points.push_back({ v[Depth], v[Speed] });
        ++r.points;
    }
    if (r.points == 0) return fail(Error::Empty, 0);
    std::sort(r.sections.begin(), r.sections.end(),
              [](const SspSection &a, const SspSection &b) { return a.range_km < b.range_km; });
    for (SspSection &s : r.sections)
        std::stable_sort(s.points.begin(), s.points.end(),
                         [](const SSPPoint &a, const SSPPoint &b) { return a.depth_m < b.depth_m; });
    return r;
}

Result load(const QString &path)
{
    Result r;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) { r.error = Error::Open; return r; }
    if (f.size() > 32 * 1024 * 1024) { r.error = Error::TooLarge; return r; }
    return parse(QString::fromUtf8(f.readAll()));
}

void apply(const Result &r, UnderwaterOpts *u)
{
    if (r.sections.isEmpty()) return;
    const SspSection &first = r.sections.first();
    u->ssp = first.points;
    if (u->ssp.size() == 1) {                         // 1 点だけの断面は、深さによらず一定
        const SSPPoint only = u->ssp.first();
        u->ssp = { { 0.0, only.c_mps }, { only.depth_m > 0.0 ? only.depth_m : 100.0, only.c_mps } };
    }
    u->sspSections = r.sections;
    // 断面が 1 つなら距離によらず一様。最初の断面が 0 km でなければ、そこまでは一定とみなす
    if (r.sections.size() == 1) u->sspSections.clear();
    else if (!(first.range_km > 0.0)) u->sspSections.removeFirst();
}

} // namespace sspcsv
} // namespace ofd
