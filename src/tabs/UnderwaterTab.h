// UnderwaterTab.h — 水中音響タブ (ソルバー, SSP, SOFAR, 海底底質, 海面, ソナー, TL).
// Settings persist in the .ofdx sidecar.
#pragma once
#include <QPointF>
#include <QScrollArea>
#include <QStringList>
#include <QVector>
#include <memory>

#include "../io/ShdReader.h"

class QDoubleSpinBox;
class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QThread;
class QTimer;

namespace ofd {

class MiniPlot;
class ReceptionPanel;
struct SSPPoint;

// 伝搬損失 (TL) 断面のヒートマップ。bellhopcxx の <ケース名>.shd を
// ShdReader で読んだ結果を、距離 (横) × 深度 (縦) で描く。
// 空のまま (計算前) は「未計算」とだけ表示する — 前回実行の残りを
// 別の実行の結果として見せないため、Runner の完了時にだけ設定する。
class UwTlView : public QWidget {
    Q_OBJECT
public:
    explicit UwTlView(QWidget *parent = nullptr);
    void setField(const ShdField &f, double rangeMax_km, double depthMax_m,
                  const QString &caption);
    void clear();
protected:
    void paintEvent(QPaintEvent *) override;
private:
    QVector<float> m_tl;
    int    m_nz = 0, m_nr = 0;
    double m_lo = 0, m_hi = 0;
    double m_rangeMax = 0, m_depthMax = 0;
    QString m_caption;
};

class Project;

// TL を上から見た図。右が伝搬方位、下がその右手側。1 つの深度の、方位 × 距離の
// TL (Nx2D / 3D の .shd) を扇形に描く。
class UwPlanView : public QWidget {
    Q_OBJECT
public:
    explicit UwPlanView(QWidget *parent = nullptr);
    // f は ShdReader::readPlan の結果 (nrz = 方位の数)
    void setField(const ShdField &f, double half_deg, double rangeMin_km, double rangeMax_km);
    void clear();
protected:
    void paintEvent(QPaintEvent *) override;
private:
    QVector<float> m_tl;
    int    m_nb = 0, m_nr = 0;
    double m_lo = 0, m_half = 0, m_r0 = 0, m_r1 = 0;
};

// SSP プロファイル図 (x = 音速 c, y = 深度 — 下向き)。
// mock (tabs.jsx UnderwaterTab) の <MiniPlot yRange={[5000,0]}> 相当。MiniPlot は
// Y 軸の反転に非対応なので、海洋屋の慣習どおり深度が下向きになる専用描画にする。
class UwSspPlot : public QWidget {
public:
    explicit UwSspPlot(QWidget *parent = nullptr);
    // pts: x = c [m/s], y = depth [m] (深度昇順)
    // others: 比べるために薄く描く、ほかの距離の断面
    void setProfile(const QVector<QPointF> &pts, const QVector<QVector<QPointF>> &others = {});

protected:
    void paintEvent(QPaintEvent *) override;

private:
    QVector<QPointF> m_pts;
    QVector<QVector<QPointF>> m_others;
};

class UnderwaterTab : public QScrollArea {
    Q_OBJECT
public:
    explicit UnderwaterTab(Project *project, QWidget *parent = nullptr);
    ~UnderwaterTab() override;
    bool importSsp(const QString &path);  // 距離ごとの音速の表 (CSV)

private slots:
    void refresh();

private:
public:
    // 実行完了時に MainWindow から呼ぶ (作業ディレクトリとケース名)。
    // .shd が読めなければ理由を表示する。
    void showTlResult(const QString &workingDir, const QString &caseName);
    // 同上 — 「計算モード = 到達時間」で出る <ケース名>.arr を受け取り、
    // 受信波形を作る。無ければ、受波器を 1 点ずつ計算する側へ戻る。
    void showArrivalResult(const QString &workingDir, const QString &caseName);

signals:
    // 受信波形かインパルス応答を WAV に保存した直後に出す。MainWindow が音響編集タブで
    // 開く (タブ間の直接依存を作らない)。
    void receivedIrExported(const QString &wavPath);

public:

private:
    void apply();
    void applySsp();
    QStringList sharedState() const;     // 他のタブも変える値
    QStringList m_shared;
    QVector<SSPPoint> &profile();         // 表で編集している断面
    void selectSection(int index);        // 0 = 音源の位置、1〜 = sspSections
    void showSection();                   // 選んでいる断面を欄・表・説明へ出す
    void updateSolverView();   // ソルバー切替 → 説明文と条件付きパネルの表示
    void updateSurfaceShape(); // 海面の形の図と内訳
    void updateDerived();      // 基準音速 c₀ / SOFAR 深度 / SSP プロファイル図
    void updateBeamPattern();  // 指向パターン b(θ) の図と数値 (.sbp と同じ式)
    void runPe();              // PE の計算を始める / 中止する (別スレッド)
    void finishPe();
    void updatePe();           // PE の格子の大きさと注意書き
    void updateTlCurve();      // 選んだ深度の TL を距離に対して描く (BELLHOP と PE)
    void loadBeamCsv();        // 計測した指向パターン (CSV) の取り込み

    Project        *m_p;
    bool            m_updating = false;

    QDoubleSpinBox *m_temp, *m_salinity;
    QTableWidget   *m_ssp;
    QCheckBox      *m_sofar;
    QComboBox      *m_bottomType;
    QDoubleSpinBox *m_bottomC, *m_bottomRho;
    QDoubleSpinBox *m_bottomAlpha;        // 吸収係数 α [dB/λ] (.ofdx
                                          // bottom_alpha_db_lambda → BellhopIO)
    QDoubleSpinBox *m_sonarFreq, *m_srcDepth, *m_sonarSL, *m_rangeMax;

    // ── モック (tabs.jsx UnderwaterTab) 追加分 ────────────────────────────
    // Project に対応フィールドが無いものはローカル状態 (既定値はモックのまま)。
    QComboBox      *m_solver;             // FDTD / Bellhop / PE / ハイブリッド
    QLabel         *m_solverDesc;
    QWidget        *m_bellhopPanel, *m_pePanel;
    QSpinBox       *m_numRays;
    QComboBox      *m_beamType, *m_calcMode;
    QDoubleSpinBox *m_angMin, *m_angMax;
    QDoubleSpinBox *m_peAngular;
    QCheckBox      *m_peFine;
    QLabel         *m_peNote, *m_peStatus;
    QPushButton    *m_peRun;
    struct PeJob;
    std::shared_ptr<PeJob> m_peJob;       // 計算中だけ
    QThread        *m_peThread = nullptr;
    QTimer         *m_peTimer;
    // 描いた TL の控え (曲線の比較用)
    struct TlSet { ShdField field; double r0_km = 0, r1_km = 0, depth_m = 0; };
    TlSet           m_tlBellhop, m_tlPe;
    MiniPlot       *m_tlCurve;
    QDoubleSpinBox *m_curveDepth;
    QLabel         *m_curveNote;

    UwTlView       *m_tlView = nullptr;   // TL 断面 (.shd の可視化)
    QLabel         *m_tlNote = nullptr;

    // ── 方位方向の広がり (Nx2D / 3D) ──────────────────────────────────────
    QComboBox      *m_prop = nullptr;
    QDoubleSpinBox *m_bearHalf = nullptr;
    QSpinBox       *m_bearCount = nullptr, *m_bearRays = nullptr;
    QLabel         *m_propNote = nullptr;
    QWidget        *m_planBox = nullptr;     // 方位が複数ある結果のときだけ出す
    UwPlanView     *m_planView = nullptr;
    QComboBox      *m_planDepth = nullptr;
    QLabel         *m_planNote = nullptr;
    QString         m_shdPath;               // 直近の実行の .shd
    double          m_planHalf = 0, m_planR0 = 0, m_planR1 = 0;   // その実行の設定
    void updatePropagation();                // 本数と注意書き
    void showPlan();

    ReceptionPanel *m_reception = nullptr;   // 受信波形 (到達 → 波形 → WAV)

    QLabel         *m_c0;                 // 基準音速 c₀ (計算値)
    void            updateChannel();
    QString         channelText() const;
    QLabel         *m_sofarHint;          // → SOFARチャネル深度 ~1200m
    QLabel         *m_surfNote = nullptr; // σ = Hs/4 の導出 (海面の節)
    QLabel         *m_beamNote = nullptr; // 射出角の扇 (ソナーの節)
    UwSspPlot      *m_sspPlot;
    QComboBox      *m_sspAt;              // 編集する断面の位置
    QDoubleSpinBox *m_sspRange;
    QPushButton    *m_sspDrop;
    QLabel         *m_sspNote;

    QDoubleSpinBox *m_waveHeight;         // 波高 [m]
    QCheckBox      *m_surfSpecular, *m_surfBragg;
    QCheckBox      *m_surfShape;          // 波の形を反射面として入れる
    QWidget        *m_surfPanel;          // 波の形の設定 (入れるときだけ見せる)
    QComboBox      *m_surfKind;           // 風浪 / うねり
    QDoubleSpinBox *m_swellLength, *m_waveShortest;
    QSpinBox       *m_waveSeed;
    MiniPlot       *m_surfPlot;
    QLabel         *m_surfShapeNote;

    QComboBox      *m_sonarDir;           // 全方位 / 指向性 / アレイ / 円形ピストン
    QDoubleSpinBox *m_beamWidth;
    QCheckBox      *m_sbpPattern = nullptr;  // 指向パターンを .sbp で渡す
    MiniPlot       *m_sbpPlot = nullptr;     // b(θ) [dB]
    QLabel         *m_sbpNote = nullptr;     // ヌル・サイドローブ等の数値
    QPushButton    *m_sbpClear = nullptr;    // 計測パターンを外す
    double          m_sbpShiftDb = 0.0;      // 取り込み時の平行移動量 [dB]

    QCheckBox      *m_tlSpread, *m_tlAbsorb, *m_tlScatter, *m_tlSurface;
    QDoubleSpinBox *m_tlRangeMin, *m_tlRangeMax;   // max は rangeMax_km と同期
};

} // namespace ofd
