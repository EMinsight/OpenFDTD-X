// ClockEmission.h — クロックの高調波が基板の線路とケーブルから出す放射の見積り
//                   (Qt 非依存 / C++17)
//
// EMC タブの「放射源」。FDTD を回す前に、限度値を越えそうな高調波と、線路と
// ケーブルのどちらが効いているかを知るための式で、試験の代わりにはならない。
//
//   波形    台形波 (立ち上がり = 立ち下がり)。n 次の波高値は
//           2·I·D·|sinc(nD)|·|sinc(n·tr/T)|、sinc(x) = sin(πx)/(πx)
//   線路    往復の 2 本の電流 (間隔 s、長さ L)。E = 60·I·G(L)·2sin(πs/λ)/r。
//           小さいループでは η₀k²·I·L·s/(4πr) に一致する
//   ケーブル  コモンモード電流。E = 60·I·G(L)/r。短い線では μ₀·f·I·L/(2r)
//   G(L)    短い線は一様な電流とみなして πL/λ。λ/2 を越えたら、端で 0 になる
//           定在波の電流の、最大の向きの値 (半波長ダイポールで 1)
//
// 電流はどれも波高値で、電界は実効値 (受信機の読み) にして返す。自由空間の
// 遠方界。グランド反射は em/RadiatedEmission の groundEnhancement を足す。
// 基準面の広がり、隣の配線、筐体の共振は入っていない。
#ifndef OFD_EM_CLOCKEMISSION_H
#define OFD_EM_CLOCKEMISSION_H

#include <vector>

namespace ofd {
namespace em {

struct ClockSource {
    double freq_Hz = 100e6;
    double current_A = 20e-3;   // low から high までの振れ幅
    double rise_s = 1e-9;       // 0 → 100 % の立ち上がり時間
    double duty = 0.5;          // 半分の高さで測った high の割合

    // 使えない値なら false (立ち上がりが high / low の時間より長い、など)
    bool valid() const;
};

// n 次高調波の波高値 [A]
double clockHarmonic(const ClockSource &c, int n);

// 上の G(L)。length / lambda ≤ 0 なら 0
double wireRadiationFactor(double length_m, double lambda_m);

struct ClockEmissionSetup {
    ClockSource clock;
    bool   board = true;
    double traceLength_m = 0.05;
    double traceGap_m = 0.2e-3;      // 信号線と戻り電流の間隔
    bool   enclosure = false;        // 基板を開口のある筐体に入れる
    double slitLength_m = 0.05;      // 開口の最長寸法
    int    slitCount = 1;
    bool   cable = true;
    double cableLength_m = 1.0;
    double cableCurrent_A = 5e-6;    // 基本波のコモンモード電流。高次はクロックと同じ比
    double distance_m = 3.0;
};

struct HarmonicLevel {
    int    n = 0;
    double freq_Hz = 0.0;
    double board_uVm = 0.0;
    double cable_uVm = 0.0;
    double total_uVm = 0.0;          // 同じ位相で足した上限
};

// 1..count 次。入力が使えなければ空
std::vector<HarmonicLevel> clockEmission(const ClockEmissionSetup &s, int count);

} // namespace em
} // namespace ofd

#endif // OFD_EM_CLOCKEMISSION_H
