// Project.h — top-level data model.
//
// One Project holds everything the GUI edits. Tabs are *views* of this model;
// when the user clicks Compute we serialize Project to a .ofd file (compatible
// with the original OpenFDTD kernel) plus a .ofdx JSON sidecar carrying the
// extension-domain settings, then hand both to Runner.
#pragma once

#include <optional>
#include <cmath>
#include <QMap>
#include <QObject>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <limits>
#include "Domain.h"
#include "Material.h"
#include "Geometry.h"
#include "Source.h"
#include "MeshAxis.h"
#include "PostOpts.h"
#include "../acoustics/core/SpeakerPolar.h"

namespace ofd {

// ── 全般タブ (solver / abc / pbc / frequency) ───────────────────────────────
struct GeneralOpts {
    QString title;
    int     maxiter = 3000;
    int     nout    = 50;
    double  converg = 1e-3;

    int     abc = 0;          // 0 = Mur-1st, 1 = PML
    int     pmlL = 5;         // PML layers
    double  pmlM = 2.0;       // PML order m
    double  pmlR0 = 1e-5;     // PML reflection coefficient

    bool    pbcX = false, pbcY = false, pbcZ = false;

    double  f1min = 2e9, f1max = 3e9;  int f1div = 10;  // frequency1 [Hz]
    double  f2min = 3e9, f2max = 3e9;  int f2div = 0;   // frequency2 [Hz]
    bool    hasF1 = true, hasF2 = true;  // false = key absent in loaded file

    double  dt = 0;           // timestep   (0 = auto)
    double  tw = 0;           // pulsewidth (0 = auto)
    double  rfeed = 0;        // feed resistance correction
    int     plot3dgeom = 0;
};

// ── 光ドメイン拡張 (.ofdx) ──────────────────────────────────────────────────
enum class OpticalSolver { FDTD, RCWA, BPM, FMM };
enum class OpticalMode { BPF, Waveguide, Ring, MZI, Metasurface, PhC, NF2FF, SParam };

// RCWA 層スタックの 1 層。OpenRCWA の `rcwalayer = <eps1r> <eps2r> <fill>
// <thickness[m]> [<eps1i> <eps2i> [<fill_y>]]` に 1:1 対応する
// (OpenRCWA/sol/input_data.c)。GUI は nm で保持し、.ofd 書き出し時に ×1e-9 で
// m へ換算する。先頭と末尾の層は半無限層として扱われ、厚みはカーネルで無視される。
// 1 周期内で eps1 が矩形 [0, fill·Λx] × [0, fill_y·Λy] を占め、残りが eps2。
// 虚部 (eps1i / eps2i) は損失 (exp(−iωt) なので正)。fill_y < 1 は 2D 格子。
// 追加メンバは既定値のままなら .ofd / .ofdx の出力を変えない。
struct RcwaLayer {
    double eps1 = 1.0;         // 格子の材質1の比誘電率の実部
    double eps2 = 1.0;         // 格子の材質2の比誘電率の実部
    double fill = 0.5;         // x 方向のフィルファクタ [0,1]
    double thickness_nm = 0;   // 厚み [nm] (≥ 0、半無限層は 0)
    double eps1i = 0.0;        // eps1 の虚部 (≥ 0 = 損失)
    double eps2i = 0.0;        // eps2 の虚部 (≥ 0 = 損失)
    double fill_y = 1.0;       // y 方向のフィルファクタ [0,1] (1 = y 一様 = 1D)
};

// RCWA 層の材料の分散 (Lorentz 極 1 つ)。OpenRCWA の
// `rcwadispersion = <layer> <side> <einf> <ae> <be> <ce>` に 1:1 対応する。
//   eps(ω) = einf + Σ ae² / (ce² − ω² − i·be·ω)   [ω, ae, be, ce: rad/s]
// 同じ (layer, side) の複数極は加算され、einf は最後の極の値が使われる。
// 分散を与えた材料では RcwaLayer の静的な誘電率はカーネルで使われない。
struct RcwaPole {
    int    layer = 1;          // 層番号 (rcwaLayerList の 1 始まりの添字)
    int    side = 1;           // 1 = eps1, 2 = eps2
    double einf = 1.0;
    double ae_rad_s = 0.0;     // 振動子強度 (Drude ならプラズマ周波数 ωp)
    double be_rad_s = 0.0;     // 減衰 (≥ 0。Drude なら衝突周波数 γ)
    double ce_rad_s = 0.0;     // 共鳴周波数 (≥ 0。Drude なら 0)
};

// RCWA 層の断面の円・楕円・矩形 (1 形状)。OpenRCWA の
//   rcwashape = <layer> circle  <cx[m]> <cy[m]> <r[m]>
//   rcwashape = <layer> ellipse <cx[m]> <cy[m]> <rx[m]> <ry[m]>
//   rcwashape = <layer> rect    <cx[m]> <cy[m]> <wx[m]> <wy[m]>   (全幅)
// に 1:1 対応する (GUI は nm で保持し、書き出し時に ×1e-9 で m へ換算)。
// 形状を 1 つ以上持つ層は、形状の和集合の内側が ε1・外側が ε2 になり、
// RcwaLayer の fill / fill_y は使われない。形状は周期で折り返す (中心が端の
// 円は隣の周期にも出る)。2D 格子専用で、先頭/末尾の半無限層には置けない。
struct RcwaShape {
    int    layer = 2;          // 層番号 (rcwaLayerList の 1 始まりの添字、2..N−1)
    bool   ellipse = false;    // false = 円 (半径 rx_nm、ry_nm は使わない)
    bool   rect = false;       // true = 矩形 (ellipse は見ない)。
                               // rx_nm / ry_nm は半径ではなく全幅 wx / wy
    double cx_nm = 0.0;        // 中心 [nm] (周期内の座標。範囲外は周期で折り返す)
    double cy_nm = 0.0;
    double rx_nm = 100.0;      // 半径 [nm] (円の半径 / 楕円の x 半径 / 矩形の全幅 wx)
    double ry_nm = 100.0;      // 楕円の y 半径 / 矩形の全幅 wy [nm]
    double angle_deg = 0.0;    // 矩形の回転 [deg] (中心のまわりの反時計回り)。円・楕円は使わない
};

// レンズ面テーブルの 1 行 (レンズエディタタブ / 光解析タブが共有する)。
// 数値も文字列で持つ — 本家の Zemax 風テーブルと同じく "Infinity" や "-" を
// そのまま表現し、利用者が打った通りに往復させるため。
struct LensSurfaceRow {
    bool    enabled = true;
    QString type;      // OBJ / STD / STO / ASP / BIN / EVN / HOL / FRE / IMG
    QString R;         // 曲率半径 [mm] ("Infinity" 可)
    QString thick;     // 厚さ [mm]
    QString glass;     // ガラス名 / AIR / -
    QString semiD;     // 有効半径 [mm]
    QString conic;     // コーニック定数
    QString comment;
    // 最適化で曲率半径を動かしてよい面か。**既定は false = 印なし** で、
    // 1 面も印が無いときは「曲率が有限な面すべて」を変数にする従来動作。
    // 既定のままなら .ofdx にキーごと出さない (追加のみ / 出力はバイト不変)。
    bool    variable = false;

    bool operator==(const LensSurfaceRow &o) const {
        return enabled == o.enabled && type == o.type && R == o.R
            && thick == o.thick && glass == o.glass && semiD == o.semiD
            && conic == o.conic && comment == o.comment
            && variable == o.variable;
    }
    bool operator!=(const LensSurfaceRow &o) const { return !(*this == o); }
};

// 面テーブルの既定値 (Cooke triplet)。プロジェクトに面データが無いときに
// 表示するもので、**保存はしない** (既定のままなら .ofdx は 1 バイトも
// 増えない)。レンズエディタ・光解析タブ・selftest が共有する。
QVector<LensSurfaceRow> defaultLensSurfaces();

struct OpticalOpts {
    OpticalSolver solver = OpticalSolver::FDTD;
    OpticalMode   mode   = OpticalMode::BPF;
    double  lambdaMin = 1500.0;   // nm
    double  lambdaMax = 1600.0;
    int     lambdaDiv = 201;

    // RCWA
    int     rcwaNx = 11, rcwaNy = 11;   // Fourier orders
    double  rcwaPeriodX = 600.0, rcwaPeriodY = 600.0;  // nm
    int     rcwaLayers = 8;
    // orcwa へ渡す実際の層スタック。既定は空 = 従来どおり rcwalayer 行を
    // 出力しない (rcwaLayers は GUI 上の「層分割数」で意味が異なるため、
    // 後方互換のため残す — 改名も削除もしない)。
    QVector<RcwaLayer> rcwaLayerList;
    // 2D 格子 (rcwaNy / rcwaPeriodY を orcwa へ渡す)。既定 false = 従来どおり
    // `rcwa = <Nx> <Λx>` だけを書く。いずれかの層が fill_y < 1 なら 2D が
    // 必要なので、このフラグに関わらず 2D で書き出す。
    bool rcwa2d = false;
    // 層の材料の分散 (rcwadispersion 行)。既定は空 = 出力しない。
    QVector<RcwaPole> rcwaPoles;
    // RCWA / FMM の入射角 [deg] (rcwaincidence 行)。θ は法線からの角度
    // (−90 < θ < 90)、φ は入射面の方位で、入射側の横波数は
    // k0·n·sinθ·(cosφ, sinφ)。**FDTD の平面波 (Project::planewave()) とは別の
    // 設定**: planewave の θ φ は波が「来る」方向 (横波数の向きが逆、既定
    // θ = 90°) で意味が違う。既定 0 / 0 = 法線入射 (行を書かない)。
    double rcwaTheta_deg = 0.0;
    double rcwaPhi_deg = 0.0;
    // 結果を見るときの直線偏光の角度 [deg] (0 = TM (p)、90 = TE (s))。orcwa は TE / TM の
    // 両方を解くので .ofd には書かない (tabs/GratingPolarizationPanel)
    double rcwaPsi_deg = 0.0;
    // 層の断面の円・楕円・矩形 (rcwashape 行)。既定は空 = 出力しない。形状が
    // あれば 2D 格子で書き出す (rcwaNeeds2D)。
    QVector<RcwaShape> rcwaShapes;
    // 形状の層の格子の 1 軸あたりのセル数 (rcwaraster 行、4..1024)。
    // 既定 64 はカーネルの既定と同じで、行を書かない。
    int rcwaRaster = 64;

    // 順次光学系の面テーブル (レンズエディタタブ)。**空 = 既定の設計例**
    // (defaultLensSurfaces())。利用者が編集したときだけ中身が入り、
    // .ofdx の "optical.lens.surfaces" へ書かれる (空なら書かない)。
    QVector<LensSurfaceRow> lensSurfaces;

    // BPM
    int     bpmAlgorithm = 0;     // 0=FFT, 1=FDM, 2=Wide-Angle Padé, 3=同 (x, y を分離しない)
    double  bpmDz = 50.0;         // nm
    double  bpmRefIndex = 1.45;
    int     bpmInputMode = 0;     // 0=TE0, 1=TE1, 2=TM0, 3=Gaussian
    // 上の設定を obpm のキー (wideangle / polarization / refindex / launch / evdamp) として
    // .ofd に書くか。既定は書かない = 従来と同じ .ofd。書くときは、読み込んだファイルにあった
    // 同じキーの行 (extraLines) を置き換える
    bool    bpmToKernel = false;
    bool    bpmAutoIndex = true;        // 参照屈折率を obpm に決めさせる (refindex を書かない)
    int     bpmPolarization = 0;        // 0=スカラー, 1=半ベクトル x, 2=同 y, 3=完全ベクトル
    double  bpmPolAngle_deg = 0.0;      // 完全ベクトルの入射の偏波角 (0=x, 90=y)
    double  bpmEvdamp = 0.0;            // エバネッセント成分の減衰 0〜1 (広角 = 2 とは併用不可)

    // FMM
    int     fmmHarmonics = 15;
    bool    fmmLiRules = true;

    // BPF
    double  bpfBandMin = 1540.0, bpfBandMax = 1560.0;  // nm
    double  bpfQ = 10000.0;
    // BPF 設計目標 (挿入損失 / 阻止域減衰) — .ofdx "bpf" への追加キー
    double  bpfIL_dB = 0.5;          // 挿入損失 IL [dB]
    double  bpfStop_dB = 40.0;       // 阻止域減衰 [dB]

    // Ring
    double  ringRadius_um = 5.0;
    double  ringGap_nm = 200.0;
    bool    ringThruPort = true;     // スルーポート出力
    bool    ringDropPort = true;     // ドロップポート出力

    // ── 光解析モード別設定 (.ofdx "optical" への追加キー。カーネル入力
    //    (.ofd) には出力しない — 設計目標 / 解析対象の記録として保存する) ──
    // 導波路モード解析 (解くモードの選択と目標損失)
    bool    wgTE0 = true, wgTE1 = false;   // TE モード
    bool    wgTM0 = false, wgTM1 = false;  // TM モード
    double  wgLoss_dBcm = 0.3;             // 損失 [dB/cm]
    // 矩形の導波路の断面 (導波路・リング・MZI の計算で共通。.ofdx には既定から変えたときだけ書く)
    double  wgWidth_nm = 450.0, wgHeight_nm = 220.0;
    QString wgCore = QStringLiteral("Si"), wgClad = QStringLiteral("SiO2");
    // MZI 干渉計
    double  mziDeltaL_um = 50.0;     // アーム長差 ΔL [μm]
    bool    mziThermo = true;        // 位相シフタ: 熱光学
    bool    mziElectro = false;      // 位相シフタ: 電気光学
    // メタサーフェス
    double  metaPeriod_nm = 400.0;   // 格子周期 [nm]
    int     metaShape = 0;           // 0=Pillar 1=Hole 2=Cross
    int     metaPhase = 0;           // 0=等位相 (flat lens) 1=偏向 2=渦光 (OAM)
    // ナノ構造の寸法 [nm] (.ofdx には既定から変えたときだけ書く)
    double  metaDiameter_nm = 200.0; // 柱 / 穴の直径
    double  metaCrossL_nm = 300.0;   // 十字の腕の長さ (端から端まで)
    double  metaCrossW_nm = 100.0;   // 十字の腕の幅
    // 位相ライブラリの掃引範囲 (円の直径 / 十字の腕の長さ)
    double  metaSweepFrom_nm = 100.0;
    double  metaSweepTo_nm   = 300.0;
    int     metaSweepPoints  = 9;
    // 位相設計 (core/MetaDesign)。種類は metaPhase
    double  metaAperture_um = 20.0;  // 円形開口の直径
    double  metaFocal_um    = 50.0;  // レンズの焦点距離
    double  metaAngle_deg   = 15.0;  // 偏向角
    int     metaCharge      = 1;     // 渦光のトポロジカルチャージ
    // フォトニック結晶
    int     phcLattice = 0;          // 0=三角格子 1=正方格子 2=ハニカム
    double  phcA_nm = 430.0;         // 格子定数 a [nm]
    double  phcRoverA = 0.30;        // 穴半径 r/a (無次元)
    double  phcNCircle = 1.0;        // 屈折率 (円の中 / 外)。バンド構造の計算に使う
    double  phcNBack   = 3.4;
    bool    phcBand = true;          // 以前のチェック。値はファイルの互換のためだけに持つ
    bool    phcDefect = false;       // 同上 (欠陥モード)
    double  phcDefectR = 0.0;        // 欠陥の円の半径 r/a (0 = 抜く)
    double  phcLineR = 0.0;          // 導波路にする 1 列の円の半径 r/a (0 = 抜く)
    double  phcLineW = 1.0;          // その列を挟む両側の列の間隔 (元の結晶の何倍か)
    // 薄い板の実効屈折率を求めるための板 (結晶の計算には上の phcNCircle / phcNBack を使う)
    double  phcSlabCore = 3.476, phcSlabTop = 1.0, phcSlabBottom = 1.0;   // 屈折率
    double  phcSlabThick_nm = 220.0, phcSlabLambda_nm = 1550.0;
    int     phcSlabPol = 0;          // 0 = H 偏光 (板の TE)、1 = E 偏光 (TM)
    // 導波路を FDTD の形状にするとき (core/PhcScene)
    bool    phcFdtdSlab = false;     // true = 厚みのある板、false = 高さ方向に一様
    bool    phcFdtdBend = false;     // true = 途中で曲げる (四角格子 90°、三角格子 60°)
    bool    phcFdtdCavity = false;   // true = 導波路ではなく、中央の円を 1 つ変えた共振器 (半径 phcDefectR)
    int     phcFdtdCavityCount = 1;      // 共振器で変える円の数 (x 方向に並ぶ。奇数)
    double  phcFdtdCavityShift = 0.0;    // その両隣の円を外側へずらす量 [a]
    double  phcFdtdCornerR = 0.0;    // 曲がりの角の円の半径 r/a (0 = 変えた列と同じ)
    double  phcFdtdCornerShift = 0.0;   // 角の円を曲がりの外側へずらす量 [a]
    int     phcFdtdLength = 16;      // 導波路の長さ [周期] (偶数)
    int     phcFdtdRows = 5;         // 導波路の片側の列の数
    int     phcFdtdCells = 20;       // a あたりのセル数
    // 近接場/遠方場変換 (ofd_post 連携は未実装 — 設定の保存のみ)
    int     nfffSurface = 0;               // 変換面 0=直方体 1=球面
    double  nfffDistance_lambda = 1000.0;  // 観測距離 [λ]
    // S パラメータ抽出 (Touchstone 出力は未実装 — 設定の保存のみ)
    int     spPorts = 2;             // ポート数
    int     spPortIn = 1;            // S21 の入力ポート番号 (1 始まり)
    int     spPortOut = 2;           // S21 の出力ポート番号 (1 始まり)
    bool    spS11 = true, spS21 = true;    // 抽出する成分
    bool    spPhase = true;          // 位相情報を含む
    bool    spGroupDelay = false;    // 群遅延

    // ── 非線形 (TPA) / ONN 光活性化関数 ──
    // Honda, Shoji, Amemiya, "Optical activation function using a metamaterial
    // waveguide for an all-optical neural network," Opt. Lett. 49, 5811 (2024).
    // メタマテリアル装荷 Si 導波路の二光子吸収 (β=424 cm/GW) による飽和型
    // (ReLU 相当) 活性化。カーネル入力キー: tpa / powersweep (OpenBPM)。
    bool    tpaEnabled = false;
    int     tpaMaterialId = 2;       // TPA を適用する材料 ID
    double  tpaBeta_cmGW = 424.0;    // TPA 係数 β [cm/GW] (論文値)
    bool    powerSweepEnabled = false;
    double  psPmin_W = 0.001;        // 掃引下限 P_in [W]
    double  psPmax_W = 10.0;         // 掃引上限 P_in [W]
    int     psPoints = 41;           // 掃引点数 (≥1)
    bool    psLog = true;            // true=log 間隔, false=lin 間隔
};

// TPA / パワースイープ入力の妥当性判定 (GUI の入力検証と selftest で共用)。
// 不正な設定をカーネルへ渡さないため、GUI は false のとき対応する有効フラグ
// (tpaEnabled / powerSweepEnabled) を落とす — 「警告が出ているのに既定値の
// β で走る」状態を作らない。
bool isValidTpaBeta(double beta_cmGW);                       // β > 0
bool isValidPowerSweepRange(double pmin_W, double pmax_W);   // 0 < Pmin ≤ Pmax

// RCWA 層の妥当性 (GUI の入力検証と .ofd 書き出しゲートで共用)。
// 実部 > 0 (虚部 > 0 の損失材なら実部が負の金属も可)、虚部 ≥ 0、
// 0 ≤ fill ≤ 1、0 ≤ fill_y ≤ 1、thickness_nm ≥ 0。
bool isValidRcwaLayer(const RcwaLayer &layer);
// 分散極の妥当性。層番号 1..nLayers、side 1/2、be ≥ 0、ce ≥ 0、有限値。
bool isValidRcwaPole(const RcwaPole &pole, int nLayers);
// RCWA 設定全体 (層スタック + 分散極) が orcwa へ渡せる状態か。
bool isValidRcwaConfig(const QVector<RcwaLayer> &layers,
                       const QVector<RcwaPole> &poles);
// 2D 格子として書き出すか (rcwa2d が立っているか、fill_y < 1 の層がある)。
bool rcwaNeeds2D(bool rcwa2d, const QVector<RcwaLayer> &layers);
// 上に加えて、円・楕円の形状 (rcwashape) があれば 2D。書き出しはこちらで判定する。
bool rcwaNeeds2D(const OpticalOpts &o);
// 円・楕円の妥当性。層番号 2..nLayers−1 (半無限層は不可)、有限値、
// 0 < rx ≤ Λx、0 < ry ≤ Λy (円は rx を両方に使う)。傾いた矩形は外接する
// 長方形の半幅が周期以下であること。カーネル
// (OpenRCWA/sol/input_data.c) と同じ条件。
bool isValidRcwaShape(const RcwaShape &shape, int nLayers,
                      double periodX_nm, double periodY_nm);
// rcwaraster の範囲 (4..1024)。
bool isValidRcwaRaster(int raster);
// フォトニック結晶の格子 (光タブ PhC 節の格子タイプ・a・r/a) を RCWA の
// 長方形セルと円に直したもの。RCWA は長方形の周期しか持たないので、三角・
// ハニカムは Λy = √3·a の長方形セル (原始セル 2 つ分) で表す。
struct RcwaLatticeCell {
    double periodX_nm = 0.0;
    double periodY_nm = 0.0;
    QVector<RcwaShape> shapes;      // 指定した層の円 (半径 r = (r/a)·a)
};
// lattice: 0 = 三角 (Λx = a, Λy = √3·a、角と中心に円 = 最近接 a で 6 配位)
//          1 = 正方 (Λx = Λy = a、中心に円)
//          2 = ハニカム (三角格子 a に 2 点の基底、最近接 a/√3 で 3 配位。
//              Λx = a, Λy = √3·a に円 4 つ)
// a > 0、0 < r/a ≤ 1 (カーネルの r ≤ 周期) を満たさなければ false。
bool rcwaLatticeCell(int lattice, double a_nm, double rOverA, int layer,
                     RcwaLatticeCell *out);
// o の PhC 設定 (phcLattice / phcA_nm / phcRoverA) から作ったセルを RCWA に
// 反映する: 周期 Λx / Λy と 2D フラグを設定し、layer (1 始まり) の形状を
// 置き換える (他の層の形状と、層の誘電率は変えない)。
// 戻り値 0 = 反映した、1 = 格子の値が不正、2 = 層が 2..N−1 でない (何も変えない)。
int applyRcwaLattice(OpticalOpts &o, int layer);
// メタサーフェス節の単位セル (周期 p の正方格子、中心にナノ構造 1 つ)。
// metaShape: 0 = 柱 / 1 = 穴 (どちらも直径 diameter の円。違いは層の ε1 / ε2 の
// 大小だけ)、2 = 十字 (長さ L × 幅 W の矩形 2 つの和集合)。
// 0 < diameter ≤ p、0 < W ≤ L ≤ p (使う寸法だけを見る) でなければ false。
bool rcwaMetaCell(int metaShape, double period_nm, double diameter_nm,
                  double crossL_nm, double crossW_nm, int layer,
                  RcwaLatticeCell *out);
// o のメタサーフェス設定を RCWA に反映する。変える範囲と戻り値は
// applyRcwaLattice と同じ (1 = 寸法が不正、2 = 層が不正)。
int applyRcwaMetasurface(OpticalOpts &o, int layer);
// 層の ε1 / ε2 がナノ構造の選択と合っているか (柱・十字は ε1 > ε2、穴は
// ε1 < ε2)。分散を与えた層は静的な値を使わないので判定せず true。
bool rcwaMetaContrastOk(const OpticalOpts &o, int layer);
// RCWA 設定全体 (層スタック + 分散極 + 形状 + rcwaraster) が orcwa へ
// 渡せる状態か。.ofd 書き出し・実行ゲート・エンジン選択はこれで判定する。
bool isValidRcwaOptions(const OpticalOpts &o);
// RCWA の入射角が orcwa へ渡せるか (有限値、−90 < θ < 90)。
bool isValidRcwaIncidence(double theta_deg, double phi_deg);
// rcwaincidence 行を書くか。角度が既定 (0, 0) 以外のとき、または FDTD の
// 平面波が有効なとき (書かないと orcwa は planewave の θ φ — FDTD の意味で、
// 既定 θ = 90° — を RCWA の入射角として読み、範囲外で止まる)。
bool rcwaWritesIncidence(double theta_deg, double phi_deg, bool planewaveEnabled);
// 層スタック全体が orcwa へ渡せる状態か (空でなく、全層が有効)。
// false のとき .ofd へ RCWA 設定を一切書き出さない — 不正な設定のまま
// カーネルを走らせない (.claude/rules/gui.md)。
bool isValidRcwaStack(const QVector<RcwaLayer> &layers);

// ── ディスプレイ / AR-VR 光学 (.ofdx "display_optics") ──────────────────────
// DisplayOpticsTab のフォーム値。`optics/DisplayMetrics` の解析式に渡して
// 評価量 (視野角・アイボックス・シースルー透過率・取り出し効率・環境光
// コントラスト) を計算する。カーネル入力 (.ofd) には出力しない。
// 既定値のままなら .ofdx にキー自体を書かない (旧ファイルとバイト一致)。
struct DisplayOpticsOpts {
    int    device = 0;              // 0=AR導波路 1=OLED 2=microLED 3=LCD/偏光

    // AR 導波路コンバイナ
    int    wgType = 0;              // 0=SRG 1=VHG 2=PVG 3=幾何
    double subThick_mm = 0.7;       // 基板厚
    double subIndex = 1.80;         // 基板屈折率 n
    double gratPeriod_nm = 385.0;   // 格子周期 Λ
    double gratDepth_nm = 220.0;    // 格子深さ
    double gratSlant_deg = 30.0;    // 斜め角
    bool   threeGratings = true;
    bool   rcwaOptimize = false;    // RCWA 最適化連携 (未実装 — 記録のみ)
    double designLambda_nm = 550.0; // 設計波長
    double guideMaxAngle_deg = 80.0;// 導波角の実装上限
    double outcouplerLen_mm = 30.0; // 出射格子の長さ (瞳拡大方向)
    double eyeRelief_mm = 18.0;     // アイレリーフ
    // 設計目標 (判定バッジのしきい値)
    double fovTarget_deg = 40.0;
    double eyeboxTarget_mm = 10.0;
    double seeThroughTarget_pct = 80.0;

    // OLED 光取り出し
    bool   bottomEmission = false, topEmission = true, microcavity = true;
    bool   sepIqe = true, sepSpp = true, sepWaveguide = true;
    int    outcouplingStruct = 0;   // 0=なし 1=マイクロレンズ 2=散乱層 3=PhC
    double oledIndex = 1.75;        // 有機層/基板の屈折率
    double oledIqe = 0.90;          // 内部量子効率 (電荷バランス込み)

    // microLED
    double chipSize_um = 5.0;
    bool   sidewallRecomb = true, sidewallDbr = true, directional = false;
    double mlIndex = 2.45;          // GaN の屈折率
    double mlIqe = 0.80;            // 側壁再結合を除いた内部量子効率
    double mlSurfVel_cm_s = 1.0e4;  // 表面再結合速度 S
    double mlLifetime_ns = 10.0;    // バルク実効寿命 τ

    // LCD / 偏光系
    int    lcdMode = 2;             // 0=TN 1=IPS 2=VA
    bool   lcAnisotropy = true, compFilm = true;
    double lcdPeakLum_cdm2 = 500.0; // 白輝度
    double lcdDarkroomCr = 5000.0;  // 暗室コントラスト比
    double lcdAmbient_lx = 200.0;   // 環境照度
    double lcdReflectance = 0.045;  // 画面の拡散反射率
};

// ── 照明光学・測色 (.ofdx "illumination") ───────────────────────────────────
// IlluminationTab のフォーム値。スペクトルモデルは解析的に定義され、
// `optics/Colorimetry` で XYZ → 色度 (x,y)/(u',v')・CCT・Duv・発光効率を
// 計算する。カーネル入力 (.ofd) には出力しない。
// 既定値のままなら .ofdx にキー自体を書かない (旧ファイルとバイト一致)。
struct IlluminationOpts {
    int     app = 0;            // 0=LED照明 1=車載 2=バックライト 3=太陽光集光
    int     srcModel = 1;       // 0=ランバート 1=レイデータ 2=LEDチップ
    QString rayFile = QStringLiteral("CREE_XPG3_5000K.ray");  // 例の名前 (実ファイルは無い)
    // スペクトルモデル: 0=白色LED(青+蛍光体) 1=RGB3チップ
    //                   2=フルスペクトル(黒体) 3=単色
    int     spectrum = 0;
    double  flux_lm = 1200.0;
    double  rays = 5.0e6;

    // 光学系
    bool    reflector = true, tirLens = false, diffuser = true;
    bool    lightGuide = false, phosphor = true;
    int     surface = 2;        // 0=鏡面 1=拡散 2=BSDF実測 (bsdfFile) 3=ABGモデル

    // 白色 LED = 青 LED ピーク + 蛍光体の broad band (ガウシアン 2 ローブ)。
    // ratio はピーク強度比 (放射束比は ratio × FWHM に比例)。
    // 既定値は CCT ≈ 5050 K・Duv ≈ +0.0007 (黒体軌跡上) になる組み合わせ。
    double  bluePeak_nm = 450.0, blueFwhm_nm = 20.0;
    double  phosPeak_nm = 570.0, phosFwhm_nm = 100.0;
    double  phosRatio = 0.610;  // 蛍光体/青 のピーク強度比
    // RGB 3 チップ (ガウシアン 3 ローブ)。既定値は 3 原色の合成が
    // 5000 K 黒体の色度に一致する強度比。
    double  rPeak_nm = 630.0, rFwhm_nm = 20.0, rRatio = 2.094;
    double  gPeak_nm = 525.0, gFwhm_nm = 35.0, gRatio = 1.000;
    double  bPeak_nm = 460.0, bFwhm_nm = 22.0, bRatio = 0.872;
    // フルスペクトル = 黒体放射
    double  blackbody_K = 5000.0;
    // 単色
    double  monoPeak_nm = 550.0, monoFwhm_nm = 2.0;

    // 設計目標 (判定バッジのしきい値)
    double  cctTarget_K = 5000.0, cctTol_K = 300.0;
    double  duvTol = 0.006;

    // 非順次レイトレース (optics/IlluminationTrace) の幾何。長さは mm。
    // リフレクタは焦点に光源を置いた回転放物面で、開口半径は R > 2f が要る
    // (R ≤ 2f だと開口の縁が焦点より下に来て光線を 1 本も捕まえられない)。
    double  reflFocal_mm  = 5.0;    // 焦点距離 f
    double  reflRadius_mm = 20.0;   // 開口半径 R
    double  reflReflect   = 0.90;   // 反射率 ρ
    double  diffZ_mm      = 25.0;   // 拡散板の位置 z
    double  diffRadius_mm = 25.0;   // 拡散板の半径
    double  diffTrans     = 0.85;   // 透過率 τ
    // Harvey–Shack ABG: BSDF(Δβ) = A/(B + Δβ^g)
    double  abgA = 0.02, abgB = 1.0e-4, abgG = 2.0;
    // 「BSDF実測」の表 (io/BsdfCsv)
    QString bsdfFile;
    double  targetDist_mm = 1000.0; // 評価面の距離 D
    double  targetHalf_mm = 500.0;  // 評価面の半幅 W
    double  chipSize_mm   = 1.0;    // LED チップの一辺 (srcModel = 2)

    // TIR レンズと導光板 (optics/LightBody)
    double  tirIndex = 1.49, tirCavityR_mm = 3.0, tirCavityH_mm = 4.0, tirBaseR_mm = 3.5;
    double  lgIndex = 1.49, lgLength_mm = 100.0, lgWidth_mm = 60.0, lgThick_mm = 3.0;
    double  lgGap_mm = 0.2;
    int     lgLeds = 6;
    double  lgDotStart = 0.15, lgDotEnd = 0.6;      // ドットの面積率 (光源側 / 反対側)
    double  lgDotRefl = 0.95, lgSheetRefl = 0.95;   // 反射率 (ドット / 反射シート)

    // 蛍光体層 (optics/PhosphorLayer)。係数は青い光に対する値で、粒径と濃度からは
    // 求めない。既定値は計算例で、特定の製品の値ではない
    double  phLayerIndex = 1.5, phThick_mm = 0.2;
    double  phScatter_mm = 25.0, phAniso = 0.8, phAbsorb_mm = 2.5;   // 係数は [1/mm]
    double  phYield = 0.9, phFloorRefl = 0.9;       // 量子効率 / 下面の反射率
};

// ── 室内音響ドメイン拡張 (.ofdx) ────────────────────────────────────────────

// 吸音バジェットの1行 (面・要素)。α は 125/250/500/1k/2k/4k Hz の6帯域。
struct AbsorptionRow {
    enum Role { Audience, Ceiling, SideWall, RearWall, Floor, Air, Other };
    bool    enabled = true;
    int     role = Other;
    QString name;
    double  area = 0;                            // m² (Air 行は未使用)
    double  alpha[6] = { 0.1, 0.1, 0.1, 0.1, 0.1, 0.1 };
    double  airA = 0;                            // Air 行: 吸音力 A [Sabin] 直接指定
    // 他のキーは保持して書き戻す。scattering (面ごとの散乱係数。数値か、125 Hz からの
    // 帯域別の配列。無ければ室の既定) もここに持つ — core/RoomAcoustics の rowScattering
    QJsonObject extra;
};

// 利用者が吸音率の表 (CSV) から取り込んだ材質。面へ割り当てる候補で、計算には
// 割り当てた面の alpha だけが使われる。
struct RoomMaterial {
    QString name;
    double  alpha[6] = { 0, 0, 0, 0, 0, 0 };     // 125..4k Hz
    QJsonObject extra;                           // 知らないキーは保持して書き戻す
};

// 騒音源内訳の1行 (room-acoustics.jsx の騒音源テーブル)。
// 寄与レベルは A 特性 [dB(A)]、対策は自由記述 ("—" = 対策なし)。
struct NoiseSourceRow {
    bool    enabled = true;
    QString name;
    double  level_dBA = 0;
    QString measure;
};

// 新規プロジェクト / .ofdx 欠落時の既定 4 行 (mock room-acoustics.jsx:697-709)。
QVector<NoiseSourceRow> defaultNoiseSources();

// 可聴化の書き出しでの音源の動き。頭の動き (headTurns など) は image_source.motion のものだけを使う
struct SourceMotion {
    enum Kind { Still, Around, Swing, Points };
    struct Point {                  // 音の始まりからの時刻と、プロジェクトの座標
        double t_s = 0.0, pos[3] = { 0.0, 0.0, 0.0 };
        bool operator==(const Point &o) const { return t_s == o.t_s && pos[0] == o.pos[0] && pos[1] == o.pos[1] && pos[2] == o.pos[2]; }
    };
    int    kind = Still;
    double radius_m = 0.3, period_s = 8.0, height_m = 0.0;     // Around・Swing。height は受音点からの高さ
    bool   clockwise = false;       // Around: 上から見て
    double start_deg = 0.0;         // 動き始める向き (Swing は往復の真ん中)。受音点の正面から左が正。0 でないときだけ書く
    QVector<Point> points;          // Points: 時刻の順。間は直線
    bool   facesListener = false;   // 音源の指向性の軸を、いつも受音点へ
    bool   headTurns = false;       // 受音点の正面を左右に振る (音源が止まっていても)
    double turn_deg = 45.0, turnPeriod_s = 4.0;                // 片側の角度、1 往復
    bool   headListed = false;      // 振る代わりに、headPoints の向きを順にたどる
    struct Pose {                   // 時刻と頭の向き [°]。左 (受音点の正面から)・上・右への傾きが正
        double t_s = 0.0, yaw = 0.0, pitch = 0.0, roll = 0.0;
        bool operator==(const Pose &o) const { return t_s == o.t_s && yaw == o.yaw && pitch == o.pitch && roll == o.roll; }
    };
    QVector<Pose> headPoints;       // 時刻の順。間は近い方へまっすぐ
    bool operator==(const SourceMotion &o) const {
        return kind == o.kind && radius_m == o.radius_m && period_s == o.period_s && height_m == o.height_m
            && clockwise == o.clockwise && start_deg == o.start_deg && points == o.points && facesListener == o.facesListener
            && headTurns == o.headTurns && turn_deg == o.turn_deg && turnPeriod_s == o.turnPeriod_s
            && headListed == o.headListed && headPoints == o.headPoints;
    }
};

// 音源リストの1行 (AcousticSourceTab「音源一覧」)。室内音響ではスピーカー、
// 水中音響ではソナー送信源を表す (ドメインごとに別リストを持つ)。
// level_dB は室内 = 基準 SPL @1m [dB]、水中 = 音源レベル SL [dB re μPa·m]。
// aim / signal は自由記述 ("-Z 30°" / "chirp 3-5kHz" / WAV ファイル名)。
struct AcousticSourceRow {
    enum Kind { Omni = 0, Cardioid = 1, Bipolar = 2, Directional = 3 };
    bool    enabled = true;
    QString name;
    int     kind = Omni;
    double  x_m = 0.0, y_m = 0.0, z_m = 0.0;
    QString aim;
    QString signal;
    double  level_dB = 94.0;
    static constexpr double kMaxStart_s = 600.0;
    double  start_s = 0.0;       // 音源を混ぜる可聴化で、鳴り始める時刻 (0..kMaxStart_s)。0 でないときだけ書く
    // 音源を混ぜる可聴化での、この音源の動き。hasMotion が真のときだけ書く。偽なら、最初に鳴らす音源は
    // image_source.motion で動き、ほかは止まっている
    bool    hasMotion = false;
    SourceMotion motion;
};

// 新規プロジェクト / .ofdx 欠落時の既定音源。値は「初期値」であり測定結果では
// ない (利用者が表で編集し .ofdx に保存される)。
inline QVector<AcousticSourceRow> defaultAcousticSources()
{
    auto row = [](bool on, const char *name, int kind,
                  double x, double y, double z, const char *aim, double lv) {
        AcousticSourceRow r;
        r.enabled = on;
        r.name = QString::fromUtf8(name);
        r.kind = kind;
        r.x_m = x; r.y_m = y; r.z_m = z;
        r.aim = QString::fromUtf8(aim);
        r.level_dB = lv;
        return r;
    };
    // ステレオ + センターの基本構成 (信号は未選択 = 空)
    return {
        row(true, "L_main",  AcousticSourceRow::Cardioid, -3.0, 4.5, 5.0,
            "-Z 30°", 94.0),
        row(true, "R_main",  AcousticSourceRow::Cardioid,  3.0, 4.5, 5.0,
            "-Z 30°", 94.0),
        row(true, "C_voice", AcousticSourceRow::Cardioid,  0.0, 4.0, 5.5,
            "-Z", 88.0),
    };
}

inline QVector<AcousticSourceRow> defaultSonarSources()
{
    auto row = [](bool on, const char *name, int kind,
                  double x, double y, double z, const char *aim,
                  const char *sig, double lv) {
        AcousticSourceRow r;
        r.enabled = on;
        r.name = QString::fromUtf8(name);
        r.kind = kind;
        r.x_m = x; r.y_m = y; r.z_m = z;
        r.aim = QString::fromUtf8(aim);
        r.signal = QString::fromUtf8(sig);
        r.level_dB = lv;
        return r;
    };
    return {
        row(true,  "TX_sonar",  AcousticSourceRow::Directional,
            -1200.0, 50.0, 0.0, "+X", "chirp 3-5kHz", 220.0),
        row(false, "TX_pinger", AcousticSourceRow::Omni,
            0.0, 100.0, 0.0, "—", "tone 12kHz", 195.0),
    };
}

// 受音点 (マイクアレイ) の1行 (AcousticTab の受音点表)。
// 位置は室内座標 [m]、type は 0=Omni 1=Stereo 2=Binaural。
struct ReceiverRow {
    bool    enabled = true;
    double  x = 0.0, y = 1.2, z = 0.0;   // 位置 [m]
    int     type = 0;                    // 0=Omni 1=Stereo 2=Binaural
    QString name;
    // この受音点の RIR WAV パス (可聴化タブの一括レンダリング入力)。
    // .ofdx "acoustic.receivers[].rir_file" — 追加キーのみ。欠落時は空
    // (未指定 = 一括レンダリングの対象外。ソルバ実行か実測 WAV を指定する)
    QString rirFile;
};

// 受音点リストの既定値 (count 点)。先頭 4 点は mock (tabs.jsx AcousticTab)
// の受音点表そのもの、5 点目以降は 2 m 間隔で後方へ並べる。
// あくまで「初期値」であり、GUI の表で編集・追加・削除できる。
// 行の追加 (末尾 1 点だけ欲しい場合) は defaultReceivers(n+1).last() で得る。
inline QVector<ReceiverRow> defaultReceivers(int count)
{
    struct Def { double x, y, z; int type; const char *name; };
    static const Def kDef[4] = {
        {  0.0, 1.2,  8.0, 0, "P1 中央" },
        { -2.0, 1.2,  8.0, 0, "P2 左"   },
        {  2.0, 1.2,  8.0, 0, "P3 右"   },
        {  0.0, 1.2, 14.0, 1, "P4 後方" },
    };
    QVector<ReceiverRow> v;
    for (int i = 0; i < count; ++i) {
        ReceiverRow r;
        if (i < 4) {
            r.x = kDef[i].x; r.y = kDef[i].y; r.z = kDef[i].z;
            r.type = kDef[i].type;
            r.name = QString::fromUtf8(kDef[i].name);
        } else {
            r.x = 0.0; r.y = 1.2; r.z = 14.0 + 2.0 * (i - 3);
            r.type = 0;
            r.name = QStringLiteral("P%1").arg(i + 1);
        }
        v.push_back(r);
    }
    return v;
}

struct AcousticOpts {
    bool    rt60 = true, c80 = true, d50 = false, sti = false, edt = false;
    bool    impulseResponse = true;
    bool    auralization = false;
    int     sampleRate = 48000;     // WAV出力サンプリング周波数
    QString srcDirectivity = "omni"; // omni / cardioid / speaker
    double  srcSPL_dB = 94.0;
    int     micCount = 1;

    // ── AcousticTab 追加設定 (.ofdx "acoustic" への追加キー。既定値は
    //    mock tabs.jsx AcousticTab のまま — 旧ファイル互換) ──
    bool    lf = false;              // LF (側方音エネルギー) 指標
    double  srcX_m = -3.0;           // 音源位置 x [m]
    double  srcY_m = 1.6;            // 音源位置 y [m]
    double  srcZ_m = 5.0;            // 音源位置 z [m]
    double  srcAimTheta_deg = 90.0;  // 音源の向き θ [deg]
    double  srcAimPhi_deg   = 0.0;   // 音源の向き φ [deg]
    int     analysisType = 0;        // 解析タイプ 0=IRF 1=RT60 2=STI
    bool    thirdOctave = true;      // 1/3 オクターブ帯域
    int     bandRange = 2;           // 対象帯域 0=125Hz~ 1=500Hz~2k 2=125Hz~16k

    // ── ホール解析 (RoomAcousticsTab) ──
    double  roomL = 30.0, roomW = 20.0, roomH = 12.0;  // シューボックス [m]
    double  volume = 12000.0;       // 室容積 V [m³] (寸法と独立に編集可)
    double  surface = 3800.0;       // 総表面積 S [m²]
    int     occupancy = 2;          // 0=空席, 1=半分, 2=満席 (客席行のα係数)
    int     rtFormula = 1;          // 0=Sabine, 1=Eyring, 2=Fitzroy (非均一)
    QVector<AbsorptionRow> absorption;   // 吸音バジェット
    QVector<RoomMaterial> materials;     // 取り込んだ材質 (.ofdx "acoustic.materials"。空ならキーを書かない)
    QJsonObject outdoorNoise;            // 屋外騒音タブの受音点・伝搬・防音壁・判定の、既定と違う入力 (.ofdx "acoustic.outdoor_noise"。空ならキーを書かない)
    QJsonObject ultrasound, cabin;       // 超音波・車室の各タブの、既定と違う入力 (.ofdx "acoustic.ultrasound" / "acoustic.cabin"。同上)
    QJsonObject soundproof;              // 遮音タブの、既定と違う入力 (.ofdx "acoustic.soundproof"。空ならキーを書かない)
    double  noiseLevels[7] = { 42, 38, 33, 28, 24, 21, 18 };  // 63..4kHz [dB]
    // 騒音源内訳 (.ofdx "acoustic.noise_sources" — 追加キー。欠落時は既定4行)
    QVector<NoiseSourceRow> noiseSources = defaultNoiseSources();
    // 受音点リスト (.ofdx "acoustic.receivers" — 追加キー)。AcousticTab の
    // 受音点表そのもので、受音点数スピン (micCount) と同一データ:
    // 常に receivers.size() == micCount を保つ (OfdIO の読み込みと
    // AcousticTab の編集経路の両方で維持する)。キーが無い旧ファイルは
    // mic_count 個の既定点で埋める (OfdIO)。
    QVector<ReceiverRow> receivers = defaultReceivers(1);
    // 音源リスト (.ofdx "acoustic.sources" — 追加キー。欠落時は既定 3 行)。
    // AcousticSourceTab の「音源一覧」表そのもの。統計推定 (RoomAcousticsTab)
    // は単一音源 (srcX_m/srcY_m/srcZ_m/srcSPL_dB) を使うため、この一覧は
    // 現状「配置の記録」であり計算には渡されない (タブに注記あり)。
    QVector<AcousticSourceRow> sources = defaultAcousticSources();

    // ── 複数音源 (.ofdx "acoustic.multi_source" — 追加キー。ADR-0010) ──
    // true で外部音響ソルバー (ofdx_acoustic_fdtd / ofdx_acoustic_ga) が
    // .ofd の全 feed を強度 1・t = 0 で同時発火し、rir.wav を重ね合わせに
    // する。false (既定) は feed #1 のみ (従来動作)。既定のままならキー
    // 自体を書かない (旧ファイルとバイト一致 — 絶対規則 2)。
    bool    multiSource = false;

    // ── 角度依存吸音 (.ofdx "acoustic.angle_dependent_absorption" — 追加キー。
    //    ADR-0011) ──
    // true で外部音響ソルバー 2 本が吸音表の alpha を**ランダム入射**の値と
    // して読み、Paris の式の逆解 zeta で局所反応境界を作る (斜入射の反射が
    // R(θ) = (ζcosθ−1)/(ζcosθ+1) になる)。false (既定) は従来どおり alpha を
    // 垂直入射として R = √(1−α)。両ソルバーが同じキーを読む (対称)。
    // 既定のままならキー自体を書かない (旧ファイルとバイト一致 — 絶対規則 2)。
    bool    angleDependentAbsorption = false;

    // ── 帯域内の周波数依存インピーダンス (.ofdx
    //    "acoustic.frequency_dependent_impedance" — 追加キー。ADR-0015) ──
    // true で FDTD ソルバーが境界を受動 1 次素子 (抵抗 + 質量 / 剛性) にし、
    // 有効帯域内の最低・最高バンドの中心で |R| = √(1−α_b) に合わせる
    // (false = 従来どおり帯域内平均の 1 値)。幾何音響はもともとバンド別なので
    // 読まない。既定のままならキー自体を書かない (旧ファイルとバイト一致 —
    // 絶対規則 2)。
    bool    frequencyDependentImpedance = false;

    // ── 障害物の材質 (.ofdx "acoustic.obstacles" — 追加キー。ADR-0012) ──
    // .ofd の geometry 行 (= geometries() の並び) ごとの吸音率。外部音響
    // ソルバー 2 本が同じキーを読み、FDTD は障害物と空気の界面を外壁と
    // 同じインピーダンス境界に、幾何音響は障害物の面の反射に使う。行の
    // 無い障害物は剛体 (従来動作)。空ならキー自体を書かない (旧ファイルと
    // バイト一致 — 絶対規則 2)。geometry は 1 起点の番号なので、
    // GeometryTab が行を挿入・削除したら geometryInserted/Removed で
    // 追随させる (番号がずれると材質が別の障害物へ静かに移るため)。
    struct ObstacleMaterial {
        int    geometry = 0;                    // .ofd の geometry 行の 1 起点の番号
        double alpha[6] = {0, 0, 0, 0, 0, 0};   // 125 Hz .. 4 kHz
        // 他のキー (name / scattering / enabled …) はそのまま保持して書き戻す
        // (幾何音響の scattering を GUI 経由の保存で落とさないため)
        QJsonObject extra;
    };
    QVector<ObstacleMaterial> obstacleMaterials;

    // ── 直方体でない室 (.ofdx "acoustic.room.fill" — 追加キー。ADR-0017) ──
    // メッシュ範囲 (直方体) の余りを埋める geometry を「室の一部」にする。
    // 両ソルバーが、その面に吸音表の role の行の吸音率を使い (上の
    // obstacles に行があればそちらが優先)、容積・表面積から除く。空なら
    // キー自体を書かない (旧ファイルとバイト一致 — 絶対規則 2)。
    struct RoomFill {
        int geometry = 0;      // .ofd の geometry 行の 1 起点の番号
        int role = 0;          // 1 天井 / 2 側壁 / 3 後壁 / 4 床 (AbsorptionRow::Role)
        QJsonObject extra;     // 他のキー (enabled …) は保持して書き戻す
    };
    QVector<RoomFill> roomFills;

    // その geometry に効いている行 (無効な行は数えない。無ければ nullptr)
    const RoomFill *roomFillRow(int geometry) const {
        for (const RoomFill &f : roomFills)
            if (f.geometry == geometry && f.extra.value("enabled").toBool(true))
                return &f;
        return nullptr;
    }
    // role 1..4 で室の一部にする。0 なら外す (有効な行だけを消す)
    void setRoomFill(int geometry, int role) {
        if (role == 0) {
            for (int i = roomFills.size() - 1; i >= 0; --i)
                if (roomFills[i].geometry == geometry
                    && roomFills[i].extra.value("enabled").toBool(true))
                    roomFills.removeAt(i);
            return;
        }
        for (RoomFill &f : roomFills)
            if (f.geometry == geometry && f.extra.value("enabled").toBool(true)) {
                f.role = role;
                return;
            }
        RoomFill f;
        f.geometry = geometry;
        f.role = role;
        roomFills.push_back(f);
    }

    // ── 三角形メッシュの室 (.ofdx "acoustic.room.mesh" — 追加キー。ADR-0019) ──
    // 閉じた三角形メッシュを室の境界にする。このとき .ofd のメッシュ範囲は
    // 室を囲む箱 (各方向に室より 1 セル以上広い) で、その 6 面は壁にならない。
    // 上の roomFills とは同時に使えない。空ならキー自体を書かない
    // (旧ファイルとバイト一致 — 絶対規則 2)。計算と点検は core/RoomMesh。
    struct RoomMeshPart {
        QString name;
        int     role = 0;          // 1 天井 / 2 側壁 / 3 後壁 / 4 床 (AbsorptionRow::Role)
        bool    smooth = false;    // 曲面を平らな三角形で近似した部位
        bool    hasAlpha = false;  // alpha を役割の行より優先する
        double  alpha[6] = {0, 0, 0, 0, 0, 0};   // 125 Hz .. 4 kHz
        QVector<int> triangles;    // 0 起点の頂点番号を 3 つずつ
        QJsonObject extra;         // 他のキー (scattering …) は保持して書き戻す
    };
    struct RoomMesh {
        QVector<double> vertices;  // x, y, z の並び [m] (.ofd と同じ座標)
        QVector<RoomMeshPart> parts;
        QJsonObject extra;
        // 読めない書き方 (数でない頂点など) は、直さずこのまま書き戻す。
        // 起動前の点検が理由を出して止める (黙って直方体で計算させない)
        QJsonValue unreadable = QJsonValue(QJsonValue::Undefined);
        bool isEmpty() const {
            return vertices.isEmpty() && parts.isEmpty() && extra.isEmpty()
                && unreadable.isUndefined();
        }
    };
    RoomMesh roomMesh;

    // ── 幾何音響ソルバーの設定 (.ofdx "acoustic.ga" — ADR-0013) ──
    // ofdx_acoustic_ga だけが読むキー (FDTD は acoustic.ga を丸ごと読み
    // 飛ばす)。各キーは「ファイルか利用者が明示した」ときだけ書く (has*)。
    // 未設定 = ソルバー側の既定。全部未設定ならキー自体を書かない
    // (旧ファイルとバイト一致 — 絶対規則 2)。ここで扱わないキー
    // (acoustic.ga.obstacles、バンド別の scattering 配列など) は .ofdx の
    // 未知キー保持 (ADR-0003 案B) がそのまま書き戻す。既定値・値域は
    // ソルバー (OpenAcoustics ReadMe の acoustic.ga 表) と同じ。
    struct GaParams {
        bool   hasImageOrder = false;  int    imageOrder = 2;        // 1..3
        bool   hasRays = false;        int    rays = 30000;          // 100..2,000,000
        bool   hasScattering = false;  double scattering = 0.1;      // 0..1 (室の既定)
        bool   scatteringIsArray = false;  // ファイルがバンド別の配列 — GUI では編集しない
        bool   hasAir = false;         bool   airAbsorption = true;
        bool   hasTemp = false;        double temperatureC = 20.0;   // -20..50
        bool   hasHumid = false;       double humidityPct = 50.0;    // 0..100
        bool   hasPress = false;       double pressureKpa = 101.325; // 50..120
        bool   hasRadius = false;      double receiverRadiusM = 0.5; // 0 < r <= 10 (未設定 = 自動)
        bool   hasDuration = false;    double durationS = 2.0;       // 0 < T <= 10 (未設定 = 自動)
        // 1 次エッジ回折 (acoustic.ga.diffraction — 障害物の稜線の BTM 回折。
        // 既定 false = 回折なし。OpenAcoustics の検証 (O))
        bool   hasDiffraction = false; bool   diffraction = false;
        // 回折の次数 (acoustic.ga.diffraction_order — 1 = 稜線 1 本、2 = 同じ
        // 障害物の面でつながる稜線 2 本も、3・4 = 平行な稜線の鎖も — ADR-0018)。
        // diffraction が true のときだけ効く
        bool   hasDiffractionOrder = false; int diffractionOrder = 1; // 1..4
        // 別々の障害物の間の 2 次回折 (acoustic.ga.diffraction_between_obstacles。
        // 既定 false)。diffraction_order が 2 以上のときだけ効く
        bool   hasDiffractionGap = false; bool diffractionGap = false;
        // 3 次・4 次の 1 本の経路に含む鏡面反射の上限
        // (acoustic.ga.diffraction_reflections)
        bool   hasDiffractionRefl = false; int diffractionRefl = 2; // 0..5
        // 三角形メッシュの室 (ADR-0019) の稜線でも回折する
        // (acoustic.ga.diffraction_room_edges。既定 false)。diffraction が
        // true のときだけ効く
        bool   hasDiffractionRoom = false; bool diffractionRoom = false;
        // 稜線の両側の面の吸音を回折に入れる
        // (acoustic.ga.diffraction_absorption。既定 false = 剛な面)。
        // diffraction が true のときだけ効く
        bool   hasDiffractionAbs = false; bool diffractionAbs = false;
    };
    GaParams ga;

    // ── 鏡像法による多チャネルの RIR (.ofdx "acoustic.image_source" — 追加キー。
    //    既定のままならキー自体を書かない) ──
    // GUI が計算する (外部ソルバーは読まない)。室・音源・受音点はソルバーと同じ
    // (メッシュ範囲、feeds()、probes())。
    struct ImageSource {
        int    format = 1;          // acoustics::SpatialFormat の並び
        int    maxOrder = 0;        // 0 = 回数で切らない
        double duration_s = 0.0;    // 0 = 残響時間の見込みから決める
        bool   faceSource = true;   // 受音点の正面を 1 番目の音源へ向ける
        double facing_deg = 0.0;    // faceSource = false のときの方位 (+x から反時計回り)
        int    probe = 0;           // probes() の 0 起点
        bool   mixSources = false;  // 可聴化で、音源リストの信号をそれぞれの位置から同時に鳴らす。真のときだけ書く
        QString hrtf;               // 測定した頭 (SOFA ファイル)。空なら剛な球。空でないときだけ書く
        // 可聴化の書き出しで、1 番目の音源を動かす ("motion" — 既定のままなら書かない)。角度は受音点の正面から
        typedef SourceMotion Motion;
        Motion motion;
        // 両耳の可聴化を、ダミーヘッドのマイクで録った音にする ("microphone" — 既定のままなら書かない)。初めの値は KU 100 の公表値
        struct Microphone {
            bool   on = false;
            bool   flat = true;         // 拡散音場で平坦になるように補正する
            double source_dB = 60.0;    // 入力の音の平均を、1 m でこの音圧レベルとみなす (混ぜるときは音源リストのレベル)
            double noise_dBA = 16.0;    // 自己雑音。0 なら足さない
            double most_dB = 135.0;     // 歪まずに録れる最大
            bool operator==(const Microphone &o) const {
                return on == o.on && flat == o.flat && source_dB == o.source_dB && noise_dBA == o.noise_dBA && most_dB == o.most_dB;
            }
        };
        Microphone microphone;
        bool operator==(const ImageSource &o) const {
            return microphone == o.microphone && mixSources == o.mixSources && hrtf == o.hrtf && motion == o.motion && format == o.format && maxOrder == o.maxOrder && duration_s == o.duration_s
                && faceSource == o.faceSource && facing_deg == o.facing_deg && probe == o.probe;
        }
    };
    ImageSource imageSource;

    // ── 拡声用スピーカー (.ofdx "acoustic.pa" — 追加キー。既定のままならキー自体を書かない) ──
    // GUI が計算する (core/PaSystem)。speakers のキーはスピーカーの記号 (L / R / C / F / T)
    struct PaSettings {
        struct Speaker {
            int    on = -1;                             // −1 = 既定 (T は奥行 25 m 以上だけ)
            double gainDb = 0.0;
            double coverageH = 0.0, coverageV = 0.0;    // 公称の指向角 [°]。0 = 無指向
            QString model;                              // models のキー。空なら指向角を使う
            bool   aimed = false;                       // false = 設計受音点を向く
            double az = 0.0, el = 0.0;
            bool operator==(const Speaker &o) const {
                return on == o.on && gainDb == o.gainDb && coverageH == o.coverageH && coverageV == o.coverageV
                    && model == o.model && aimed == o.aimed && az == o.az && el == o.el;
            }
        };
        QMap<QString, Speaker> speakers;
        QMap<QString, acoustics::SpeakerPolar> models;  // 読み込んだ測定値 (プロジェクトに含める)
        bool operator==(const PaSettings &o) const { return speakers == o.speakers && models == o.models; }
    };
    PaSettings pa;

    // ── 音源モデリングの指向性 (.ofdx "acoustic.source_directivity" — 追加キー。既定のままならキー自体を書かない) ──
    // 音源リストの種類「指向性」の音源が持つ形。同時駆動の見積りに使う (外部ソルバーは読まない)
    struct SourceDirectivity {
        enum Kind { FirstOrder = 0, Piston, Coverage, LineElement, Measured };
        int     kind = FirstOrder;
        int     pattern = 1;                            // 一次指向性: 0〜4 = 無指向・カーディオイド・スーパー・ハイパー・双指向
        double  diameter_m = 0.25;                      // 円形ピストン
        double  coverageH = 90.0, coverageV = 60.0;     // 公称の指向角 [°]。ラインアレイの要素は水平だけ使う
        double  height_m = 0.35;                        // ラインアレイの要素の高さ
        QString model;                                  // 測定値: pa.models のキー
        int     band = 3;                               // 図と見積りの帯域: 0〜7 = 125〜16k Hz
        bool operator==(const SourceDirectivity &o) const {
            return kind == o.kind && pattern == o.pattern && diameter_m == o.diameter_m && coverageH == o.coverageH
                && coverageV == o.coverageV && height_m == o.height_m && model == o.model && band == o.band;
        }
    };
    SourceDirectivity sourceDirectivity;

    // ── ラインアレイのページ (.ofdx "acoustic.line_array" — 追加キー。既定のままならキー自体を書かない) ──
    // GUI が計算する (acoustics/core/ArrayDirectivity・ArrayCoverage)。外部ソルバーは読まない
    struct LineArray {
        int    elements = 12;
        double spacing_m = 0.35;
        int    curve = 1;                               // 0〜3 = 直線・J カーブ・バナナ・カスタム
        QVector<double> splay_deg{ 0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 12, 14 };     // 先頭は最上段の箱の向き
        bool   steerAuto = true;                        // 向きを受聴範囲から求める
        double steer_deg = 0.0;                         // steerAuto = false のときの角度 (下向き正)
        double near_m = 5.0, far_m = 30.0;              // 受聴範囲
        double uniform_dB = 3.0;                        // 均一性の目標 ±
        bool   gratingWarn = true, airCompensation = false;
        double top_m = 8.0, earNear_m = 1.2, earFar_m = 1.2;
        double temperature_C = 20.0, humidity_pct = 50.0;
        int    band = 3;                                // 0〜6 = 125〜8k Hz
        int    subLayout = 2;                           // 0〜3 = 単発・エンドファイア・カーディオイド・勾配
        bool   subReverse = true;
        double subDelay_ms = 3.5;
        bool operator==(const LineArray &o) const {
            return elements == o.elements && spacing_m == o.spacing_m && curve == o.curve && splay_deg == o.splay_deg
                && steerAuto == o.steerAuto && steer_deg == o.steer_deg && near_m == o.near_m && far_m == o.far_m
                && uniform_dB == o.uniform_dB && gratingWarn == o.gratingWarn && airCompensation == o.airCompensation
                && top_m == o.top_m && earNear_m == o.earNear_m && earFar_m == o.earFar_m
                && temperature_C == o.temperature_C && humidity_pct == o.humidity_pct && band == o.band
                && subLayout == o.subLayout && subReverse == o.subReverse && subDelay_ms == o.subDelay_ms;
        }
    };
    LineArray lineArray;

    // ── 屋外騒音の道路交通 (.ofdx "acoustic.road_traffic" — 追加キー。既定のままならキー自体を書かない) ──
    // 係数 a・b は同梱しない。利用者が入れるまで空 (std::nullopt) のまま
    struct RoadTraffic {
        bool   use = false;                             // 交通量から基準レベルを求める
        double perDay = 24000.0, heavyPct = 15.0, speed_kmh = 60.0;
        double dayPct = 66.7;                           // 昼間 (6〜22 時) に通る割合。66.7 = 1 日を通して一定
        std::optional<double> lightA, lightB, heavyA, heavyB;
        double correction_dB = 0.0;                     // 路面などの補正 C
        double left_m = 0.0, right_m = 0.0;             // 左右に見通せる長さ (0 = 無限)
        QString source;                                 // 係数の出典 (メモ)
        bool operator==(const RoadTraffic &o) const {
            return use == o.use && perDay == o.perDay && heavyPct == o.heavyPct && speed_kmh == o.speed_kmh
                && dayPct == o.dayPct && lightA == o.lightA && lightB == o.lightB && heavyA == o.heavyA
                && heavyB == o.heavyB && correction_dB == o.correction_dB && left_m == o.left_m
                && right_m == o.right_m && source == o.source;
        }
    };
    RoadTraffic roadTraffic;

    // ── 屋外騒音の、道路以外の音源 (.ofdx "acoustic.outdoor_sources" — 追加キー。既定のままなら書かない) ──
    // 測定値・カタログ値の欄 (std::optional) は、利用者が入れるまで空のまま
    struct OutdoorSources {
        int    kind = 0;                                // 0〜4 = 道路・鉄道・工場・風車・航空機
        bool   railUse = false;                         // 鉄道: 1 本の L_AE から求める
        std::optional<double> railLae;
        double railDist_m = 12.5, trainsPerDay = 220.0, railDayPct = 66.7;
        double plantPwl_dB = 105.0, plantDay_h = 16.0, plantNight_h = 8.0;   // 工場
        double plantLoss_dB = 0.0, plantDi_dB = 0.0;    // 建屋の減音量・指向性
        bool   windUse = false;                         // 風車: カタログの L_WA から求める
        std::optional<double> windLwa;
        double turbines = 8.0, hub_m = 100.0;
        std::optional<double> flightLae;                // 航空機: 1 機の L_AE
        double flightsDay = 150.0, flightsEvening = 20.0, flightsNight = 10.0;
        bool operator==(const OutdoorSources &o) const {
            return kind == o.kind && railUse == o.railUse && railLae == o.railLae && railDist_m == o.railDist_m
                && trainsPerDay == o.trainsPerDay && railDayPct == o.railDayPct && plantPwl_dB == o.plantPwl_dB
                && plantDay_h == o.plantDay_h && plantNight_h == o.plantNight_h && plantLoss_dB == o.plantLoss_dB
                && plantDi_dB == o.plantDi_dB && windUse == o.windUse && windLwa == o.windLwa
                && turbines == o.turbines && hub_m == o.hub_m && flightLae == o.flightLae
                && flightsDay == o.flightsDay && flightsEvening == o.flightsEvening && flightsNight == o.flightsNight;
        }
    };
    OutdoorSources outdoorSources;

    // geometries() の 0 起点 at に行を挿入した / at の行を削除した
    void geometryInserted(int at) {
        for (ObstacleMaterial &m : obstacleMaterials)
            if (m.geometry >= at + 1) ++m.geometry;
        for (RoomFill &f : roomFills)
            if (f.geometry >= at + 1) ++f.geometry;
    }
    void geometryRemoved(int at) {
        QVector<ObstacleMaterial> kept;
        for (ObstacleMaterial m : obstacleMaterials) {
            if (m.geometry == at + 1) continue;      // 消えた障害物の材質
            if (m.geometry > at + 1) --m.geometry;
            kept.push_back(m);
        }
        obstacleMaterials = kept;
        QVector<RoomFill> fills;
        for (RoomFill f : roomFills) {
            if (f.geometry == at + 1) continue;
            if (f.geometry > at + 1) --f.geometry;
            fills.push_back(f);
        }
        roomFills = fills;
    }
    // 材質表の 1 行 (geometry = 1 起点の番号) をモデルへ反映する。
    // alpha は表示の刻み (小数 decimals 桁) の半分より動いたバンドだけを
    // 書き換える (手書きの細かい値を表示の丸めで潰さない)。オフのときは
    // 有効な行を消すが、手書きの "enabled": false の行はもともと無効なので
    // そのまま残す (別の項目を触っただけで消えないように)。オンにしたら
    // "enabled": false を外す (残すとソルバーが剛体のまま扱う)。
    void setObstacleRow(int geometry, bool on, const double alpha[6],
                        int decimals) {
        auto disabled = [](const ObstacleMaterial &m) {
            return !m.extra.value("enabled").toBool(true);
        };
        if (!on) {
            for (int i = obstacleMaterials.size() - 1; i >= 0; --i)
                if (obstacleMaterials[i].geometry == geometry
                    && !disabled(obstacleMaterials[i]))
                    obstacleMaterials.removeAt(i);
            return;
        }
        int first = -1;
        for (int i = 0; i < obstacleMaterials.size(); ++i) {
            if (obstacleMaterials[i].geometry != geometry) continue;
            // 有効な行を優先し、無ければ無効な行を有効にする
            if (first < 0 || (disabled(obstacleMaterials[first])
                              && !disabled(obstacleMaterials[i])))
                first = i;
        }
        if (first < 0) {
            ObstacleMaterial m;
            m.geometry = geometry;
            obstacleMaterials.push_back(m);
            first = obstacleMaterials.size() - 1;
        }
        ObstacleMaterial &m = obstacleMaterials[first];
        if (disabled(m)) m.extra.remove("enabled");
        const double half = 0.5 * std::pow(10.0, -decimals) * (1.0 + 1e-9);
        for (int b = 0; b < 6; ++b)
            if (std::abs(alpha[b] - m.alpha[b]) > half) m.alpha[b] = alpha[b];
    }
    // その geometry に効いている行 (有効な最初の行。無ければ無効な最初の行、
    // それも無ければ nullptr)
    const ObstacleMaterial *obstacleRow(int geometry) const {
        const ObstacleMaterial *off = nullptr;
        for (const ObstacleMaterial &m : obstacleMaterials) {
            if (m.geometry != geometry) continue;
            if (m.extra.value("enabled").toBool(true)) return &m;
            if (!off) off = &m;
        }
        return off;
    }

    // ── feed ごとのゲイン・遅延 (.ofdx "acoustic.feeds" — 追加キー。
    //    ADR-0010 Decision 7) ──
    // 並びは .ofd の feed 行の順 (entry #1 = feed #1)。音源 i は
    // t = delaySec に強度 gain で発火する (負の gain は極性反転)。
    // 全行が既定 (gain = 1, delay = 0) ならキー自体を書かない
    // (旧ファイルとバイト一致 — 絶対規則 2)。
    // キーが "sources" でないのは、上の AcousticSourceRow のリストが
    // acoustic.sources を**音源一覧**として既に使っているため。あちらは
    // GUI が置いた音源、こちらは .ofd の feed 行で並びも意味も別物なので、
    // 名前を分けてある (混ぜるとソルバーが静かに誤読する)。
    //
    // 指向性 (ADR-0014): D(θ) = a + (1−a) cosθ (θ は aim からの角度、
    // 軸上 D(0) = 1)。directivity はファイルの値をそのまま持つ — 名前
    // (omni / subcardioid / cardioid / supercardioid / hypercardioid /
    // figure8)、数値 a、またはバンド別の配列 (125 Hz〜4 kHz)。Undefined =
    // キーを書かない = 無指向 (旧ファイルとバイト一致)。aim は向き (長さは
    // 無関係 — ソルバーが正規化する)。hasAim = false ならキーを書かない。
    // extra は行の他のキー (前方互換 — 理解しないキーもそのまま書き戻す)。
    struct FeedDrive {
        double gain = 1.0;      // 線形ゲイン (|gain| <= 1000)
        double delaySec = 0.0;  // 発火遅延 [s] (0 .. 1)
        QJsonValue directivity = QJsonValue(QJsonValue::Undefined);
        bool   hasAim = false;
        double aim[3] = { 0.0, 0.0, 0.0 };
        QJsonObject extra;
        // 既定 (= 行として書く必要が無い) か
        bool isDefault() const {
            return gain == 1.0 && delaySec == 0.0 && directivity.isUndefined()
                && !hasAim && extra.isEmpty();
        }
        // 無指向でない (どこかのバンドで a < 1、または omni 以外の名前) か。
        // ソルバーはこのとき 0 でない aim を要求する (無ければ非零終了)。
        bool isDirectional() const {
            if (directivity.isString())
                return directivity.toString() != QLatin1String("omni");
            if (directivity.isDouble()) return directivity.toDouble() < 1.0;
            if (directivity.isArray()) {
                const QJsonArray arr = directivity.toArray();
                for (const QJsonValue &v : arr)
                    if (v.isDouble() && v.toDouble() < 1.0) return true;
            }
            return false;
        }
        bool aimIsZero() const {
            return !hasAim || (aim[0] == 0.0 && aim[1] == 0.0 && aim[2] == 0.0);
        }
        // ソルバーが知っている指向性の名前か (ADR-0014 Decision 2)
        static bool isKnownDirectivityName(const QString &n) {
            return n == QLatin1String("omni") || n == QLatin1String("subcardioid")
                || n == QLatin1String("cardioid")
                || n == QLatin1String("supercardioid")
                || n == QLatin1String("hypercardioid")
                || n == QLatin1String("figure8");
        }
    };
    QVector<FeedDrive> feedDrives;

    // feeds() の 0 起点 at の行を削除した。feedDrives は並び順で feed に
    // 対応するので、同じ行を消さないとゲイン・遅延・指向性が次の feed へ
    // 静かに移る。
    void feedRemoved(int at) {
        if (at >= 0 && at < feedDrives.size()) feedDrives.removeAt(at);
    }

    // ── 入力信号 (WAV) の前処理 (.ofdx "acoustic.source_wav" — 追加キー。
    //    既定のままならキー自体を書かないので旧ファイルとバイト一致) ──
    // AcousticSourceTab の「入力信号」ページの設定で、波形プレビューと
    // 可聴化へ渡すドライ音源の両方に効く (audio/AudioEditEngine::prepareSource)。
    double  wavTrimStart_s = 0.0;   // 切り出し開始 [s]
    double  wavTrimEnd_s   = 0.0;   // 切り出し終了 [s] (<= start なら全長)
    double  wavGain_dB     = 0.0;   // ゲイン [dB]
    bool    wavHighPass    = false; // ハイパス
    double  wavHighPassHz  = 80.0;  // カットオフ [Hz]
};

// ── 実測 RIR 分析 (RirAnalysisTab, .ofdx "acoustic/opera_analysis") ─────────
// オペラ歌手向けの実測インパルス応答分析の「設定のみ」を保持する。
// 分析結果 (RirAnalysisResult) はモデルに持たない (毎回再計算する)。
// 既存 AcousticOpts (統計推定) とは独立。
struct OperaAcousticSettings {
    bool    enabled = false;
    QString rirPath;              // 実測 RIR の WAV ファイル
    QString voicePath;            // 歌唱音源 WAV (可聴化・将来拡張用)
    int     voiceType = 6;        // 0..5=Sop..Bass, 6=Unknown
    int     calibrationState = 2; // 0=Absolute 1=Relative 2=Uncalibrated
    // dBFS → dB SPL の換算オフセット。calibrationState==Absolute のときのみ
    // 分析に渡される (それ以外では 0 が渡る — QtAcousticAdapter)。
    double  calibrationOffsetDb = 0.0;
    int     directSoundMethod = 1;// 0=Peak 1=Envelope 2=MovingRms
    int     bandMode = 0;         // 0=既存互換6帯域 1=1oct 2=1/3oct 3=フォルマント帯域
    bool    noiseCorrection = true;
    double  minimumDynamicRangeDb = 35.0;
    int     channelMode = 2;      // 0=L 1=R 2=平均モノ

    // ── ESS (指数掃引正弦波) 逆畳み込み (.ofdx "opera_analysis.sweep" —
    //    追加キー。既定のままならキー自体を書かない) ──
    // 有効にすると rirPath を「掃引を再生して収録した録音」として扱い、
    // 逆畳み込みで線形インパルス応答を取り出してから分析する
    // (src/acoustics/core/SweepDeconvolution, Farina 2000)。
    bool    sweepDeconvolve = false;
    double  sweepStartHz = 20.0;      // 掃引の開始周波数 f1
    double  sweepEndHz   = 20000.0;   // 同 終了周波数 f2
    double  sweepSec     = 5.0;       // 掃引長 T
    bool    sweepHarmonics = false;   // 高調波分離 (THD・次数別レベル) の表示

    // ── G (音の強さ、ISO 3382-1) の基準 (.ofdx "opera_analysis.strength" —
    //    追加キー。既定のままならキー自体を書かない) ──
    // G は「自由音場 10 m の基準録音」との比なので、絶対 SPL 校正
    // (calibrationState/calibrationOffsetDb) とは独立に求まる。前提は
    // 「基準録音と実測 RIR が同じ利得系で録られていること」の 1 点
    // (src/acoustics/core/SoundStrength.h)。
    int     strengthRefMode = 0;         // 0=なし 1=基準録音 (WAV) 2=レベル直接
    QString strengthRefFile;             // mode 1: 自由音場の基準 IR (WAV)
    double  strengthRefLevelDb = -40.0;  // mode 2: 10log10(∫p_ref²dt)
    double  strengthRefDistanceM = 10.0; // 基準録音の音源距離 [m] (規格値 10)

    // ── ST 系の測定条件申告 (.ofdx "opera_analysis.st_condition_declared" —
    //    追加キー。false (既定) ならキー自体を書かない) ──
    // ST_early / ST_late の測定条件 (舞台上・音源から 1 m・空席、
    // ISO 3382-1 Annex C) はデータから検証できない。要求 §3.2 の
    // 3 値表示規則に従い、この自己申告が無い限り値を表示しない。
    bool    stConditionDeclared = false;

    // 位相応答の評価で「直接音」とみなす、直接音の後の長さ [ms]
    // (.ofdx "opera_analysis.phase_window_ms" — 追加キー。既定なら書かない)
    double  phaseWindowMs = 5.0;

    // 可聴化 (AuralizationTab, .ofdx "opera_analysis/auralization")
    QString auralizationDryFile;      // ドライ (無響/近接) 歌唱 WAV
    QString auralizationOutputFile;   // ウェット出力 WAV
    int     auralizationGainMode = 0; // 0=そのまま 1=推奨ゲイン適用 (自動正規化なし)

    // 歌声分析 (VocalAnalysisTab, .ofdx "opera_analysis/vocal")
    // 0 = 声種 (voiceType) プリセットの探索範囲を使う。> 0 で上書き。
    // 校正状態は既存 calibrationState を再利用する (Absolute 時のみ SPL 有効)。
    double  vocalF0MinHz = 0.0;
    double  vocalF0MaxHz = 0.0;

    // 音響ソルバー連携 (AcousticSolverTab, .ofdx "opera_analysis/solver")。
    // backend は AcousticBackend (kernel/AcousticRunner.h) と同順の int
    // (0=None 1=MeasuredRir 2=Statistical 3=ExternalFDTD 4=ExternalGeometric)
    int     solverBackend = 3;
    QString solverExecutable;     // 空 = 探索順による自動解決
    int     solverThreads = 4;    // OMP_NUM_THREADS
    int     solverProcesses = 1;  // >1 で mpiexec -n
};

// ── 水中音響ドメイン拡張 (.ofdx) ────────────────────────────────────────────
struct SSPPoint { double depth_m; double c_mps; };

// 音源から離れた位置で測った音速の断面 (range_km > 0)。音源の位置の断面は UnderwaterOpts::ssp
struct SspSection {
    double range_km = 0.0;
    QVector<SSPPoint> points;
};

// 伝搬経路に沿った海底地形の 1 点 (BELLHOP の .bty 1 行に対応)。
// range_km は音源からの水平距離 [km]、depth_m は海面からの水深 [m]。
struct BathyPoint { double range_km; double depth_m; };

// 計測した指向パターンの 1 点 (角度 [deg] とビーム軸に対する相対レベル [dB])。
// .sbp と同じ並び。読み込みと正規化は io/BeamPatternCsv。
struct BeamPatternPoint {
    double angle_deg = 0.0;
    double level_dB  = 0.0;
};

struct UnderwaterOpts {
    double  waterTemp_C = 15.0;
    double  salinity_psu = 34.5;
    QVector<SSPPoint> ssp;
    // 距離ごとの音速 (.ofdx "underwater.ssp_sections" — 追加キー)。空なら ssp を全部の
    // 距離で使う (従来動作)。断面の間は距離で直線的に補い、最後の断面より先はその値
    QVector<SspSection> sspSections;
    bool    sofar = false;
    QString bottomType = "sand";
    double  bottomC_mps = 1650.0;
    double  bottomRho_kgm3 = 1900.0;
    // 底質の吸収係数 α [dB/λ] — BELLHOP ハーフスペース行の減衰
    // (SSPOPT 'W' = dB/wavelength と整合)。既定 0.5 は従来 BellhopIO に
    // ハードコードされていた砂〜シルト底の代表値 (既定のままなら .env は
    // 従来とバイト一致)。
    double  bottomAlpha_dBlambda = 0.5;
    double  sonarFreq_kHz = 3.5;
    double  sonarSL_dB = 220.0;
    double  rangeMax_km = 50.0;
    // ソナー送信源リスト (.ofdx "underwater.sources" — 追加キー。欠落時は
    // 既定 2 行)。AcousticSourceTab の音源一覧 (水中ドメイン表示) の実体。
    QVector<AcousticSourceRow> sources = defaultSonarSources();

    // ── 測点と伝搬経路 (.ofdx "underwater.site" — 追加キー) ─────────────────
    // OceanEnvironmentTab の緯度・経度・伝搬方位。地形断面のサンプリング経路
    // (測点から方位へ rangeMax_km だけ伸ばした大圏) を決める。
    // 既定値のままなら .ofdx へ書かない (旧ファイルとバイト一致)。
    double  siteLat_deg = 35.0;
    double  siteLon_deg = 140.0;
    double  trackBearing_deg = 90.0;   // 真北 0°・時計回り (90° = 東)

    // ── 海底地形断面 (.ofdx "underwater.bathymetry" — 追加キー) ─────────────
    // 空なら平坦海底 (従来動作) で、.bty も書き出さない。
    QVector<BathyPoint> bathymetry;
    // 断面の出所 (表示と再現性のための記録)。"" = なし、"synthetic" = 合成、
    // それ以外はデータセットのファイル名。
    QString bathySource;

    // ── Bellhop 実行設定 (.ofdx "underwater.bellhop" — 追加キー) ────────────
    // 既定値は従来 BellhopIO がハードコードしていた値なので、触らなければ
    // .env は従来とバイト一致になる。
    QString runMode  = "coherent";    // coherent/incoherent/semicoherent/
                                      // eigenray/ray/arrivals
    QString beamType = "geometric";   // geometric/gaussian/hat/
                                      // cartesian/raycentered
    int     numRays = 0;              // NBEAMS (0 = カーネル自動)
    double  angleMin_deg = -45.0;
    double  angleMax_deg =  45.0;
    double  srcDepth_m = 0.0;         // 0 = 自動 (水深の 10%、従来動作)
    int     numRcvDepth = 201;        // NRD
    int     numRcvRange = 501;        // NR

    // ── 海面 (.ofdx "underwater.surface" — 追加キー) ────────────────────────
    // 海面の粗さ σ [m] = Hs/4 (Hs は有義波高)。**既定は鏡面 (σ = 0) = 従来の .env と
    // 一致**で、「粗さによる損失」を選んだときだけ、反射係数の表 (.trc) として入る
    // (.env の SIGMA は bellhopcxx が読み捨てる)。
    double  waveHeight_m = 1.5;       // 有義波高 Hs
    bool    surfSpecular = true;      // 鏡面として扱う (σ = 0)
    bool    surfBragg = false;        // 粗さによる損失を入れる (σ = Hs/4)
    // 波の形 (ある瞬間の 1 通り) を反射面として入れる。BELLHOP へは .ati、PE へは動く境界。
    // 形にするのは境の波長より長い波で、短い波は上の「粗さによる損失」に残る。
    // 鉛直面 1 枚の計算だけ。既定は入れない (.env も .ofdx も従来とバイト一致)
    bool    surfShape = false;
    double  swellLength_m = 0.0;      // うねりの波長。0 = 風浪 (有義波高で決まるスペクトル)
    double  waveShortest_m = 0.0;     // 形にする最短の波長。0 = 自動
    int     waveSeed = 1;             // 波の並びの番号

    // ── 伝搬損失の項と距離範囲 (.ofdx "underwater.tl" — 追加キー) ───────────
    // 幾何拡散は BELLHOP の解に内在するので切り替えられない。体積吸収
    // (Thorp) は SSPOPT の 4 文字目 'T'。**既定は従来どおり付けない**。
    bool    tlAbsorb = false;         // 体積吸収 (Thorp)
    double  tlRangeMin_km = 0.0;      // 受波器距離の下限 (BELLHOP の R 行の始点)

    // ── 送信指向性 (.ofdx "underwater.beam" — 追加キー) ─────────────────────
    // 指向性を選ぶと射出角の扇を ±ビーム幅/2 と交差させる (ray モデルでの
    // 指向性)。**ビーム内の重み付けは一様**で、実測パターンには .sbp が要る。
    // 既定は無指向 = 従来の射出角範囲そのまま。
    // 3=円形ピストン。.ofdx には directivity = 2 と aperture = "piston" で書く
    // (旧版は directivity を 0..2 に丸めるので 3 を書かない — 旧版で開くと
    //  アレイとして読まれる)。
    int     sonarDir = 0;             // 0=無指向 1=指向性 2=アレイ 3=円形ピストン
    double  beamWidth_deg = 15.0;
    // 指向パターンを BELLHOP の .sbp として渡す (既定は従来どおり渡さない)。
    // 有効にすると射出角の扇は**絞らず**、代わりに角度ごとの相対振幅で
    // 重み付けする (扇で切ると主ローブの外が全く出なくなるため)。
    // 形は sonarDir で決まる (1=ガウス開口 2=一様励振の直線開口 3=円形ピストン)。
    bool    sbpPattern = false;
    double  sbpFloor_dB = -60.0;      // 表の下限 (.sbp は −∞ を持てない)
    // 計測した指向パターン (空 = 上の閉形式を使う)。空でなければ**閉形式より
    // 優先**して .sbp に書く。読み込みは io/BeamPatternCsv (ピークが 0 dB に
    // なるよう平行移動済み — 定数オフセットは音源レベルを変えてしまうため)。
    QVector<BeamPatternPoint> sbpMeasured;
    QString sbpSource;                // 取り込み元のファイル名 (由来の記録)

    // ── 方位方向の広がり (.ofdx "underwater.bearing" — 追加キー) ────────────
    // 0=鉛直面 1 枚 (従来どおり) 1=方位ごとに独立な 2D (Nx2D) 2=3D。
    // TL を計算するモードだけで効く (io/BellhopIO の propagation)。
    int     propagation = 0;
    double  bearingHalf_deg = 60.0;   // 受波する方位の範囲 (伝搬方位の左右)
    int     numBearings = 37;         // 奇数に丸める (中央が伝搬方位)
    int     numBearingRays = 0;       // 3D の方位方向の射線 (0 = 自動)
    // ── 受信波形 (.ofdx "underwater.reception" — 追加キー) ──────────────────
    // 0 は「自動」: 深度は音源と同じ、距離は最大距離、帯域は周波数の 0.75〜1.25 倍、
    // 計算する周波数の数と標本化周波数は設定から決める (tabs/ReceptionPanel)
    double  rxDepth_m = 0.0, rxRange_km = 0.0;
    double  rxLow_kHz = 0.0, rxHigh_kHz = 0.0;
    int     rxPulse = 0;              // 0=インパルス応答だけ 1=単一周波数のバースト 2=周波数掃引
    double  rxPulse_ms = 20.0;
    int     rxRuns = 0;
    int     rxSampleRate = 0;         // [Hz]
    // ── PE (.ofdx "underwater.pe" — 追加キー) ───────────────────────────────
    double  peAngle_deg = 30.0;       // 水平から何度までの波を計算するか
    bool    peFine = false;           // 刻みを半分にする
    // まわりの地形 (.ofdx "underwater.bathymetry_plan")。空なら上の断面を横へ
    // 延ばす。x = 伝搬方位、y = その右向き。−half〜+half の等間隔 n × n 点で、
    // depth_m[iy * n + ix]
    struct BathyPlan {
        int     n = 0;
        double  half_km = 0.0;
        QVector<double> depth_m;
        QString source;
        bool isValid() const
        { return n >= 2 && half_km > 0.0 && depth_m.size() == qsizetype(n) * n; }
    } bathyPlan;
};

// ── 伝送線路タブ (.ofdx "transmission_line") ────────────────────────────────
// 断面形状と材料から準 TEM の閉形式で Z₀ / ε_eff / γ / S を出す
// (`core/TransmissionLine`)。既定値は FR-4 上の 50 Ω 級マイクロストリップ。
// 任意の断面の多導体線路 (.ofdx "transmission_line.cross_section")。寸法は mm。
// 既定は、厚い導体の差動マイクロストリップ (計算はしない)
struct CrossSectionOpts {
    struct Layer { double h_mm, epsr, tanD; };              // 下から順
    struct Conductor {
        bool   round;
        double x_mm, y_mm, w_mm, top_mm, t_mm;              // top_mm 0 = 下底と同じ幅
        int    net;                                         // 0 = 地導体
    };
    bool show = false, bottomPlane = true, topPlane = false;
    QVector<Layer> layers{ { 0.2, 4.3, 0.02 } };
    QVector<Conductor> conductors{ { false, -0.2, 0.2, 0.2, 0.0, 0.035, 1 },
                                   { false, 0.2, 0.2, 0.2, 0.0, 0.035, 2 } };
};

struct TransmissionLineOpts {
    // 0=マイクロストリップ 1=ストリップライン 2=同軸 3=平行2線 4=コプレーナ
    int     kind = 0;
    double  w_mm = 3.0;        // 線路幅 / CPW の中心導体幅
    double  h_mm = 1.6;        // 基板厚 / ストリップラインの地板間隔
    double  a_mm = 0.5;        // 同軸の内導体半径
    double  b_mm = 1.68;       // 同軸の外導体内半径
    double  d_mm = 3.0;        // 平行 2 線の中心間隔
    double  dia_mm = 1.0;      // 平行 2 線の線径
    double  slot_mm = 0.3;     // CPW のスロット幅
    double  epsr = 4.4;
    double  tanD = 0.02;
    double  sigma_Sm = 5.8e7;  // 導体導電率 (0 = 無損失)
    double  length_mm = 50.0;
    double  freq_GHz = 1.0;
    double  z0Ref_ohm = 50.0;
    int     ports = 2;
    // ── 1 点でつないだ線路 (.ofdx "transmission_line.junction" — 追加キー) ──
    // ports ≥ 3 のとき、この線路 (端子 1) の先で分かれる線路 (端子 2 から順に)。
    // 行が足りない端子はこの線路と同じ寸法 (core/LineJunction)
    struct Arm { double w_mm = 0.0, length_mm = 0.0; };
    QVector<Arm> arms;
    double  isolation_ohm = 0.0;      // 端子 2 以降から共通点への抵抗 (0 = 無し)
    // ── アイダイアグラム (.ofdx "transmission_line.eye" — 追加キー) ───────
    // 線路の S21(f) を掛けた受信波形を 1 UI ごとに折り返した図 (core/EyeDiagram)。
    // 既定は従来どおり計算しない (出力もバイト一致のまま)。
    bool    eyeShow = false;
    double  eyeBitRate_Gbps = 1.0;
    int     eyePrbsOrder = 7;         // 周期 2^n − 1 ビット
    double  eyeRise_ps = 0.0;         // 送信波形の遷移時間 (0 = 矩形)
    // ── クロストーク (.ofdx "transmission_line.coupled" — 追加キー) ────────
    // 同じ線路をもう 1 本、間隔 gap で並べたときの NEXT / FEXT (core/CoupledLines)
    bool    xtalkShow = false;
    double  xtalkGap_mm = 3.0;
    // ── 不連続部 (.ofdx "transmission_line.discontinuity" — 追加キー) ──────
    // マイクロストリップの直角ベンドと幅のステップの等価回路 (core/Discontinuity)。
    // ステップはこの線路 (幅 w_mm) から幅 discStepW2_mm の線路へ移る段差。
    bool    discBend = false;
    bool    discBendMiter = false;    // 50% 留め切り (false = 直角そのまま)
    bool    discStep = false;
    double  discStepW2_mm = 1.0;
    // 対称ギャップ (間隔 discGapS_mm) — 追加キー gap / gap_s_mm (既定なら書かない)
    bool    discGap = false;
    double  discGapS_mm = 0.2;
    // ギャップの先の線路幅 (0 = この線路と同じ幅の対称ギャップ) — 追加キー gap_w2_mm
    // (0 なら書かない)
    double  discGapW2_mm = 0.0;
    // T 分岐 (主線路は幅 w_mm のまま、分岐の幅 discTeeW3_mm) — 追加キー tee / tee_w3_mm
    bool    discTee = false;
    double  discTeeW3_mm = 1.0;
    // T 分岐の主線路の反対側 (ポート 2) の幅 (0 = この線路と同じ幅) — 追加キー tee_wb_mm
    double  discTeeWb_mm = 0.0;
    // クロス (この線路と幅 discCrossW2_mm の線路が交差) — 追加キー cross / cross_w2_mm
    bool    discCross = false;
    double  discCrossW2_mm = 1.0;
    CrossSectionOpts section;
    // 表示の取捨 (既定はモックのチェック状態そのまま)
    bool    showBeta = true, showVp = false, showVg = false;
    bool    showAlpha = true, showEpsEff = true;
    bool    showSmag = true, showIL = true, showRL = true;
    bool    showDelay = false, showTouchstone = true;
    bool    z0FreqDep = true;  // Z₀(f) を 3 点で出す
    bool    z0ReIm = false;    // 複素 Z₀ を出す
};

// ── 電波伝搬タブ (.ofdx "channel") ──────────────────────────────────────────
// 間取り (壁の線) の中の反射と透過 (em/FloorPlan)。材料は em/FloorPlan の材料表の key
struct FloorPlanOpts {
    struct Wall {
        double  x1, y1, x2, y2;                  // 中心線の両端 [m] (図の中心が原点)
        QString material;
        double  thickness_mm, height_m;          // 高さ 0 = 天井まで
    };
    bool    use = false;
    QVector<Wall> walls;
    bool    materials = true;                    // false = 壁 1 枚ごとに決まった損失
    double  wallLoss_dB = 10.0;
    QString floor = QStringLiteral("concrete"), ceiling = QStringLiteral("ceiling");   // 空 = 無し
    double  ceiling_m = 2.7;
    int     order = 2;                           // 反射の回数の上限
    bool    coherent = false;                    // 位相も入れて足す
    double  linkX_m = 3.0, linkY_m = 2.0;        // 遅延と角度の分布を調べる受信点
};
struct ChannelOpts {
    int     env = 0, band = 1;
    double  indoorN = 30.0;
    bool    largeCity = false;
    int     apCount = 4, apLayout = 0;           // 配置 0 = 円周 / 1 = 座標
    double  apRadius_m = 50.0;
    QString apCoords = QStringLiteral("-50, 0\n50, 0");
    bool    mimo = true, beamforming = true;
    int     quantity = 0;                        // 図の量 0 = 受信電力 / 1 = SINR
    double  threshold_dBm = -90.0;
    int     rxKind = 0;                          // 0 = 格子 / 1 = 経路 / 2 = 指定点
    QString rxCoords = QStringLiteral("-80, -40\n0, 20\n80, -40");
    double  freq_GHz = 3.5, dist_m = 100.0, hTx_m = 10.0, hRx_m = 1.5;
    double  eirp_dBm = 30.0, gRx_dBi = 0.0, bw_MHz = 100.0, nf_dB = 7.0, reflection = 1.0;
    FloorPlanOpts plan;
};

// ── 発熱・SAR・温度の計算 (.ofdx "thermal") ─────────────────────────────────
// 結果の HDF5 から kernel/FieldHeating が計算する。材料ごとの値は Material::thermal。
// 既定のままなら .ofdx に書かない。
struct ThermalOpts {
    double power_W = 1.0;                        // 給電の合計の電力
    bool   available = false;                    // true = 供給電力 (反射して戻る分を含む)
    double density_Wm2 = 10.0;                   // 平面波の入射電力密度
    double film_Wm2K = 10.0;                     // 空気に触れる面の熱伝達率
    int    edge = 0;                             // 計算領域の端 0 = 空気へ / 1 = 断熱 / 2 = 温度固定
    double time_min = 30.0;                      // 加熱時間
    MaterialThermal conductor;                   // 完全導体 (材料番号 1)
};

// ── 公差タブのばらつき要因の上書き (.ofdx "tolerance.sources") ──────────────
// 公差タブの要因表は、ドメインごとの既定値 (ToleranceTab 内の表) から作る。
// 利用者が編集した行だけをここに持ち、表を作り直すときに既定値へ重ねる。
// 1 行も編集していなければ空のままで、.ofdx にはキー自体を書かない。
struct ToleranceSource {
    QString domain;            // "em" / "optical" / "acoustic" / "underwater"
    QString key;               // 要因の識別子 (I18n キー。表示名とは別)
    bool    enabled = true;
    double  center = 0.0;
    double  spread = 0.0;      // σ / 半幅 / 尺度 (分布による)
};

// ── メッシュ細分化領域 (.ofdx "geometry.refine_regions") ────────────────────
// GeometryTab「細分化領域」表の 1 行。局所的に格子を細かく (あるいは粗く)
// したい直方体領域の *定義* で、利用者が入力するデータそのもの。
// 細分化エンジン (サブグリッド / AMR) は未実装なので、現状この定義は
//   (a) .ofdx への保存、(b) 現在の基本格子から数えたセル増加量の見積り
// にのみ使われ、実際の格子・.ofd の出力は一切変えない (タブに注記あり)。
// 既定は空リスト = キーを書き出さない (旧 .ofdx とバイト一致)。
struct RefineRegion {
    bool    enabled = true;
    QString name;
    double  min_m[3] = { 0, 0, 0 };   // 領域下限 (x,y,z) [m]
    double  max_m[3] = { 0, 0, 0 };   // 領域上限 (x,y,z) [m]
    double  ratio = 3.0;              // 分割比 r (1 セル → r³ セル。<1 で粗く)
};

// ── 回路系電磁解析のポート定義 (.ofdx "circuit.ports") ──────────────────────
// CircuitSolversTab「ポート定義」表の 1 行。PEEC / FEM 抽出のポート (励振点と
// その基準導体) の *定義* で、利用者が入力するデータそのもの。
// 抽出エンジンは別リポジトリのカーネル側にあり GUI からの起動は未実装なので、
// 現状この定義は .ofdx への保存だけに使われる (タブに注記あり)。
struct CircuitPortRow {
    enum Kind { Lumped = 0, Probe = 1 };   // 集中ポート / 内部観測
    bool    enabled = true;
    QString name;
    int     kind = Lumped;
    QString net;      // 接続ネット名 (自由記述)
    QString ref;      // 基準導体名 (自由記述)

    // ── 抽出ソルバ (OpenPEEC / OpenFEM) へ渡す実体 (.ofdx 追加キー) ─────────
    // PEEC はポートを「節点 2 点」で与えるため、端点の座標が要る。
    // 既定は原点同士 (= 未設定) で、その状態のポートは入力生成から除外する
    // (0 長のポートを黙ってカーネルへ渡さない)。
    double  x1_m = 0.0, y1_m = 0.0, z1_m = 0.0;   // 端子 A
    double  x2_m = 0.0, y2_m = 0.0, z2_m = 0.0;   // 端子 B (基準側)
    double  z0_ohm = 50.0;                        // 基準抵抗

    // 端点が与えられているか (両端が一致していたらポートとして成立しない)
    bool hasEndpoints() const
    {
        return !(x1_m == x2_m && y1_m == y2_m && z1_m == z2_m);
    }
};

// 取り込んだ基板で、パッドの間に置くポート / 抵抗 (.ofdx "circuit.board")
struct BoardTerminal {
    int     kind = 0;      // 0 = ポート, 1 = 抵抗・短絡
    QString a, b;          // パッド名 "U1.3"
    double  ohm = 50.0;    // 基準抵抗 / 抵抗値

    bool operator==(const BoardTerminal &o) const
    { return kind == o.kind && a == o.a && b == o.b && ohm == o.ohm; }
};

// 回路系電磁解析で読み込んだ基板 (.ofdx "circuit.board" — 追加キー)。
// ファイルの中身は持たず場所だけを覚える。files が空なら .ofdx へ書かない。
struct CircuitBoard {
    QStringList files;             // 絶対パス (.ofdx には、隣や下なら相対で書く)
    QVector<BoardTerminal> terminals;
    // Gerber は層構成を持たないので利用者が与える (KiCad では使わない)
    double  thick_mm = 1.6, copper_um = 35.0, epsr = 4.5, tand = 0.02;
};

// SPICE で解く回路 (.ofdx "circuit.spice" — 追加キー)。netlist が空なら書かない。
// 数値は SPICE の表記 ("1n" / "1meg") のまま持つ。
struct CircuitSpice {
    QString netlist;                  // 絶対パス (.ofdx には、隣や下なら相対で書く)
    QVector<QPair<QString, QString>> connections;   // PEEC のポート → 回路の節点
    bool    insert = true;            // 抽出した等価回路を挿す
    bool    compare = true;           // 寄生の無い場合も解いて比べる
    bool    tran = true, ac = true;
    QString tstep = QStringLiteral("1n"), tstop = QStringLiteral("1u");
    QString acPoints = QStringLiteral("20");
    QString f0 = QStringLiteral("1k"), f1 = QStringLiteral("1g");
    QString probes;                   // 電圧を見る節点 (空白区切り)
};

// ── 回路系抽出ソルバの設定 (.ofdx "circuit.solver" — 追加キー) ──────────────
// CircuitSolversTab の抽出フォームの実体。既定値のままなら .ofdx へ書かない。
struct CircuitOpts {
    // 抽出ソルバ: 0 = PEEC (OpenPEEC), 1 = 準静的 FEM (OpenFEM),
    // 2 = 渦電流 FEM (OpenFEM analysis=F)
    int     solver = 0;
    // 周波数掃引 [Hz] — div = 0 なら単一周波数 (fmin)
    double  fmin_Hz = 1e6, fmax_Hz = 1e9;
    int     fdiv = 40;
    bool    fLog = true;              // true = 対数掃引
    // PEEC の任意機能 (キー省略時はカーネル既定 = 無効で従来動作)
    bool    peecCapacitance = true;   // 電位係数 P → 節点容量
    bool    peecSkinEffect = true;    // 表皮効果
    bool    peecRetardation = false;  // 遅延 (フルウェーブ)
    double  peecMesh_mm = 5.0;        // 導体分割幅 [mm]
    double  peecSigma_Spm = 5.8e7;    // 導体の導電率 [S/m] (既定: 銅)
    bool    peecSpice = false;        // 等価回路を peec.cir にも書く
    // FEM 側の解析種別 (OpenFEM の analysis キー: "C L" / "R" / "F" 等)
    QString femAnalysis = "C L";
    double  femVoltage_V = 1.0;
};

// 新規プロジェクト / .ofdx 欠落時の既定 3 行。値は「初期値」であって
// 抽出結果ではない (利用者が表で編集し .ofdx に保存される)。
QVector<CircuitPortRow> defaultCircuitPorts();

// ── 散乱解析の入射角スイープ (.ofdx "scattering") ───────────────────────────
// ScatteringTab「入射角スイープ (バイスタティック)」の設定。
//
// カーネル (OpenFDTD) は 1 回の実行につき planewave = θ φ pol を 1 組しか
// 受け付けない。したがってスイープは **GUI 側が N 回実行を回す** もので、
// カーネルの改修は要らない (kernel/SweepRunner が担う)。
// 既定のまま (enabled = false) なら .ofdx にキーを書かない — 後方互換。
struct ScatteringOpts {
    bool   sweepEnabled = false;
    // 振る角度 [deg]。axis: 0 = θ, 1 = φ
    int    sweepAxis = 0;
    double sweepFrom_deg = 0.0;
    double sweepTo_deg = 180.0;
    int    sweepPoints = 37;

    // 1 点あたりの実行が成立する最低条件を満たすか (点数 >= 2、範囲が有限)
    bool sweepValid() const
    {
        return sweepPoints >= 2 && sweepFrom_deg != sweepTo_deg;
    }
};

// ── フォトニック回路のネットリスト (.ofdx "schematic.netlist") ──────────────
// SchematicTab「ネットリスト」表の 1 行。要素間の接続 (from/to) と、その
// 接続で想定する波長範囲の自由記述 (計算には使わない)。
struct PhotonicNetRow {
    bool    enabled = true;
    QString from;         // 例 "LASER1.out"
    QString to;           // 例 "MZI1.in1"
    QString wavelength;   // 例 "1530~1570nm" / "—"
};

// 光回路の素子 1 個の種類と寸法 (.ofdx "schematic.elements")。利用者が入力するか
// ファイルから読んだものだけを持つ (意味は core/PhotonicElements)。NaN = 未入力
struct PhotonicElementRow {
    QString name;                 // ネットリストの素子名 "MZI1"
    QString type;                 // "waveguide" など。空 = 不明
    double  length_um = std::numeric_limits<double>::quiet_NaN();
    double  ratio = std::numeric_limits<double>::quiet_NaN();    // パワーの割合
    double  loss_dB = 0.0;
    double  phase_rad = 0.0;
    QString ports;                // 端子の割り当て "in=o1, out1=o2" (空 = 自動)
    QString file;                 // S パラメータのファイル (type "sparam")
};

// 新規プロジェクト / .ofdx 欠落時の既定 5 行 (初期値)。
QVector<PhotonicNetRow> defaultPhotonicNetlist();

// ── モニター定義 (.ofdx "monitors") ─────────────────────────────────────────
// MonitorsTab「モニター一覧」表の 1 行。利用者が入力するデータそのもので、
// 追加・削除・編集が .ofdx へ保存される。type は MonitorsTab のモニタータイプ
// ID (ASCII の安定語 — 表示名は言語で変わるので保存しない)。
// モニター駆動の後処理は未実装なので、この表は観測点の *定義* であり
// カーネル入力 (.ofd) には出力されない (タブに注記あり)。
struct MonitorRow {
    bool    enabled = true;
    QString type;     // "point" / "plane" / "ntff" … (MonitorsTab kAddTypes[].id)
    QString name;     // 例 "E_probe"
    QString region;   // 位置・範囲 (自由記述, 例 "(0.02, 0, 0.001)")
    QString band;     // 周波数/波長・周波数帯 (自由記述, 例 "2.5 GHz")
};

inline bool operator==(const MonitorRow &a, const MonitorRow &b)
{
    return a.enabled == b.enabled && a.type == b.type && a.name == b.name
        && a.region == b.region && a.band == b.band;
}

// 新規プロジェクト / .ofdx 欠落時の既定行 (ドメイン別の「初期値」であって
// 実行結果ではない)。値は mock (ansys-tabs.jsx MonitorsTab) の初期表示。
// 水中音響は室内音響と同じ初期構成を使う。
inline QVector<MonitorRow> defaultMonitors(Domain d)
{
    auto row = [](bool on, const char *type, const char *name,
                  const char *region, const char *band) {
        MonitorRow r;
        r.enabled = on;
        r.type = QString::fromUtf8(type);
        r.name = QString::fromUtf8(name);
        r.region = QString::fromUtf8(region);
        r.band = QString::fromUtf8(band);
        return r;
    };
    if (d == Domain::Optical)
        return {
            row(true,  "plane",  "T_drop",      "Z=2.5μm 面",
                "1500~1600 nm (201pt)"),
            row(true,  "mode",   "thru_mode",   "X=10μm, TE₀",  "1550 nm"),
            row(true,  "volume", "E_field_3D",  "[-2,2]³ μm",   "1550 nm"),
            row(false, "movie",  "propagation", "Y=0 面",       "時間 0~50fs"),
            row(false, "ntff",   "far_field",   "θ:-90~90° φ:0~360°", "1550 nm"),
        };
    if (d == Domain::Acoustic || d == Domain::Underwater)
        return {
            row(true,  "point", "P1_center",    "(0, 1.2, 8)", "63Hz~16kHz"),
            row(true,  "line",  "mic_array",    "Y=1.2m 線",   "全帯域"),
            row(true,  "irf",   "IRF_response", "P1, P2, P3",  "時間 0~3s"),
            row(false, "plane", "SPL_floor",    "Y=1.2m 面",   "1kHz"),
        };
    return {
        row(true,  "point",  "E_probe",   "(0.02, 0, 0.001)", "2.5 GHz"),
        row(true,  "global", "impedance", "feed #1",          "2~3 GHz"),
        row(true,  "plane",  "E_surface", "Z=1mm 面",         "2.5 GHz"),
        row(false, "ntff",   "far_field", "全方向",           "2.5 GHz"),
    };
}

// まだ利用者が編集していない (どれかのドメインの既定そのままの) 一覧か。
// ドメイン切替時に「既定のまま」のときだけ新ドメインの既定へ差し替えるために使う
// (利用者が編集した一覧は勝手に捨てない)。
inline bool isDefaultMonitorSet(const QVector<MonitorRow> &rows)
{
    for (Domain d : { Domain::EM, Domain::Optical, Domain::Acoustic,
                      Domain::Underwater })
        if (rows == defaultMonitors(d)) return true;
    return false;
}

// ── 解析グループ (.ofdx "analysis_groups") ──────────────────────────────────
// AnalysisGroupsTab「登録済みグループ」表の 1 行。モニターの組と、その組から
// 得たい出力の自由記述。ポスト処理スクリプトの実行は未実装なので、この表は
// 解析単位の *定義* であり計算には渡されない (タブに注記あり)。
struct AnalysisGroupRow {
    bool    enabled = false;
    QString name;      // 例 "Antenna patterns"
    QString monitors;  // 含まれるモニター (自由記述, 例 "6 box monitors")
    QString output;    // 出力 (自由記述, 例 "遠方界・ゲイン・効率")
    // 実行するスクリプトのパス (.ofdx "analysis_groups[].script" — 追加キー)。
    // **空のときは .ofdx に書かない**ので、使わない限り出力はバイト一致のまま。
    QString script;
};

inline bool operator==(const AnalysisGroupRow &a, const AnalysisGroupRow &b)
{
    return a.enabled == b.enabled && a.name == b.name
        && a.monitors == b.monitors && a.output == b.output
        && a.script == b.script;
}

// 新規プロジェクト / .ofdx 欠落時の既定行 (ドメイン別の「初期値」)。
// 値は mock (ansys-workflow.jsx AnalysisGroupsTab) の初期表示で、
// 上位 2 行だけ有効というのも mock のまま。
inline QVector<AnalysisGroupRow> defaultAnalysisGroups(Domain d)
{
    auto row = [](bool on, const char *name, const char *mons,
                  const char *out) {
        AnalysisGroupRow r;
        r.enabled = on;
        r.name = QString::fromUtf8(name);
        r.monitors = QString::fromUtf8(mons);
        r.output = QString::fromUtf8(out);
        return r;
    };
    if (d == Domain::Optical)
        return {
            row(true,  "Q-factor analyzer",     "3 time monitors",
                "Q値, 共振λ, FWHM"),
            row(true,  "Transmission spectrum", "2 frequency monitors",
                "T(λ), R(λ)"),
            row(false, "Mode source coupler",   "1 mode monitor", "結合効率, η"),
            row(false, "NTFF analyzer",         "6 box monitors", "遠方界 E(θ,φ)"),
            row(false, "S-matrix extractor",    "N port monitors",
                ".s2p Touchstone"),
            row(false, "Polarization analyzer", "1 plane monitor",
                "Stokes parameters"),
        };
    if (d == Domain::Acoustic)
        return {
            row(true,  "RT60 calculator",   "3 point monitors",
                "RT60(オクターブ)"),
            row(true,  "Clarity (C80/D50)", "3 point monitors", "C80, D50, STI"),
            row(false, "Auralization",      "binaural monitor",
                ".wav (HRTF畳み込み)"),
            row(false, "Spatial impulse",   "line monitors", "反射面別エネルギー"),
        };
    if (d == Domain::Underwater)
        return {
            row(true,  "TL analyzer",     "range monitors", "TL(range, depth)"),
            row(true,  "Eigenray finder", "point monitors", "τ, θ, E"),
            row(false, "Beam pattern",    "sphere monitor", "ソナー指向性 B(θ,φ)"),
        };
    return {
        row(true,  "Antenna patterns", "6 box monitors",  "遠方界・ゲイン・効率"),
        row(true,  "S-parameter",      "N port monitors", "S11/S21 .sNp"),
        row(false, "VSWR",             "feed monitor",    "VSWR(f)"),
        row(false, "SAR analyzer",     "volume monitor",  "局所/全身SAR"),
    };
}

inline bool isDefaultAnalysisGroupSet(const QVector<AnalysisGroupRow> &rows)
{
    for (Domain d : { Domain::EM, Domain::Optical, Domain::Acoustic,
                      Domain::Underwater })
        if (rows == defaultAnalysisGroups(d)) return true;
    return false;
}

// ── tidy3d クラウドバックエンド (光ドメイン専用, .ofdx) ─────────────────────
struct Tidy3dOpts {
    QString projectName = "openfdtd-x";
    QString resolution  = "medium";   // coarse / medium / fine
    bool    autoPml     = true;
    // ── エクスポートへの追加設定 (.ofdx "tidy3d" の追加キー) ────────────────
    // 既定値は「生成スクリプトが従来と 1 バイトも変わらない」側に置いてある:
    // subpixel は tidy3d 自身の既定が True なので、True のときは書かない
    // (書かない = ライブラリ既定を使う、で意味が一致する)。
    bool    subpixel = true;          // サブピクセル平均化
    bool    dftMonitors = true;       // モニターで時間 DFT 記録
                                      // (false = td.FieldTimeMonitor で時間波形)
    int     priority = 0;             // 0=通常 1=高 (スクリプトには注記として出す)
};

// ────────────────────────────────────────────────────────────────────────────
class Project : public QObject {
    Q_OBJECT
public:
    explicit Project(QObject *parent = nullptr);

    Domain activeDomain() const { return m_domain; }

    GeneralOpts        &general()     { return m_general; }
    MeshAxis           &mesh(int axis) { return m_mesh[axis]; }   // 0=x 1=y 2=z
    QVector<Material>  &materials()   { return m_materials; }
    QVector<Load>      &loads()       { return m_loads; }
    QVector<Geometry>  &geometries()  { return m_geometries; }
    QVector<Feed>      &feeds()       { return m_feeds; }
    PlaneWave          &planewave()   { return m_planewave; }
    QVector<Probe>     &probes()      { return m_probes; }
    PostOpts           &post()        { return m_post; }
    OpticalOpts        &optical()     { return m_optical; }
    DisplayOpticsOpts  &displayOptics() { return m_displayOptics; }
    IlluminationOpts   &illumination()  { return m_illumination; }
    AcousticOpts       &acoustic()    { return m_acoustic; }
    OperaAcousticSettings &operaAcoustic() { return m_operaAcoustic; }
    UnderwaterOpts     &underwater()  { return m_underwater; }
    TransmissionLineOpts &tline()    { return m_tline; }
    ChannelOpts          &channel()  { return m_channel; }
    ThermalOpts          &thermal()  { return m_thermal; }
    Tidy3dOpts         &tidy3d()      { return m_tidy3d; }
    QVector<RefineRegion> &refineRegions() { return m_refineRegions; }
    QVector<ToleranceSource> &toleranceSources() { return m_toleranceSources; }
    QVector<CircuitPortRow> &circuitPorts() { return m_circuitPorts; }
    CircuitOpts &circuit() { return m_circuit; }
    CircuitBoard &circuitBoard() { return m_circuitBoard; }
    CircuitSpice &circuitSpice() { return m_circuitSpice; }
    ScatteringOpts &scattering() { return m_scattering; }
    QVector<PhotonicNetRow> &photonicNetlist() { return m_photonicNet; }
    QVector<PhotonicElementRow> &photonicElements() { return m_photonicElems; }
    QVector<MonitorRow>     &monitors()       { return m_monitors; }
    QVector<AnalysisGroupRow> &analysisGroups() { return m_analysisGroups; }

    const GeneralOpts       &general()    const { return m_general; }
    const MeshAxis          &mesh(int axis) const { return m_mesh[axis]; }
    const QVector<Material> &materials()  const { return m_materials; }
    const QVector<Load>     &loads()      const { return m_loads; }
    const QVector<Geometry> &geometries() const { return m_geometries; }
    const QVector<Feed>     &feeds()      const { return m_feeds; }
    const PlaneWave         &planewave()  const { return m_planewave; }
    const QVector<Probe>    &probes()     const { return m_probes; }
    const PostOpts          &post()       const { return m_post; }
    const OpticalOpts       &optical()    const { return m_optical; }
    const DisplayOpticsOpts &displayOptics() const { return m_displayOptics; }
    const IlluminationOpts  &illumination()  const { return m_illumination; }
    const AcousticOpts      &acoustic()   const { return m_acoustic; }
    const OperaAcousticSettings &operaAcoustic() const { return m_operaAcoustic; }
    const UnderwaterOpts    &underwater() const { return m_underwater; }
    const TransmissionLineOpts &tline() const { return m_tline; }
    const ChannelOpts          &channel() const { return m_channel; }
    const ThermalOpts          &thermal() const { return m_thermal; }
    const Tidy3dOpts        &tidy3d()     const { return m_tidy3d; }
    const QVector<RefineRegion> &refineRegions() const { return m_refineRegions; }
    const QVector<ToleranceSource> &toleranceSources() const { return m_toleranceSources; }
    const QVector<CircuitPortRow> &circuitPorts() const { return m_circuitPorts; }
    const CircuitOpts &circuit() const { return m_circuit; }
    const CircuitBoard &circuitBoard() const { return m_circuitBoard; }
    const CircuitSpice &circuitSpice() const { return m_circuitSpice; }
    const ScatteringOpts &scattering() const { return m_scattering; }
    const QVector<PhotonicNetRow> &photonicNetlist() const { return m_photonicNet; }
    const QVector<PhotonicElementRow> &photonicElements() const { return m_photonicElems; }
    const QVector<MonitorRow>     &monitors()       const { return m_monitors; }
    const QVector<AnalysisGroupRow> &analysisGroups() const { return m_analysisGroups; }

    // Lines from a loaded .ofd that the GUI doesn't model — preserved verbatim
    // on save so a hand-edited file survives a GUI round trip.
    QStringList &extraLines() { return m_extraLines; }
    const QStringList &extraLines() const { return m_extraLines; }

    // .ofdx の未知キー (読み込んだファイルにあって、この版が書き戻さないもの)。
    // OfdxIO::load が「ファイル − 再シリアライズ結果」の差分として計算し、
    // OfdxIO::serialize が保存時にマージして書き戻す (ADR-0003 案B)。
    QJsonObject &ofdxExtra() { return m_ofdxExtra; }
    const QJsonObject &ofdxExtra() const { return m_ofdxExtra; }

    // geometries() の 0 起点 at に行を挿入した / at の行を削除した。
    // geometry を 1 起点の番号で指す行 — acoustic.obstacles / room.fill と、GUI が
    // 編集せず未知キーとして保持している acoustic.ga.obstacles — の番号を
    // 追随させる (ADR-0012 Decision 4)。
    void geometryInserted(int at);
    void geometryRemoved(int at);

    QString filePath() const { return m_filePath; }
    void    setFilePath(const QString &p) { m_filePath = p; }

    // 未保存の変更があるか。changed() が出るたびに立ち、load/save で下りる。
    // 「保存を押したのに何も起きない (ように見える)」を防ぐための状態で、
    // タイトルバーの * とステータスバーの通知がこれを見る。
    bool isModified() const { return m_dirty; }
    void setModified(bool m);

    qint64 totalCells() const;
    double estimatedMemoryMB() const;
    double courantDt() const;    // CFL timestep estimate from min spacing

    void clear();                // reset to the default new-project state

    // Persistence (implemented in io/OfdIO.cpp; these are thin wrappers)
    bool load(const QString &path, QString *err = nullptr);  // .ofd + .ofdx
    bool save(const QString &path, QString *err = nullptr);

public slots:
    void setActiveDomain(ofd::Domain d);
    void touch() { emit changed(); }   // call after editing through references

signals:
    // load() は、全部読み終わってから loaded → domainChanged → changed の順に
    // 1 回ずつ出す (domainChanged は、ドメインが変わらなくても出す)。
    void domainChanged(ofd::Domain);
    void changed();    // structural change → viewport / tree / statusbar refresh
    void loaded();     // file (re)loaded → all tabs re-read their widgets
    void materialsEdited();  // 別タブが materials() を書き換えた → MaterialTab 再表示
    void modifiedChanged(bool modified);  // 未保存状態が変わった

private:
    Domain  m_domain = Domain::EM;
    QString m_filePath;
    bool    m_dirty = false;   // 未保存の変更 (isModified)

    GeneralOpts        m_general;
    MeshAxis           m_mesh[3];
    QVector<Material>  m_materials;
    QVector<Load>      m_loads;
    QVector<Geometry>  m_geometries;
    QVector<Feed>      m_feeds;
    PlaneWave          m_planewave;
    QVector<Probe>     m_probes;
    PostOpts           m_post;
    OpticalOpts        m_optical;
    DisplayOpticsOpts  m_displayOptics;
    IlluminationOpts   m_illumination;
    AcousticOpts       m_acoustic;
    OperaAcousticSettings m_operaAcoustic;
    UnderwaterOpts     m_underwater;
    TransmissionLineOpts m_tline;
    ChannelOpts          m_channel;
    ThermalOpts          m_thermal;
    Tidy3dOpts         m_tidy3d;
    QVector<RefineRegion> m_refineRegions;   // 既定は空 (.ofdx へ書かない)
    QVector<ToleranceSource> m_toleranceSources;   // 既定は空 (.ofdx へ書かない)
    // 既定行のままなら .ofdx へキーを書かない (旧ファイルとバイト一致)
    QVector<CircuitPortRow> m_circuitPorts = defaultCircuitPorts();
    CircuitOpts m_circuit;
    CircuitBoard m_circuitBoard;
    CircuitSpice m_circuitSpice;
    ScatteringOpts m_scattering;
    QVector<PhotonicNetRow> m_photonicNet = defaultPhotonicNetlist();
    QVector<PhotonicElementRow> m_photonicElems;
    // モニター定義 / 解析グループも既定のままなら .ofdx へキーを書かない。
    // 既定は「新規プロジェクトのドメイン (EM)」のもので、ドメイン切替時に
    // 既定のままなら各タブが新ドメインの既定へ差し替える。
    QVector<MonitorRow>       m_monitors = defaultMonitors(Domain::EM);
    QVector<AnalysisGroupRow> m_analysisGroups = defaultAnalysisGroups(Domain::EM);
    QStringList        m_extraLines;
    QJsonObject        m_ofdxExtra;
};

} // namespace ofd
