// SoundSpeedCsv.h — 距離・深さごとの音速 (または水温と塩分) の表を CSV から読む。
//
// 列は見出しで決める (距離 / 深さ / 音速 / 水温 / 塩分、英語名でもよい)。見出しが無ければ
// 列の数で決める: 2 列 = 深さ・音速、3 列 = 距離・深さ・音速、4 列 = 距離・深さ・水温・塩分。
// 距離は km (見出しに m とあれば m)、深さは m。同じ距離の行を 1 つの断面にまとめる。
// 水温と塩分からの音速は K. V. Mackenzie, JASA 70, 807 (1981) の 9 項の式。
#pragma once
#include <QString>
#include <QVector>

#include "../core/Project.h"

namespace ofd {
namespace sspcsv {

enum class Error { None, Open, TooLarge, Columns, Number, Range, Depth, Speed, Water, Empty };

struct Result {
    QVector<SspSection> sections;                     // 距離の昇順、深さの昇順
    int   points = 0;
    bool  computed = false;                           // 音速を水温と塩分から求めた
    Error error = Error::None;
    int   line = 0;                                   // 誤りのあった行 (1 から)
};

Result parse(const QString &text);
Result load(const QString &path);

// 読んだ断面を設定へ入れる。最初の断面が音源の位置 (0 km) の断面になる
void apply(const Result &r, UnderwaterOpts *u);

double mackenzie(double temperature_C, double salinity, double depth_m);

} // namespace sspcsv
} // namespace ofd
