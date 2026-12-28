// ChannelTab.h — 電波伝搬・チャネル解析タブ (em-applications.jsx ChannelTab 相当)。
// 屋内・市街地・車内・トンネルの電波カバレッジとチャネル特性を扱う。
// FDTD は近傍・小規模 (回折)、レイトレースは広域を担当し、ハイブリッドが既定。
// 設定は Project::channel() (.ofdx "channel"、既定のままなら書かない)。
//
// 間取り (壁の線) を使うと、壁・床・天井での反射と壁の透過を em/FloorPlan で追い、
// カバレッジ図・経路のグラフ・指定点の表がその結果になる。局から選んだ受信点までの
// 経路から、遅延の広がり・角度の広がり・K-factor・MIMO の容量・電力遅延プロファイルも
// 出す。計算は別スレッドで行い、入力を変えたら打ち切ってやり直す。
//
// チャネル特性表は「リンク条件」欄の入力 (周波数・距離・アンテナ高・EIRP・
// 帯域幅・雑音指数・大地反射係数) を見通し内の伝搬モデル
// (src/em/RadioPropagation: Friis / 2 波 / 熱雑音 / Shannon) に入れて
// **実計算**する。多重波の統計が要る指標 (RMS 遅延スプレッド・角度スプレッド)
// は間取りを使ったときだけ出し、それ以外は「未計算」と表示する。
//
// 環境の選択 (屋内 / 市街地 / 車内・車車間 / トンネル) は経路損失の**経験式**
// を選ぶ: 屋内 = ITU-R P.1238、市街地 = 奥村-秦 / COST-231 Hata、
// 車内・車車間 = 2 波モデル。適用範囲の外では値を出さず理由を書く
// (経験式の外挿はしない)。受信電力・SNR・容量はこの損失を使う。
#pragma once
#include "../em/FloorPlan.h"

#include <QScrollArea>

#include <atomic>
#include <memory>
#include <vector>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;
class QThread;
class QTimer;

namespace ofd {

class Project;
class FieldHeatmap;
class FloorPlanPanel;
class MiniPlot;

class ChannelTab : public QScrollArea {
    Q_OBJECT
public:
    explicit ChannelTab(Project *project, QWidget *parent = nullptr);
    ~ChannelTab() override;

    // 間取りの計算の入力と結果
    struct PlanJob {
        em::floorplan::Plan plan;
        std::vector<em::propagation::AccessPoint> aps;
        std::vector<em::propagation::RoutePoint>  rx;    // 経路の点・指定点
        double halfSpan = 0, hRx = 0, freq = 0, gRx = 0, noise = 0, threshold = 0;
        double linkX = 0, linkY = 0;
        int    order = 0;
        bool   coherent = false;
        int    run = 0;                                  // 何回目の計算か
        std::atomic<bool> cancel{ false };

        int    mapOrder = 0, linkOrder = 0;              // 手間の上限で減らした後の回数
        em::propagation::MultiCoverage                map;
        std::vector<em::propagation::PointReception>  reception;
        std::vector<em::floorplan::Path>              link;    // 最も強い局から linkX/Y まで
        em::floorplan::LinkStats                      stats;
        int    server = -1;
    };
    // 最後に終わった間取りの計算 (使っていない・計算中なら null)
    const PlanJob *planResult() const { return m_plan.get(); }
    // 経路の一覧 (遅延・利得・位相・角度) の CSV。間取りの結果が無ければ空
    QString pathsCsv() const;

private slots:
    void refresh();                // model → widgets
    void recompute();              // 入力 → モデル → チャネル特性とカバレッジ

private:
    // 局と受信点の配置 (入力の欄を読んだもの)
    struct Layout {
        std::vector<em::propagation::AccessPoint> aps;
        std::vector<em::propagation::RoutePoint>  rx;
        QString error;             // 空でなければ読めなかった理由
    };
    void apply();                  // widgets → model
    Layout readLayout() const;
    void fillMetrics(double d, double ht, double eirp, const PlanJob *plan);
    void updateCoverage();
    void drawCoverage(const Layout &l, const em::propagation::MultiCoverage &g,
                      const std::vector<em::propagation::PointReception> &reception,
                      const PlanJob *plan);
    void clearCoverage(const QString &why);
    void startPlan();
    void finishPlan();

    Project *m_p;
    bool     m_updating = false;
    FloorPlanPanel           *m_floorPlan = nullptr;
    std::shared_ptr<PlanJob>  m_job, m_plan;     // 計算中のもの、終わったもの
    int                       m_runs = 0;
    QThread                  *m_thread = nullptr;
    QTimer                   *m_timer = nullptr;
    MiniPlot                 *m_pdp = nullptr;   // 電力遅延プロファイル
    QPushButton              *m_savePaths = nullptr;

    // 伝搬・チャネル解析 / propagation
    QButtonGroup *m_env = nullptr;
    QButtonGroup *m_band = nullptr;
    QButtonGroup *m_method = nullptr;

    // 環境モデル / environment
    QLineEdit *m_envFile = nullptr;
    QCheckBox *m_matDb = nullptr;
    // 経路損失モデル (環境の選択から決まる) とそのパラメータ
    QLabel         *m_modelName = nullptr;
    QDoubleSpinBox *m_indoorN = nullptr;    // ITU-R P.1238 の距離損失係数 N
    QCheckBox      *m_largeCity = nullptr;  // 奥村-秦 の大都市補正
    QWidget        *m_indoorNRow = nullptr;
    QWidget        *m_largeCityRow = nullptr;

    // 送受信 / TX-RX
    QLineEdit    *m_apCount = nullptr;
    // 複数 AP のカバレッジ (配置半径・図に出す量・カバー判定の閾値)
    QLineEdit    *m_apRadius = nullptr;
    QComboBox    *m_covQuantity = nullptr;
    QLineEdit    *m_covThreshold = nullptr;
    QCheckBox    *m_mimo = nullptr;
    QCheckBox    *m_beamforming = nullptr;
    QButtonGroup *m_rxKind = nullptr;
    FieldHeatmap *m_coverage = nullptr;   // カバレッジ格子 (受信点=格子のとき)
    QLabel       *m_coverageNote = nullptr;
    // 局の配置 (円周 / 座標を指定) と、受信点の座標 (経路の頂点・指定点)
    QFormLayout    *m_txrx = nullptr;
    QComboBox      *m_apLayout = nullptr;
    QWidget        *m_apRadiusRow = nullptr;
    QPlainTextEdit *m_apCoords = nullptr;
    QPlainTextEdit *m_rxCoords = nullptr;
    QLabel         *m_layoutError = nullptr;
    QTableWidget   *m_rxTable = nullptr;    // 指定点ごとの接続先・受信電力・SINR
    MiniPlot       *m_routePlot = nullptr;  // 経路に沿った受信電力 / SINR

    // リンク条件 / link budget inputs (チャネル特性の計算入力)
    QLineEdit *m_freqGHz = nullptr;   // 中心周波数 [GHz]
    QLineEdit *m_dist = nullptr;      // 送受信距離 [m]
    QLineEdit *m_hTx = nullptr;       // 送信アンテナ高 [m]
    QLineEdit *m_hRx = nullptr;       // 受信アンテナ高 [m]
    QLineEdit *m_eirp = nullptr;      // 送信 EIRP [dBm]
    QLineEdit *m_gRx = nullptr;       // 受信アンテナ利得 [dBi]
    QLineEdit *m_bw = nullptr;        // 帯域幅 [MHz]
    QLineEdit *m_nf = nullptr;        // 受信機雑音指数 [dB]
    QLineEdit *m_refl = nullptr;      // 大地反射係数 |Γ| (0..1)
    QLabel    *m_inputError = nullptr;

    // チャネル特性 / channel metrics
    QTableWidget *m_metrics = nullptr;
};

} // namespace ofd
