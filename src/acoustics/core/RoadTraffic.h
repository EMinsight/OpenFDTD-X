// RoadTraffic.h — 交通量から道路の音の強さを求める (Qt 非依存 / C++14)。
//
// 車 1 台の A 特性音響パワーレベルを
//     L_WA = a + b·lg V + C      (V は速度 [km/h])
// とする。a・b は車種ごとの係数、C は路面などの補正で、どれも利用者が原典
// (ASJ RTN-Model など) から入れる。このコードは係数を持たない。
//
// 1 時間に N 台が速さ V で通る道路は、1 m あたりの音響パワーが
//     W' = Σ (N_c / 3600 / V) · 10^(L_WA,c / 10)      (V は [m/s])
// の線音源になる。まっすぐで無限に長い道路から距離 r の L_Aeq は、反射する地面の
// 上の半空間への放射として  L_W' − 10·lg(2r)。
#pragma once

namespace ofd {
namespace acoustics {
namespace road {

// 係数 a・b。has = false は「未入力」。
struct Coefficients {
    bool   has;
    double a, b;
    Coefficients() : has(false), a(0), b(0) {}
    Coefficients(double a_, double b_) : has(true), a(a_), b(b_) {}
};

struct Traffic {
    double perHour;        // 1 時間の台数 (小型車 + 大型車)
    double heavyPct;       // 大型車混入率 [%]
    double speedKmh;       // 速度 [km/h]
    double correctionDb;   // C [dB]
    Coefficients light, heavy;
    Traffic() : perHour(0), heavyPct(0), speedKmh(0), correctionDb(0) {}
};

struct Source {
    bool   valid;
    double lightDb;        // 小型車 1 台の L_WA [dB] (小型車が走らないとき 0)
    double heavyDb;        // 大型車 1 台の L_WA [dB] (大型車が走らないとき 0)
    double linePowerDb;    // L_W' [dB re 1 pW/m]
    double levelAt1mDb;    // 無限に長い道路から 1 m の L_Aeq [dB]
    Source() : valid(false), lightDb(0), heavyDb(0), linePowerDb(0), levelAt1mDb(0) {}
};

// 台数・速度が正でない、混入率が 0〜100 の外、走る車種の係数が無い → valid = false。
// 混入率 0 % なら大型車の、100 % なら小型車の係数は要らない。
Source roadSource(const Traffic &t);

// 1 日の台数から、昼間 (6〜22 時、16 時間) か夜間 (8 時間) の 1 時間平均の台数。
// dayPct は 1 日のうち昼間に通る割合 [%]。値が作れない入力は 0。
double perHour(double perDay, double dayPct, bool night);

} // namespace road
} // namespace acoustics
} // namespace ofd
