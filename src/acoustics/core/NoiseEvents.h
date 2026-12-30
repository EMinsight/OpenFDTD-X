// NoiseEvents.h — 測定値・カタログ値から屋外騒音の評価量を求める定義式 (Qt 非依存 / C++14)。
//
// 列車や航空機のように 1 回ずつ通るものは、1 回の単発騒音暴露レベル L_AE (1 秒に
// まとめたエネルギー) と回数から、時間 T の等価騒音レベルになる:
//     L_Aeq,T = L_AE + 10·lg(n / T)          (T は秒)
#pragma once

namespace ofd {
namespace acoustics {
namespace events {

struct Level {
    bool   valid;
    double db;
    Level() : valid(false), db(0) {}
    explicit Level(double v) : valid(true), db(v) {}
};

// n 回の L_Aeq [dB]。回数・時間が正でないとき、値が有限でないときは valid = false
Level equivalentLevel(double laeDb, double count, double periodSeconds);

// 時間帯補正等価騒音レベル L_den [dB]。昼 7〜19 時、夕 19〜22 時 (+5 dB)、
// 夜 22〜翌 7 時 (+10 dB) の回数。1 日 1 回も無ければ valid = false
Level dayEveningNight(double laeDb, double nDay, double nEvening, double nNight);

// T 時間のうち hours だけ動く音源の、時間平均による補正 10·lg(hours / T) [dB] (0 以下)。
// hours が 0 以下・T を超えるなら valid = false
Level operatingTime(double hours, double periodHours);

// 同じ音源 n 台の増分 10·lg n [dB]。n < 1 なら valid = false
Level multipleSources(double count);

} // namespace events
} // namespace acoustics
} // namespace ofd
