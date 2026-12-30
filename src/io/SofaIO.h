// SofaIO.h — 測定した頭部伝達関数 (SOFA、AES69) の読み込み。
//
// 読むのは、時間応答 (FIR) の「SimpleFreeFieldHRIR」。中身は HDF5 (netCDF-4)。
//   /Data.IR [向き][耳][時間]、/Data.SamplingRate、/Data.Delay、/SourcePosition、
//   /ReceiverPosition (左右の区別)、/ListenerPosition・/ListenerView・/ListenerUp (頭の向き)
// 距離が何通りもあるファイルは、最も遠い距離だけを使う。
#pragma once
#include <QString>

#include "../acoustics/core/MeasuredHead.h"

namespace ofd {

enum class SofaProblem { None, NoHdf5, Unreadable, NotSofa, NotHeadResponse, Layout, TooLarge, Unusable };

struct SofaHead {
    acoustics::HeadImpulses impulses;
    double distance_m = 0.0;               // 使った音源の距離
    int    skipped = 0;                    // ほかの距離で使わなかった向きの数
};
SofaProblem readSofaHead(const QString &path, SofaHead *out);

} // namespace ofd
