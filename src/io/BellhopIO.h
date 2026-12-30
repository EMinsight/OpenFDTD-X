// BellhopIO.h — 水中音響カーネル bellhopcxx (bellhopcuda) の入力生成。
//
// UnderwaterTab / OceanEnvironmentTab の設定 (UnderwaterOpts) から
// BELLHOP の .env テキストを生成する。書式は bellhopcuda 同梱の
// test/in/DickinsB.env と BELLHOP マニュアルの ENVFIL 仕様に従う:
//   TITLE / FREQ / NMEDIA / SSPOPT / 底深度 + SSP 点列 / 底面半無限層 /
//   音源深度 / 受波器深度 / 受波器距離 / RunType / ビーム角 / STEP-ZBOX-RBOX
// 実行は Runner (Kernel::Bellhop) が `bellhopcxx <basename>` で行い、
// 結果は <basename>.prt (ログ) と <basename>.shd (TL 音場) に出る。
//
// 海底地形 (.bty): UnderwaterOpts::bathymetry が非空のとき、底面オプションを
// 'A~' にして BTYFIL を併せて書き出す。'~' (または '*') が
// bellhopcuda src/module/boundary.hpp の IsFile() 判定で、これが無いと
// .bty が置いてあっても **黙って読まれず平坦海底になる**。
//
// 音源ビームパターン (.sbp): UnderwaterOpts::sbpPattern が真のとき、
// 角度ごとの相対レベル [dB] の表を書き出し、.env の RunType 3 文字目を '*'
// にして読ませる (bellhopcuda src/module/sbp.hpp)。**既定は無効**で、その
// ときの .env は従来とバイト一致する。
//
// 海面の粗さ (.trc): .env の SIGMA は bellhopcxx が**読み捨てる**
// (include/bhc/structs.hpp "Read and echoed but never used")。粗さがあるときは、
// 角度ごとの反射係数の表を .trc に書き、SSPOPT の 2 文字目を 'F' にして読ませる。
// 粗さが無ければ書かず、.env は従来とバイト一致する。
//
// 距離で変わる音速 (.ssp): UnderwaterOpts::sspSections があるとき、SSPOPT の 1 文字目を
// 'Q' (Nx2D / 3D では 'H') にして、距離 × 深さの音速の表を .ssp に書く。.env の断面は
// 深さの並びとして要るだけで、音速は .ssp の値で上書きされる。無ければ従来とバイト一致する。
//
// 海面の形 (.ati): UnderwaterOpts::surfShape のとき、SSPOPT の 5 文字目を '~' にして、波の形を
// 距離と深さ (下向きが正) の並びで書く。カーネルは「海面が音速の断面より上に出る」と止まるので、
// 音速の断面をいちばん高い波の山まで延ばす。無ければ従来とバイト一致する。
#pragma once
#include <QString>
#include <QStringList>
#include <QVector>

#include "../acoustics/core/SeaSurface.h"
#include "../core/SourceDirectivity.h"

namespace ofd {

class Project;
struct UnderwaterOpts;
struct BathyPoint;

class BellhopIO {
public:
    // .env テキストを生成する。設定が不足していても実行可能な既定値で
    // 埋める (SSP が 2 点未満なら等速 1500 m/s の 2 点プロファイル)。
    static QString envText(const Project &p);
    // rx を渡すと、受波器をその 1 点だけにする (到達の計算をやり直すとき)
    struct Receiver { double depth_m = 0.0, range_km = 0.0; };
    static QString envText(const UnderwaterOpts &u, const Receiver *rx = nullptr);

    // <dir>/<base>.env と、それが参照する .bty / .sbp / .trc / .ssp / .ati を書く。
    // removeStale なら、要らない付随ファイルが残っていれば消す (実行フォルダー用)。
    // log には書いた付随ファイルを 1 行ずつ足す
    static bool writeCase(const UnderwaterOpts &u, const QString &dir, const QString &base,
                          const Receiver *rx, bool removeStale, QString *err, QStringList *log = nullptr);

    // ── 方位方向の広がり (Nx2D / 3D) ────────────────────────────────────
    // カーネルへ渡す次元。0=2D 1=Nx2D 2=3D。TL を計算しないモード (射線・
    // 固有線・到達時間) では 0 — GUI が 3D の結果を読めるのは TL だけなので。
    static int propagation(const UnderwaterOpts &u);
    // 受波する方位の数 (奇数、3 以上) と、3D で射出する方位の数 (奇数)
    static int bearingCount(const UnderwaterOpts &u);
    static int bearingRays(const UnderwaterOpts &u);
    // 上下方向の射線の数。0 (自動) のときはカーネルと同じ式で見積もる
    static int elevationRays(const UnderwaterOpts &u);

    // .bty (BTYFIL) テキスト。地形断面が空なら空文字列を返す
    // (呼び出し側はその場合ファイルを書かない)。
    static QString btyText(const Project &p);

    // 地形断面を距離の昇順に整え、欠測・陸域・重複を除いたもの
    static QVector<BathyPoint> track(const UnderwaterOpts &u);

    // .sbp (音源ビームパターン) テキスト。無効なら空文字列を返す。
    static QString sbpText(const Project &p);
    static QString btyText(const UnderwaterOpts &u);
    static QString sbpText(const UnderwaterOpts &u);

    // 距離ごとの断面を、共通の深さ (海面〜海底の最深点) にそろえた表。断面が無ければ空
    struct SspField {
        QVector<double> range_km;                  // 先頭は 0
        QVector<double> depth_m;                   // 先頭は 0 (波の形があれば山の高さ、負)、末尾は bottomDepth()
        QVector<double> c_mps;                     // [距離 × 深さ]
        bool isValid() const { return range_km.size() >= 2; }
        double at(qsizetype ir, qsizetype iz) const { return c_mps[ir * depth_m.size() + iz]; }
    };
    static SspField sspField(const UnderwaterOpts &u);
    // .ssp テキスト。距離で変わらなければ空文字列を返す
    static QString sspText(const UnderwaterOpts &u);

    // .trc (海面の反射係数の表) テキスト。粗さが無ければ空文字列を返す。
    static QString trcText(const UnderwaterOpts &u);
    // 粗い海面の、鏡面方向へそろって返る反射の大きさ exp(−2 (kσ sin θ)²)。
    // θ は海面から測った角度、k = 2πf/c (c は海面の音速)。Rayleigh / Kirchhoff の近似
    static double surfaceReflection(const UnderwaterOpts &u, double grazing_deg);

    // ── 海面の形 ────────────────────────────────────────────────────────
    static bool surfaceShaped(const UnderwaterOpts &u);        // 波の形を入れる計算か
    // 形にする最短の波長 [m]。自動なら、音の波長の 10 倍と、計算する距離 / 1000 の長いほう。
    // 指定した値も、点の数が多くなりすぎる長さより短くはしない
    static double shortestWave(const UnderwaterOpts &u);
    static acoustics::sea::State seaState(const UnderwaterOpts &u);
    // 海面の位置 (range_km, depth_m: 下向きが正)。間隔は最短の波長の 1/8 (うねりは波長の 1/32)。入れないなら空
    static QVector<BathyPoint> surfaceTrack(const UnderwaterOpts &u);
    static double surfaceCrest(const UnderwaterOpts &u);       // いちばん高い山の高さ [m] (0 以上)
    static QString atiText(const UnderwaterOpts &u);

    // 実行ケース名 (FILEROOT)。.env / .bty / .prt / .shd の共通ベース名。
    static QString caseName(const Project &p);

    // ── 設定 → .env の値 (タブの表示と selftest が共有する純関数) ─────────
    // 海面の RMS 粗さ σ [m] = 有義波高 Hs / 4。波の形を入れるときは、形にしなかった短い波の分だけ。
    // 「鏡面」を選んでいる (既定) か「粗さによる損失」が外れていれば 0。
    static double surfaceSigma(const UnderwaterOpts &u);
    // 射出角の扇 [deg]。指向性を選ぶと ±ビーム幅/2 と交差させる。
    // ただし .sbp を渡すときは**絞らない** (パターンが重み付けを持つ)。
    static void beamAngles(const UnderwaterOpts &u, double *a1, double *a2);
    // .sbp を書き出すか (指向パターンが有効で、無指向でなく、幅が正)。
    static bool patternEnabled(const UnderwaterOpts &u);
    // 指向性の選択 → パターンの形 (1=ガウス開口 2=一様励振の直線開口)。
    static dir::Shape patternShape(const UnderwaterOpts &u);
    // SSPOPT 文字列。体積吸収 (Thorp) を選ぶと 4 文字目 'T' が付き、
    // 海面に粗さがあると 2 文字目が 'V' (真空) から 'F' (.trc の表) になる。
    static QString sspOption(const UnderwaterOpts &u);
    // 底の深さ [m] — SSP の最深点 (2 点未満なら既定 100 m) と地形断面の
    // 最深点の大きい方。.env の RD / 底面層 / ZBOX と 3D シーンの海が
    // **同じ値**を使うための純関数。
    static double bottomDepth(const UnderwaterOpts &u);
    // 音源深度 [m]。0 指定なら自動 (底の 10%、1 m 以上・底より 1 m 上)。
    static double sourceDepth(const UnderwaterOpts &u);
};

} // namespace ofd
