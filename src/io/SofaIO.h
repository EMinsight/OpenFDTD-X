// SofaIO.h — 測定した頭部伝達関数 (SOFA、AES69) の読み込み。
//
// 読むのは、時間応答 (FIR) の「SimpleFreeFieldHRIR」。中身は HDF5 (netCDF-4)。
//   /Data.IR [向き][耳][時間]、/Data.SamplingRate、/Data.Delay、/SourcePosition、
//   /ReceiverPosition (左右の区別)、/ListenerPosition・/ListenerView・/ListenerUp (頭の向き)
// 距離が何通りもあるファイルは、最も遠い距離を impulses に、ほかを距離ごとに分けて nearer に入れる。
#pragma once
#include <QString>

#include "../acoustics/core/MeasuredHead.h"

namespace ofd {

enum class SofaProblem { None, NoHdf5, Unreadable, NotSofa, NotHeadResponse, Layout, TooLarge, Unusable };

struct SofaHead {
    acoustics::HeadImpulses impulses;
    std::vector<acoustics::HeadImpulses> nearer;       // 遠い順。距離の差が 2 % までは同じ距離とみなす
    double distance_m = 0.0;               // impulses の音源の距離
};
SofaProblem readSofaHead(const QString &path, SofaHead *out);

} // namespace ofd
