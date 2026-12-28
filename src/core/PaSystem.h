// PaSystem.h — 拡声用スピーカーの配置・指向性・エイミングと、客席の STI / 直接音
//
// 位置はホールの寸法から決める (メイン L/R、センター C、フロントフィル F、ディレイタワー T)。
// 指向性・エイミング・ゲイン・入切は AcousticOpts::PaSettings で変えられる。設定が無ければ無指向・0 dB。
#pragma once
#include <QString>
#include <QVector>

#include "../acoustics/core/SpeakerPolar.h"
#include "RoomAcoustics.h"

namespace ofd {

struct AcousticOpts;
struct AcousticSourceRow;

struct PaSpeaker {
    QString id;                    // L / R / C / F / T
    QString kindKey;               // 種別の I18n キー
    double  pos[3] = { 0, 0, 0 };
    double  gainDb = 0;            // 正面のレベル。基準音源 (無指向・0 dB) に対する
    bool    on = false;
    int     designRcv = 0;         // 設計受音点 (P1..P4 のインデックス)
    double  az = 0, el = 0;        // エイミング [°]。方位は +x (客席の奥) が 0 で +y が正、仰角は上が正
    bool    directional = false;
    acoustics::SpeakerBand band;   // 評価する帯域の指向性
    // 点 q の向きの、正面に対するレベル [dB]
    double  directivityDb(const double q[3]) const;
};

namespace pa {

// 解析受音点 P1..P4 (室の寸法に対する割合。高さは 1.2 m)
extern const double kReceiver[4][2];
void receiver(const AcousticOpts &a, int i, double out[3]);

// 評価する帯域: −1 = 中音域 (500 Hz と 1 kHz の平均)、0〜5 = 125〜4k Hz
QVector<PaSpeaker> layout(const AcousticOpts &a, int band = -1);
// 点 q を向く方位・仰角
void aimAt(PaSpeaker *s, const double q[3]);

// 点 q の指標。直接音だけのレベル [dB] (基準音源の 10 m が 0 dB) も返す
roomac::SeatMetrics seat(const QVector<PaSpeaker> &sp, const double q[3], double T, double V, double *directDb = nullptr);

// 客席の面 (x: 0.10L〜0.95L、y: 0.08W〜0.92W、高さ 1.2 m) の格子
const int kRows = 12, kColumns = 16;
struct Seats {
    bool valid = false;            // 有効なスピーカーがあり、残響時間が決まる
    QVector<double> sti, directDb; // [行 x 列]。行は舞台側から
    double stiMean = 0, stiStd = 0;
    double stiLow = 0;             // 低いほうから 10 % の席の平均
    double directMean = 0, directStd = 0;
    // 自動エイミングで比べる値。低い席が同じくらいなら、全体の平均が高いほうを選ぶ
    double score() const { return stiLow + 0.05 * stiMean; }
};
Seats seats(const AcousticOpts &a, const QVector<PaSpeaker> &sp, int band = -1);

// 指向性のあるスピーカーの向きを、Seats::score() が最も高くなるように決める。L と R は、設定が同じなら左右対称に
// 動かす。良くならなければ向きは変えない。対象のスピーカーの数を返す (指向性のある有効なものが無ければ 0)
int optimiseAim(const AcousticOpts &a, QVector<PaSpeaker> *sp, int band = -1);

// ── 音源モデリングの指向性 (AcousticOpts::SourceDirectivity) ──
// 一次指向性 a + (1 − a)·cosθ の a。0〜4 = 無指向・カーディオイド・スーパーカーディオイド・ハイパーカーディオイド・双指向
extern const double kFirstOrder[5];
// 測定値を選んでいて、その測定値が無ければ ok = false (無指向を返す)
acoustics::SpeakerBand sourceBand(const AcousticOpts &a, double centreHz, bool *ok = nullptr);
// 音源リストの 1 行の、点 q の向きの正面に対するレベル [dB]。向きが読めないか、形が決まらない (バイポーラ) なら ok = false で 0。
// 垂直面は z 軸を含む面 (向きが z 軸に沿うときは x 軸を含む面)
double sourceGainDb(const AcousticSourceRow &row, const acoustics::SpeakerBand &directional, const double q[3], bool *ok);

} // namespace pa
} // namespace ofd
