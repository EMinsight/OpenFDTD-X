// ArrReader.h — BELLHOP の到達ファイル (<ケース名>.arr) の読み取りと、
// 受信波形の計算 (acoustics/core/ArrivalChannel) への受け渡し。
//
// 「計算モード = 到達時間」(RunType 'A') で実行すると、bellhopcxx は受波器
// ごとの到達を ASCII で書き出す (bellhopcuda src/mode/arr.cpp WriteOutArrivals)。
// 2D の並びは:
//
//   '2D'
//   freq0
//   NSz  Sz[0..NSz-1]
//   NRz  Rz[0..NRz-1]          … [m]
//   NRr  Rr[0..NRr-1]          … [m] (.env は km だが実行時に m へ変換される)
//   音源ごと: maxn
//     受波器ごと (深度 iz → 距離 ir): narr
//       到達ごと: a  phase[deg]  delay_re[s]  delay_im[s]
//                 SrcDeclAngle  RcvrDeclAngle  NTopBnc  NBotBnc
//
// 到達は「振幅・位相・遅延」の組なので、受信波形を作れる (acoustics/core/ArrivalChannel)。
#pragma once
#include <QString>
#include <QVector>

#include "../acoustics/core/ArrivalChannel.h"

namespace ofd {

// 到達 1 本
struct ArrArrival {
    double amp = 0.0;           // 振幅 (絶対値)
    double phaseDeg = 0.0;      // 位相 [deg]
    double delayS = 0.0;        // 到達時刻 (複素遅延の実部) [s]
    double delayImagS = 0.0;    // 複素遅延の虚部 (吸収媒質)
    double srcAngleDeg = 0.0;   // 射出角
    double rcvAngleDeg = 0.0;   // 到来角
    int    nTop = 0, nBot = 0;  // 海面・海底の反射回数
};

// .arr のヘッダ (受波器格子)
struct ArrHeader {
    double freqHz = 0.0;
    QVector<double> sz;   // 音源深度 [m]
    QVector<double> rz;   // 受波器深度 [m]
    QVector<double> rr;   // 受波器距離 [m]
};

class ArrReader {
public:
    // ヘッダ (周波数と受波器格子) だけを読む
    static bool readHeader(const QString &path, ArrHeader &out,
                           QString *err = nullptr);

    // 受波器 1 点 (深度 index iz, 距離 index ir) の到達列を取り出す。
    // 巨大なファイル (受波器 101×201 で 140 MB 級) になるため全体は
    // 保持せず、目的の受波器まで読み飛ばす。
    static bool readArrivals(const QString &path, int iz, int ir,
                             ArrHeader &header, QVector<ArrArrival> &out,
                             QString *err = nullptr);

    // 受信波形の計算の入力にする。海水の吸収は、遅延の虚部から実行した周波数での値を求める
    static acoustics::ChannelRun channelRun(const ArrHeader &header, const QVector<ArrArrival> &arrivals);
};

} // namespace ofd
