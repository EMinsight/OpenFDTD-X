#include "OceanFetch.h"

#include <algorithm>
#include <cmath>

namespace ofd {
namespace oceanfetch {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kKmPerDeg = 6371.0 * kPi / 180.0;    // BathymetryIO と同じ球
constexpr double kCell = 1.0 / 240.0;                 // 15 秒
constexpr double kEdge = 0.5 * kCell;                 // 端の格子点は ±(180 - 半セル)・±(90 - 半セル)
constexpr double kAutoPoints = 2.0e6;

QString num(double v) { return QString::number(v, 'f', 4); }

// 35.25 → 35.25N。ファイル名に使う
QString tag(double v, char plus, char minus)
{
    return QString::number(std::fabs(v), 'f', 2) + QLatin1Char(v < 0 ? minus : plus);
}
} // namespace

Plan plan(const Request &r)
{
    Plan p;
    const bool site = std::isfinite(r.lat_deg) && std::isfinite(r.lon_deg) && std::fabs(r.lat_deg) < 90.0
                      && std::fabs(r.lon_deg) <= 180.0 && r.half_km > 0.0 && std::isfinite(r.half_km);
    if (!site) return p;
    const double dLat = r.half_km / kKmPerDeg;
    const double dLon = dLat / std::max(0.01, std::cos(r.lat_deg * kPi / 180.0));
    const double latEnd = 90.0 - kEdge, lonEnd = 180.0 - kEdge;
    p.latMin = std::max(-latEnd, r.lat_deg - dLat);
    p.latMax = std::min(latEnd, r.lat_deg + dLat);
    p.lonMin = std::max(-lonEnd, r.lon_deg - dLon);
    p.lonMax = std::min(lonEnd, r.lon_deg + dLon);
    p.clipped = r.lat_deg - dLat < -latEnd || r.lat_deg + dLat > latEnd || r.lon_deg - dLon < -lonEnd || r.lon_deg + dLon > lonEnd;

    const QString where = QStringLiteral("%1_%2_%3km").arg(tag(r.lat_deg, 'N', 'S'), tag(r.lon_deg, 'E', 'W'))
                              .arg(r.half_km, 0, 'f', 0);
    QString text;
    // [ ] < > は % で符号化しないと受け取らないサーバーがある
    if (r.kind == Request::Bathymetry) {
        const double cells = (p.latMax - p.latMin) / kCell * ((p.lonMax - p.lonMin) / kCell);
        p.stride = r.stride > 0 ? r.stride : std::max(1, int(std::ceil(std::sqrt(cells / kAutoPoints))));
        const auto count = [&p](double span) { return qint64(span / kCell / p.stride) + 1; };
        p.points = count(p.latMax - p.latMin) * count(p.lonMax - p.lonMin);
        if (count(p.latMax - p.latMin) < 2 || count(p.lonMax - p.lonMin) < 2) return p;
        const auto axis = [&p](double lo, double hi) {
            return QStringLiteral("%5B(") + num(lo) + QStringLiteral("):") + QString::number(p.stride) + QStringLiteral(":(")
                   + num(hi) + QStringLiteral(")%5D");
        };
        text = QStringLiteral("https://coastwatch.pfeg.noaa.gov/erddap/griddap/ETOPO_2022_v1_15s.esriAscii?z")
               + axis(p.latMin, p.latMax) + axis(p.lonMin, p.lonMax);
        p.fileName = QStringLiteral("etopo2022_%1_%2s.asc").arg(where).arg(15 * p.stride);
    } else {
        if (r.yearFrom < kFirstArgoYear || r.yearTo < r.yearFrom || !(r.maxPressure_dbar > 0.0)) return p;
        const auto limit = [](const char *name, const char *op, const QString &v) {
            return QLatin1Char('&') + QLatin1String(name) + QLatin1String(op) + v;
        };
        const char *ge = "%3E=", *le = "%3C=", *lt = "%3C";
        text = QStringLiteral("https://erddap.ifremer.fr/erddap/tabledap/ArgoFloats.csv?"
                              "platform_number,cycle_number,time,latitude,longitude,pres,temp,psal,pres_qc,temp_qc,psal_qc")
               + limit("time", ge, QStringLiteral("%1-01-01T00:00:00Z").arg(r.yearFrom))
               + limit("time", lt, QStringLiteral("%1-01-01T00:00:00Z").arg(r.yearTo + 1))
               + limit("latitude", ge, num(p.latMin)) + limit("latitude", le, num(p.latMax))
               + limit("longitude", ge, num(p.lonMin)) + limit("longitude", le, num(p.lonMax))
               + limit("pres", le, QString::number(r.maxPressure_dbar, 'f', 0));
        p.fileName = QStringLiteral("argo_%1_%2-%3_%4dbar.csv").arg(where).arg(r.yearFrom).arg(r.yearTo)
                         .arg(r.maxPressure_dbar, 0, 'f', 0);
    }
    p.url = QUrl::fromEncoded(text.toLatin1(), QUrl::TolerantMode);
    return p;
}

} // namespace oceanfetch
} // namespace ofd
