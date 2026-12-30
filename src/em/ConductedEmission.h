// ConductedEmission.h — スイッチング電源が電源線に出す雑音の見積り (Qt 非依存 / C++17)
//
// EMC タブの「伝導エミッション」。フィルタの定数を決める前に、限度値までの余裕と、
// ノーマルモードとコモンモードのどちらが効くかを知るための式。
//
//   波形     電流も電圧も台形波 (em/ClockEmission の clockHarmonic)
//   AMN      1 線あたり 50 Ω ∥ jω·50 µH (CISPR 16-1-2 の 50 Ω/50 µH V 型回路網)
//   ノーマル   入力コンデンサ (容量 + ESR + ESL) に流れる電流が作る電圧が、Ldm を通って
//            2 線の AMN に半分ずつ出る
//   コモン    スイッチ節点の電圧が、大地への浮遊容量 Cp を通して流す電流。Y コンデンサで
//            戻り、残りが Lcm を通って 2 線の AMN に同じ大きさで出る
//
// フィルタ部品は理想 (巻線の容量・コアの周波数特性・部品どうしの結合なし) なので、
// 数 MHz より上は実際より小さく出る。電流は波高値、結果は実効値。
#ifndef OFD_EM_CONDUCTEDEMISSION_H
#define OFD_EM_CONDUCTEDEMISSION_H

#include "ClockEmission.h"
#include "EmcStandards.h"

#include <complex>
#include <vector>

namespace ofd {
namespace em {

struct ConverterNoise {
    double freq_Hz = 100e3;          // 10 kHz 以上 (受信機の 9 kHz 帯域に 1 本ずつ入る)
    double rise_s = 50e-9;
    double duty = 0.4;
    double current_A = 1.0;          // 入力コンデンサに流れるパルス電流の振れ幅
    double voltage_V = 325.0;        // スイッチ節点の電圧の振れ幅
    double strayC_F = 50e-12;        // スイッチ節点と大地の間の容量
    // 入力コンデンサ
    double cx_F = 0.47e-6, esr_ohm = 20e-3, esl_H = 10e-9;
    // フィルタ (0 = 無し)
    double ldm_H = 0.0;              // 2 線を合わせた値
    double lcm_H = 0.0;
    double cy_F = 0.0;               // 1 線あたり

    bool valid() const;
};

struct ConductedLevel {
    int    n = 0;
    double freq_Hz = 0.0;
    double dm_uV = 0.0, cm_uV = 0.0; // AMN の 1 線の読み (実効値)
    double total_uV = 0.0;           // 同じ位相で足した上限
    double cmCurrent_uA = 0.0;       // 2 線を合わせたコモンモード電流 (電流プローブの読み)
};

std::complex<double> amnImpedance(double freq_Hz);

// fMin〜30 MHz に入る高調波。入力が使えなければ空
std::vector<ConductedLevel> conductedEmission(const ConverterNoise &s, double fMin_Hz);

// 交流電源ポートの限度値 [dBµV] (CISPR 32 の Class A / B。FCC §15.107 も同じ値)。
// 0.15〜30 MHz の外は false。境目の周波数では低い方
bool conductedLimits(emc::EmClass c, double freq_MHz, double *qp, double *av);

} // namespace em
} // namespace ofd

#endif // OFD_EM_CONDUCTEDEMISSION_H
