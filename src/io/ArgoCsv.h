// ArgoCsv.h — ERDDAP から CSV で取得した Argo フロートの実測 (水温・塩分) を読み、地点の平均の断面にする。
//
// 列は 1 行目の名前で決める (platform_number, cycle_number, time, latitude, longitude, pres, temp, psal。
// *_qc があれば、品質が 1 (良) か 2 (おそらく良) の値だけを使う)。2 行目は単位。
// 深さは圧力と緯度から P. M. Saunders, J. Phys. Oceanogr. 11, 573 (1981) の式で求める。
#pragma once
#include <QString>
#include <QVector>

namespace ofd {
namespace argocsv {

struct Sample { double depth_m, temp_C, sal_psu; };

// 1 回の浮上で測った断面 (深さの昇順)
struct Cast {
    QString id;                           // フロート・サイクル・時刻
    int     year = 0, month = 0;
    double  lat_deg = 0.0, lon_deg = 0.0;
    QVector<Sample> samples;
};

bool looksLikeArgo(const QString &path);  // 1 行目の列名だけで判定する

// 読めなければ空。読めた断面のうち、使える点が 2 つに満たないものは入れない
QVector<Cast> parse(const QByteArray &csv);
QVector<Cast> load(const QString &path);

double depthFromPressure(double pressure_dbar, double lat_deg);

struct Mean {
    QVector<Sample> samples;              // 渡した深さごと
    int    casts = 0;                     // 平均に入れた断面
    int    yearFrom = 0, yearTo = 0;
    double deepest_m = 0.0;               // 実測のある最も深いところ。これより下は、そこの水温と塩分のまま
};

// 渡した断面を、渡した深さ (昇順) で平均する。断面が 1 つも無ければ casts = 0
Mean average(const QVector<Cast> &casts, const QVector<double> &depths_m);

} // namespace argocsv
} // namespace ofd
