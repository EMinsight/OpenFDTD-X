// SofaIO.h — 測定した頭部伝達関数 (SOFA、AES69) の読み込みと、計算した室の応答の書き出し。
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

// ── 室の応答の書き出し (規約 SingleRoomSRIR 1.0) ─────────────────────────────
// 音源 1 つと受音点 1 つの組を 1 回の測定 (M) とし、受音の R 個のチャネルを並べる。中身は netCDF-4 として読める HDF5
struct SofaRoomTake {
    double source[3] = { 0, 0, 0 }, aim[3] = { 1, 0, 0 };      // 位置 [m] と、正面の向き (長さは問わない)
    double listener[3] = { 0, 0, 0 };
    double facing_deg = 0.0;                                   // 聞く向き。+x から反時計回り、水平
    const std::vector<std::vector<double>> *ir = nullptr;      // [チャネル][時間]。短いものは 0 で埋める
};
struct SofaRoomSet {
    enum Receiver { Omni, Ears, Ambisonics } receiver = Omni;  // Ears は左、右の順。Ambisonics は ACN の順
    double earRadius_m = 0.0, earAzimuth_deg = 90.0;           // 頭の中心から耳まで、正面から左の耳まで (Ears)
    double sampleRateHz = 0.0;
    double corner[2][3] = { { 0, 0, 0 }, { 0, 0, 0 } };        // 直方体の室の向かい合う角
    QString title, listener, comment;
    std::vector<SofaRoomTake> takes;
};
// 書けなければ false と理由。途中で失敗しても、前からあるファイルは残る
bool writeSofaRoom(const QString &path, const SofaRoomSet &set, QString *err);

} // namespace ofd
