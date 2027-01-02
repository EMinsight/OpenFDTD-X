#include "ArgoCsv.h"

#include <QFile>
#include <QHash>
#include <QStringList>
#include <algorithm>
#include <cmath>

namespace ofd {
namespace argocsv {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kTopGap_m = 20.0;                    // 最も浅い点がこれより深い断面は、海面の値が分からない
constexpr qint64 kMaxBytes = 400ll * 1024 * 1024;

QStringList fields(const QByteArray &line)
{
    QStringList f = QString::fromLatin1(line).split(QLatin1Char(','));
    for (QString &s : f) s = s.remove(QLatin1Char('"')).trimmed();
    return f;
}

enum Column { Platform, Cycle, Time, Lat, Lon, Pres, Temp, Sal, PresQc, TempQc, SalQc, Columns };
const char *const kNames[Columns] = { "platform_number", "cycle_number", "time", "latitude", "longitude",
                                      "pres", "temp", "psal", "pres_qc", "temp_qc", "psal_qc" };

bool findColumns(const QStringList &head, int *at)
{
    for (int c = 0; c < Columns; ++c) at[c] = int(head.indexOf(QLatin1String(kNames[c])));
    return std::all_of(at, at + PresQc, [](int i) { return i >= 0; });
}
} // namespace

double depthFromPressure(double p, double lat_deg)
{
    const double s = std::sin(lat_deg * kPi / 180.0);
    return (1.0 - (5.92e-3 + 5.25e-3 * s * s)) * p - 2.21e-6 * p * p;
}

bool looksLikeArgo(const QString &path)
{
    QFile f(path);
    int at[Columns];
    return f.open(QIODevice::ReadOnly) && findColumns(fields(f.readLine(4096)), at);
}

QVector<Cast> parse(const QByteArray &csv)
{
    QVector<Cast> casts;
    int at[Columns];
    bool head = false;
    QHash<QString, int> index;
    for (qsizetype from = 0; from < csv.size();) {
        qsizetype to = csv.indexOf('\n', from);
        if (to < 0) to = csv.size();
        const QStringList f = fields(csv.mid(from, to - from));
        from = to + 1;
        if (!head) {
            if (!findColumns(f, at)) return {};
            head = true;
            continue;
        }
        if (f.size() <= *std::max_element(at, at + Columns)) continue;
        double v[Columns] = {};
        bool ok = true;
        for (int c : { Lat, Lon, Pres, Temp, Sal }) {
            bool isNumber = false;
            v[c] = f[at[c]].toDouble(&isNumber);
            ok = ok && isNumber && std::isfinite(v[c]);   // 単位の行と NaN はここで落ちる
        }
        for (int c : { PresQc, TempQc, SalQc })
            ok = ok && (at[c] < 0 || f[at[c]] == QLatin1String("1") || f[at[c]] == QLatin1String("2"));
        const QString time = f[at[Time]];
        const int year = time.left(4).toInt(), month = time.mid(5, 2).toInt();
        if (!ok || v[Pres] < 0.0 || std::fabs(v[Lat]) > 90.0 || year <= 0 || month < 1 || month > 12) continue;
        const QString id = f[at[Platform]] + QLatin1Char('/') + f[at[Cycle]] + QLatin1Char('/') + time;
        auto it = index.constFind(id);
        if (it == index.constEnd()) {
            it = index.insert(id, int(casts.size()));
            casts.push_back({ id, year, month, v[Lat], v[Lon], {} });
        }
        casts[*it].samples.push_back({ depthFromPressure(v[Pres], v[Lat]), v[Temp], v[Sal] });
    }
    for (Cast &c : casts) {
        std::stable_sort(c.samples.begin(), c.samples.end(), [](const Sample &a, const Sample &b) { return a.depth_m < b.depth_m; });
        c.samples.erase(std::unique(c.samples.begin(), c.samples.end(),
                                    [](const Sample &a, const Sample &b) { return a.depth_m == b.depth_m; }), c.samples.end());
    }
    casts.erase(std::remove_if(casts.begin(), casts.end(), [](const Cast &c) { return c.samples.size() < 2; }), casts.end());
    return casts;
}

QVector<Cast> load(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > kMaxBytes) return {};
    return parse(f.readAll());
}

Mean average(const QVector<Cast> &casts, const QVector<double> &depths)
{
    Mean m;
    QVector<const Cast *> use;
    for (const Cast &c : casts) {
        if (c.samples.size() < 2 || c.samples.first().depth_m > kTopGap_m) continue;
        use.push_back(&c);
        m.yearFrom = m.casts ? std::min(m.yearFrom, c.year) : c.year;
        m.yearTo = std::max(m.yearTo, c.year);
        m.deepest_m = std::max(m.deepest_m, c.samples.last().depth_m);
        ++m.casts;
    }
    if (use.isEmpty()) return m;
    for (const double wanted : depths) {
        const double z = std::min(wanted, m.deepest_m);
        double t = 0.0, s = 0.0;
        int n = 0;
        for (const Cast *c : use) {
            const QVector<Sample> &a = c->samples;
            if (z > a.last().depth_m) continue;           // この断面はここまで測っていない
            const auto hi = std::lower_bound(a.begin(), a.end(), z, [](const Sample &x, double d) { return x.depth_m < d; });
            if (hi == a.begin()) {
                t += a.first().temp_C;
                s += a.first().sal_psu;
            } else {
                const Sample &lo = *(hi - 1);
                const double w = (z - lo.depth_m) / (hi->depth_m - lo.depth_m);
                t += lo.temp_C + w * (hi->temp_C - lo.temp_C);
                s += lo.sal_psu + w * (hi->sal_psu - lo.sal_psu);
            }
            ++n;
        }
        m.samples.push_back({ wanted, t / n, s / n });    // z ≤ deepest_m なので n ≥ 1
    }
    return m;
}

} // namespace argocsv
} // namespace ofd
