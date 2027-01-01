// OceanFetch.h — 地点・範囲・年から、公開サーバー (ERDDAP) の取得 URL を組み立てる。通信はしない。
//
//   水深         NOAA CoastWatch の ETOPO 2022 (15 秒格子)。ESRI ASCII で受け取り、BathymetryIO が読む
//   水温・塩分   Ifremer の Argo フロートの実測。CSV で受け取り、ArgoCsv が読む
#pragma once
#include <QString>
#include <QUrl>

namespace ofd {
namespace oceanfetch {

constexpr int kFirstArgoYear = 1998;

struct Request {
    enum Kind { Bathymetry, Argo } kind = Bathymetry;
    double lat_deg = 0.0, lon_deg = 0.0;
    double half_km = 0.0;                 // 地点から四辺までの距離
    int    stride = 0;                    // 水深: 15 秒格子を何点おきに取るか (0 = 自動)
    int    yearFrom = 0, yearTo = 0;      // Argo: 両端の年を含む
    double maxPressure_dbar = 2000.0;     // Argo
};

struct Plan {
    QUrl    url;                          // 空 = 条件が範囲の外
    QString fileName;
    double  latMin = 0.0, latMax = 0.0, lonMin = 0.0, lonMax = 0.0;
    int     stride = 1;
    qint64  points = 0;                   // 水深: 受け取る格子点の数
    bool    clipped = false;              // 日付変更線か極で範囲を切った
};

Plan plan(const Request &r);

} // namespace oceanfetch
} // namespace ofd
