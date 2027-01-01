// SweepRunner.h — 1 つのパラメータを振って同じカーネルを N 回まわす。
//
// なぜ GUI 側なのか:
//   OpenFDTD のカーネルは 1 回の実行につき `planewave = θ φ pol` を 1 組しか
//   受け付けない (sol/input_data.c)。したがって「入射角スイープ」は
//   カーネルの改修ではなく **同じ入力の θ 違いを N 回走らせる** ことで実現
//   する。ここはその司会進行だけを持ち、実行そのものは Runner に委ねる。
//
// 動作:
//   1. plan() が振る値の列を作る (純関数 — selftest が直接検証する)
//   2. 各点で base プロジェクトを複製 → applyPoint() で値を差し替え
//      → <baseDir>/sweep_NNN/ へ .ofd を書き出して Runner を起動
//   3. 1 点終わるごとに <kernel>.log / far1d.log を読んで結果を集める
//   4. 全点終了で finished(true)
//
// 直列実行なのは、カーネルが OpenMP でコアを使い切るため (同時実行すると
// 1 点あたりが遅くなるだけで総時間は縮まない)。
#pragma once
#include <QObject>
#include <functional>
#include <QString>
#include <QVector>

#include "Runner.h"
#include "../core/UnitResize.h"
#include "../io/KernelResultReader.h"

namespace ofd {

class Project;

// 何を振るか
enum class SweepKind {
    PlaneWaveTheta,   // 平面波の入射角 θ [deg]
    PlaneWavePhi,     // 同 φ [deg]
    MeshRefine,       // メッシュ分割数の倍率 (収束テスト。値は倍率そのもの)
    MetaSize,         // メタサーフェスの寸法 [nm] (円の直径 / 十字の腕の長さ)
};

// モンテカルロ用: 1 サンプルで **複数のパラメータを同時に** 動かす。
// SweepKind は 1 軸を振るためのもので、ばらつき解析には足りない。
enum class SweepParam {
    PlaneWaveTheta,      // θ [deg] (絶対値)
    PlaneWavePhi,        // φ [deg] (絶対値)
    PlaneWavePol,        // 偏波 (1 = V, 2 = H)
    MeshRefine,          // メッシュ分割数の倍率
    MaterialEpsrDelta,   // 材料 index の比誘電率へ加算する差分
    PhcCornerR,          // フォトニック結晶の導波路の曲がりの角の円: 半径 r/a (0 = 変えた列と同じ)
    PhcCornerShift,      // 同、外側へずらす量 [a]。どちらも形状を作り直す (core/PhcScene)
    UnitSize,            // ユニット index (0 始まり) の axis 方向の寸法 [m] (絶対値)
};

struct SweepColumn {
    SweepParam param = SweepParam::MaterialEpsrDelta;
    int        index = 1;      // MaterialEpsrDelta のとき材料番号
    QString    label;          // 表示用 (「比誘電率 εr」等)
    double     scale = 1.0;    // samples の値に掛けてから当てる (mm の表 → m なら 1e-3)
    // UnitSize のとき: 向き (0=x, 1=y, 2=z) と、寸法を変えるとき固定する側
    int          axis = 0;
    ResizeAnchor anchor = ResizeAnchor::Center;
};

struct SweepConfig {
    SweepKind kind = SweepKind::PlaneWaveTheta;
    double    from = 0.0;      // 振る範囲 [deg] (MeshRefine では倍率)
    double    to   = 180.0;
    int       points = 37;     // >= 2
    int    metaLayer = 2;      // MetaSize: 構造を置く RCWA の層 (1 始まり)
    RunConfig run;             // 各実行の設定 (engine / threads / kernel)
    int       parallel = 1;    // 同時に解く点の数 (1 = 順番に 1 点ずつ)
    QString   baseDir;         // 実行用の親ディレクトリ (空 = Runner の既定)
    // plan() の等間隔生成を使わず、振る値を直接与える (収束テストの
    // ×0.5 / ×0.707 / ×1 / ×1.414 / ×2 のような不等間隔の列のため)。
    // 空でなければ from/to/points より優先する。
    QVector<double> values;

    // モンテカルロ: 1 行 = 1 サンプル、列は columns と 1:1。
    // 空でなければ kind / values / from-to-points より優先する。
    QVector<SweepColumn>          columns;
    QVector<QVector<double>>      samples;

    // 各点で元の .ofd を読み直した直後、値を当てる前に呼ぶ (ポスト処理の設定など、
    // 利用者のプロジェクトを変えずに実行用の複製だけを変えたいとき)。空 = 何もしない
    std::function<void(Project &)> prepare;
};

// 1 点の結果
struct SweepResult {
    double  value = 0.0;       // 振った値 [deg]
    QString label;             // "θ = 30°" 等
    QString dir;               // その点の作業ディレクトリ
    bool    ok = false;        // カーネルが正常終了したか
    // 遠方界 (far1d.log)。RCS はここから読む
    QVector<FarPattern> patterns;
    // 給電点表 (<kernel>.log)
    QVector<FeedSweep>  feeds;
    // 代表値: 全パターンを通じた E-abs の最大 [dB]。パターンが無ければ NaN。
    // 「スイープの 1 点を 1 行で見る」ための要約であって、RCS そのものでは
    // ない (RCS の絶対値化は未実装 — 絶対規則 5)。
    double  peakEAbs_dB = 0.0;
    bool    hasPeak = false;
};

class SweepRunner : public QObject {
    Q_OBJECT
public:
    explicit SweepRunner(QObject *parent = nullptr);

    // ── 純関数 (selftest が直接叩く) ────────────────────────────────────
    // 振る値の列。points < 2 または from == to なら空を返す
    // (1 点スイープは通常実行と同じなので、スイープとしては成立しない)。
    static QVector<double> plan(const SweepConfig &cfg);
    // 1 サンプル (複数パラメータ同時) をプロジェクトへ当てる。
    // 列と値の数が食い違う場合は短い方までしか当てない (黙って壊さない)。
    // 作れない寸法 (隣の節点を追い越す等) があれば false。その点は「失敗」と
    // して記録し、カーネルは起動しない (元の寸法の結果を別の寸法と見せない)。
    static bool applySample(Project &p, const QVector<SweepColumn> &columns,
                            const QVector<double> &values);
    // 1 点ぶんの値をプロジェクトへ当てる。平面波が無効なら有効化する
    // (スイープは平面波入射の解析なので、無効のままでは意味が無い)。
    // MetaSize は寸法を差し替えて単位セルを metaLayer 層の形状へ反映する
    // (反映できない値は start() が先に断る)。
    static void applyPoint(Project &p, SweepKind kind, double value,
                           int metaLayer = 2);
    // MetaSize の値の列がすべて反映できるか (寸法の範囲・層番号)
    static bool metaValuesOk(const Project &p, const QVector<double> &values,
                             int metaLayer);
    // 点 i の作業ディレクトリ名 (sweep_000, sweep_001, …)
    static QString pointDirName(int index);
    // 表示ラベル ("θ = 30°")
    static QString pointLabel(SweepKind kind, double value);
    // その点の出力から結果を組み立てる (実行後のディレクトリを読むだけ)
    static SweepResult collect(const QString &dir, Kernel kernel,
                               SweepKind kind, double value, bool ok);
    // 結果表 → CSV テキスト (先頭行はヘッダ)
    static QString toCsv(const QVector<SweepResult> &results);

    // 給電点表から、指定周波数に最も近い点の反射係数 Ref [dB] を取る。
    // 収束テストの「チェックする量」(S11) がこれ。表が無ければ false。
    static bool refDbNear(const QVector<FeedSweep> &feeds, double freqHz,
                          double *refDb);

    // ── 実行 ────────────────────────────────────────────────────────────
    bool isRunning() const { return m_running; }
    // 点の番号の順。並列では終わった順に増えるが、中止したときは途中の抜けが
    // 残らないよう、先頭から続いている分だけにする
    const QVector<SweepResult> &results() const { return m_results; }
    // 最後に始めた掃引の元の .ofd (start() が書き出したもの)
    QString basePath() const { return m_basePath; }
    // base を複製して N 回まわす。base は変更しない。
    // 開始できなければ false (点数不足 / 既に実行中)。
    bool start(const Project &base, const SweepConfig &cfg);
    void stop();
    // 直前の start() が、別の実行が使用中で断られた場所 (それ以外は空)
    QString busyDir() const { return m_busyDir; }

signals:
    void logLine(const QString &line);
    // 並列では、前の点の pointFinished より先に次の点の pointStarted が来る
    void pointStarted(int index, int total, const QString &label);
    void pointFinished(int index, const SweepResult &result);
    void finished(bool ok);      // ok = 全点が正常終了

private:
    void addSlot();
    void fillSlots();          // 空きのある分だけ次の点を始める
    void launch(int slot);
    void stopRunners();
    void finish(bool ok);      // finished を出して掃引フォルダーを放す
    void onPointFinished(int slot, bool ok);
    void failPoint(int slot);  // 起動せずに「失敗」で終える (戻ってから処理する)

    // 同時に動かす実行の 1 つ分。index < 0 = 空き
    struct Slot {
        Runner *runner = nullptr;
        int     index = -1;
        QString dir;
    };
    QVector<Slot>        m_slots;
    QVector<int>         m_resultIndex;      // m_results の各要素の点の番号 (昇順)
    SweepConfig          m_cfg;
    QString              m_basePath;         // 各点が読み直す元の .ofd
    QVector<double>      m_values;
    QVector<SweepResult> m_results;
    Project             *m_work = nullptr;   // 実行用の複製 (所有)
    int                  m_next = 0;         // 次に始める点
    bool                 m_running = false;
    int                  m_serial = 0;       // start() のたびに増える
    bool                 m_allOk = true;
    WorkDirLock          m_dirLock;          // 掃引の親フォルダー
    QString              m_busyDir;
};

} // namespace ofd
