// OutdoorLevel.h — 屋外騒音タブが計算した受音点の騒音 (防音・遮音設計タブの外壁・窓へ渡す)
#pragma once
#include <QVector>

namespace ofd {

struct OutdoorLevel {
    bool valid = false;
    int source = 0;              // 音源の種別 (0 道路 / 1 鉄道 / 2 工場 / 3 風車 / 4 航空機)
    double level_dBA = 0.0;      // octave_dB があれば、その 6 つの帯域だけの合計
    QVector<double> octave_dB;   // 125 Hz〜4 kHz、A 特性をかける前。帯域ごとに計算していなければ空
    double distance_m = 0.0, height_m = 0.0;
};

} // namespace ofd
