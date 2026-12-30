// SpeakerPolar.h — スピーカーの指向性 (水平・垂直の測定値、または公称の指向角)。Qt 非依存 / C++14
//
// 測定値は、水平面と垂直面の角度ごとの周波数特性。面の外の向きは、2 つの面の値を
//   L(θ,φ) = cos²φ·L_H(±θ) + sin²φ·L_V(±θ)      (θ = 正面からの角、φ = 正面まわりの角)
// で補う (単位は dB)。2 つの面の上では測定値そのものになる。斜めの向きの実測の代わりにはならない。
//
// 角度は正面が 0°。水平は左 (上から見て反時計回り) が正、垂直は上が正。
#pragma once
#include <string>
#include <vector>

#include "AcousticError.h"

namespace ofd {
namespace acoustics {

struct SpeakerPolar {
    std::vector<double> freqHz;                    // 昇順
    struct Plane {
        std::vector<double> angle_deg;             // 昇順。−180〜180
        std::vector<double> db;                    // [角度 x 周波数]。測ったままのレベル
    };
    Plane horizontal, vertical;                    // vertical が空なら、正面の軸のまわりに対称とみなす
    bool operator==(const SpeakerPolar &o) const {
        return freqHz == o.freqHz && horizontal.angle_deg == o.horizontal.angle_deg && horizontal.db == o.horizontal.db
            && vertical.angle_deg == o.vertical.angle_deg && vertical.db == o.vertical.db;
    }
};

// 中身の検査。parse… の結果と、ファイルから読み戻したものに使う。空なら問題なし
std::string polarProblem(const SpeakerPolar &p);

// 表の CSV (カンマ・セミコロン・タブ・空白区切り)。1 行目が見出しで
//   angle, 125, 250, 1k, …         水平だけ
//   plane, angle, 125, 250, …      1 列目が H か V
// 0° 以上の角度しか無い面は、左右 (上下) 対称とみなす。0〜360° の角度は −180〜180° に直す
AcousticResult<SpeakerPolar> parsePolarTable(const std::string &text);

// 角度ごとの周波数特性のファイル (FRD: 1 行に 周波数 dB [位相]) の組。角度と面はファイル名から読む
// ("… hor 30", "…_V-10", "… 45.frd")。1/3 オクターブ帯域のエネルギー平均にまとめる
struct ResponseFile { std::string name, text; };
bool polarAngleFromName(const std::string &name, bool *vertical, double *angle_deg);
AcousticResult<SpeakerPolar> parsePolarResponses(const std::vector<ResponseFile> &files);

// 正面の周波数特性 [dB] (測ったままのレベル)
std::vector<double> polarOnAxis(const SpeakerPolar &p);

// 1 つの帯域の指向性。正面が 0 dB
struct SpeakerBand {
    std::vector<double> h, v;                      // −180〜180° を 1° ごと
    double q;                                      // 指向係数 (正面の強さ / 全方向の平均)
    // true なら、2 つの面の間は「方位の形 h x 仰角の形 v」の積 (ラインアレイの要素)。v は正面側だけを使う
    bool separable;
    SpeakerBand();                                 // 無指向 (h と v は空、q = 1)
    // dir はスピーカーから見た向き (x = 正面、y = 左、z = 上)。長さは任意
    double gainDb(const double dir[3]) const;
    // 正面から −drop dB まで下がる角の全幅 [°]。下がらなければ 360
    double coverage_deg(bool vertical, double drop = 6.0) const;
};
// 測定値から。オクターブ帯域 [f/√2, f√2] のエネルギー平均 (測った範囲の外は端の値)
SpeakerBand bandFromPolar(const SpeakerPolar &p, double centreHz);
// 公称の指向角 (−6 dB の全幅 [°]) から。−6·(2θ/指向角)² dB、下限は −20 dB
SpeakerBand bandFromCoverage(double horizontal_deg, double vertical_deg);

// ── 寸法から計算する指向性。オクターブ帯域 [f/√2, f√2] のエネルギー平均で、下限は −60 dB ──
// 一次指向性 |a + (1 − a)·cosθ|。周波数によらない
SpeakerBand bandFromFirstOrder(double a);
// 広い壁に埋めた円形ピストン |2J₁(ka·sinθ)/(ka·sinθ)|。壁の後ろへは出ない (指向係数は低い周波数で 2)。
// 指向係数は 1/Q = [1 − J₁(2ka)/ka]/(ka)² の帯域平均
SpeakerBand bandFromPiston(double diameter_m, double centreHz, double soundSpeed = 343.0);
// 縦に長い音源 (ラインアレイの 1 台): 垂直は高さ height の一様な直線音源 |sin x/x| (x = πf·height·sin(仰角)/c)、
// 水平は公称の指向角 (−6 dB の全幅)。方位と仰角の積とみなす
SpeakerBand bandFromLineElement(double height_m, double horizontal_deg, double centreHz, double soundSpeed = 343.0);

// 帯域ごとの指向性を parsePolarTable が読む表 (plane, angle, 周波数 …) にする。1° ごと、正面が 0 dB
std::string polarTableText(const std::vector<double> &centreHz, const std::vector<SpeakerBand> &bands);

} // namespace acoustics
} // namespace ofd
