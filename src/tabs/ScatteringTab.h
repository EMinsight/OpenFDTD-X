// ScatteringTab.h — 散乱特性タブ (openfdtd-family.jsx ScatteringTab 相当)。
// OpenFDTD ドキュメント §2.15「散乱」: 平面波入射に対する散乱体の解析。
//   入射波 (θ, φ, 偏波, 角度スイープ) ・RCS ・近傍/遠方界変換 (NTFF) ・その他散乱量。
// 入射波 (θ/φ/偏波) は Project::planewave() へ配線済み (SourceTab と同一モデル)。
// 入射角スイープは kernel/SweepRunner が同じ入力の θ (φ) 違いを N 回まわす
// (カーネルは 1 実行 1 planewave なので、スイープは GUI 側の役目)。
// 偏波散乱行列は V / H の 2 回実行を束ねる (kernel/PolarimetricRcs)。
// 円偏波と NTFF/その他散乱量 (Mie 以外) はカーネル未対応のためローカル状態のまま
// (未実装表示あり)。
#pragma once
#include <QScrollArea>
#include <QVector>

#include "../kernel/PolarimetricRcs.h"
#include "../kernel/ScatterCrossSections.h"
#include "../kernel/PeriodicTransmission.h"
#include "../kernel/ShieldingRun.h"
#include "../core/Source.h"
#include "../widgets/MiniPlot.h"
#include "../kernel/SweepRunner.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QTableWidget;

namespace ofd {

class Project;
class SectionBox;

class ScatteringTab : public QScrollArea {
    Q_OBJECT
public:
    explicit ScatteringTab(Project *project, QWidget *parent = nullptr);

    void apply();     // widgets → model (入射波 θ/φ/偏波 + スイープ設定)
    void refresh();   // model → widgets
    // <kernel>.log の "=== cross section ===" を読んで表に出す
    void refreshRcsResult();
    void refreshBistatic();   // far1d.log → バイスタティック RCS / 散乱行列

    // 実行設定 (エンジン / スレッド数 / カーネル) は MainWindow が持つので
    // 外から与える。未設定なら CPU 既定で走る。
    void setRunConfig(const RunConfig &cfg) { m_runCfg = cfg; }

signals:
    // スイープの進捗・完了を計算コンソールへ出すために MainWindow が拾う
    void sweepLog(const QString &line);

private:
    void startSweep();
    void exportCsv();
    void updateSweepUi();
    // 偏波散乱行列: V / H の 2 回実行 (kernel/PolarimetricRcs)
    void startPolMatrix();
    void refreshPolMatrix();
    // 消散・散乱・吸収断面積 (kernel/ScatterCrossSections)
    void startCrossSections();
    void refreshCrossSections(const char *why);
    // シールド効果 (kernel/ShieldingRun)
    void startShielding();
    void refreshShielding(const char *why);
    // 周期構造の透過率・反射率 (kernel/PeriodicTransmission)
    void startFss();
    void refreshFss();
    QString rcsText(double sigma, double freqHz) const;

    SectionBox *checkSection(QWidget *parent, const char *titleKey,
                             const char *const *keys, const bool *checked, int n,
                             QVector<QCheckBox *> *out);

    Project *m_p;
    bool m_updating = false;    // refresh() 中の apply() 再入ガード

    // 入射波 / Incident wave (θ/φ/偏波は Project::planewave() の View)
    QLineEdit *m_theta, *m_phi;
    QComboBox *m_pol;                       // V(TE) / H(TM) / 円偏波
    QCheckBox *m_sweep;                     // 入射角スイープ (バイスタティック)
    QComboBox *m_sweepAxis = nullptr;       // θ / φ のどちらを振るか
    QLineEdit *m_sweepFrom, *m_sweepTo, *m_sweepPts;

    // スイープ実行
    SweepRunner  *m_sweeper = nullptr;
    RunConfig     m_runCfg;
    QPushButton  *m_sweepRun = nullptr;
    QPushButton  *m_sweepCsv = nullptr;
    QProgressBar *m_sweepProgress = nullptr;
    QLabel       *m_sweepStatus = nullptr;
    QTableWidget *m_sweepTable = nullptr;

    // RCS
    QCheckBox *m_rcsMono, *m_rcsBi, *m_rcsMatrix;
    QLabel       *m_rcsResultNote = nullptr;
    QTableWidget *m_rcsTable = nullptr;
    QTableWidget *m_biTable = nullptr;     // バイスタティック RCS
    QLabel       *m_biNote = nullptr;
    QLabel       *m_mxNote = nullptr;      // 偏波散乱行列
    QWidget      *m_mxBox = nullptr;
    QPushButton  *m_mxRun = nullptr;
    QLabel       *m_mxStatus = nullptr;
    QTableWidget *m_mxTable = nullptr;     // σ_HH / σ_HV / σ_VH / σ_VV
    SweepRunner  *m_mxRunner = nullptr;
    QVector<PolMatrix> m_mxResult;
    double m_mxTheta = 0, m_mxPhi = 0;     // 計算したときの入射方向
    std::array<double, 3> m_mxCenter {};   // 計算したときの領域の中心
    bool   m_mxFailed = false, m_mxStale = false, m_mxStopped = false;
    QWidget      *m_csBox = nullptr;
    QPushButton  *m_csRun = nullptr;
    QLabel       *m_csStatus = nullptr;
    QTableWidget *m_csTable = nullptr;     // 消散 / 散乱 / 吸収
    SweepRunner  *m_csRunner = nullptr;
    QVector<CrossSections> m_csResult;
    CrossSectionSetup m_csSetup;
    bool   m_csFailed = false, m_csStale = false, m_csStopped = false;
    QWidget      *m_seBox = nullptr;
    QPushButton  *m_seRun = nullptr;
    QLabel       *m_seStatus = nullptr;
    QTableWidget *m_seTable = nullptr;     // 観測点ごとの SE
    SweepRunner  *m_seRunner = nullptr;
    QVector<ShieldingPoint> m_seResult;
    QVector<Probe> m_seProbes;             // 計算したときの観測点
    bool   m_seFailed = false, m_seStale = false, m_seStopped = false;
    QWidget      *m_fsBox = nullptr;
    QPushButton  *m_fsRun = nullptr;
    QLabel       *m_fsStatus = nullptr;
    MiniPlot     *m_fsPlot = nullptr;
    QTableWidget *m_fsTable = nullptr;     // 周波数ごとの T / R
    SweepRunner  *m_fsRunner = nullptr;
    QVector<FssPoint> m_fsResult;
    FssSetup m_fsSetup;
    bool   m_fsFailed = false, m_fsStale = false, m_fsStopped = false;
    QComboBox *m_rcsUnit;                   // m² / dBsm / σ/λ²

    // NTFF
    QCheckBox *m_ntffExtract, *m_ntffWide;
    QComboBox *m_ntffSurface;               // 直方体閉曲面 / 球面

    // その他散乱量
    QVector<QCheckBox *> m_misc;
};

} // namespace ofd
