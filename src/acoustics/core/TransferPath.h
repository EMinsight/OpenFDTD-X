// TransferPath.h — 伝達経路解析 (TPA)。経路ごとの音圧を足し合わせ、どの経路が効いているかを分ける。Qt 非依存 / C++14。
//
// 経路 i の耳での音圧は p_i = H_i F_i (H は経路に単位の力を加えたときの耳の音圧 [Pa/N]、F は運転中に
// その経路に入る力 [N]、どちらも位相つき)。耳の音圧は p = Σ p_i。経路どうしは位相によって強め合いも
// 打ち消し合いもするので、レベルの大きさだけでは対策の順番は決まらない。ここでは次の 3 つを出す。
//   - 大きさ      |p_i|²
//   - 寄与の割合  Re(p_i p*) / |p|²    — 全経路の和が 1。負なら、その経路は音を打ち消している
//   - 除いたとき  |p − p_i|²           — その経路を断ったときの耳の音圧
// 複数の周波数にわたる値は、周波数ごとのエネルギーの和 (周波数の線どうしは相関しない)。
#pragma once
#include <complex>
#include <cstddef>
#include <vector>

namespace ofd {
namespace acoustics {
namespace tpa {

struct Part {
    double own_Pa2 = 0.0;
    double share = 0.0;
    double without_Pa2 = 0.0;
};

struct Result {
    bool valid = false;              // 経路が無い、行の長さが違う、有限でない値があるときは false
    double total_Pa2 = 0.0;
    std::vector<Part> parts;         // 経路の順
};

// pressure[経路][周波数の線] [Pa]。線 [first, last) の寄与を、線ごとの重み (エネルギー。空なら 1) を付けて合計する。
Result split(const std::vector<std::vector<std::complex<double>>> &pressure, std::size_t first, std::size_t last,
             const std::vector<double> &weight = std::vector<double>());

// 周波数の A 特性の重み (エネルギーの倍率。1 kHz で 1)
double aWeight(double frequency_Hz);

} // namespace tpa
} // namespace acoustics
} // namespace ofd
