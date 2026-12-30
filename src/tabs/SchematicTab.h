// SchematicTab.h — フォトニック回路シミュレーション (optics-tabs.jsx SchematicTab 相当)。
//   - Ansys INTERCONNECT / Synopsys PhotonicCAD 風の回路レベルエディタ。
//     S パラメータ・コンパクトモデルを連結してチップ全体を秒単位で解析する。
//   - シミュレーションモード (周波数領域 / 時間領域 / 混合)
//   - 要素ライブラリ: 導波路・リング・DBR・MZI・MMI・GC・PD・レーザ… 12 種のカード
//     (回路図キャンバスが無いのでドラッグ配置はできない)
//   - ネットリスト表 (From / To / 波長依存) — `Project::photonicNetlist()` の
//     ビュー。編集はモデルへ書き戻され .ofdx ("schematic.netlist") に保存される。
//     回路図からの自動生成と回路シミュレーションは未実装。
//   - ノイズ・温度効果 (ショット/熱/RIN/位相雑音、熱光学シフト自動適用)
// 光ドメイン選択時のみ表示される。ネットリスト以外の設定はローカル状態。
#pragma once
#include <QFont>
#include <QScrollArea>

class QCheckBox;
class QComboBox;
class QLabel;
class QDoubleSpinBox;
class QSpinBox;
class QLineEdit;
class QPushButton;
class QTableWidget;
class QTableWidgetItem;

namespace ofd {
namespace optics { struct Waveguide; }
namespace rxnoise { struct Receiver; }

class MiniPlot;

class Project;
struct PhotonicElementRow;

class SchematicTab : public QScrollArea {
    Q_OBJECT
public:
    explicit SchematicTab(Project *project, QWidget *parent = nullptr);

    // 光回路のネットリスト (gdsfactory / SiEPIC) で表を置き換える
    bool loadNetlistFile(const QString &path);
    // 素子 name に S パラメータのファイル (Touchstone) を当てる
    void assignSParameters(const QString &name, const QString &path);

private slots:
    void runCircuitSim();
    // 時間領域モード (複素包絡線のインパルス応答)
    void showTimeDomain(const optics::Waveguide &wg, double length_um, int dev);
    void updatePhaseNoise();   // 位相雑音 → 強度雑音 (optics/PhaseNoise)
    void updateNoiseBudget();   // 雑音項のチェック + 温度 → 雑音収支        // 素子 S 行列 → 波長掃引 → 指標
    void refreshNetlist();                        // model → widgets
    void refreshNetPath();                        // 経路表示を更新
    void refreshElements();                       // 素子の表 (model → widgets)
    void onElementChanged(int row);               // 素子の表 (widgets → model)
    void runNetwork();                            // 回路全体の応答
    void onNetItemChanged(QTableWidgetItem *it);  // widgets → model

private:
    void showMixed(const optics::Waveguide &wg);   // 混合モード (optics/OptoLink)
    rxnoise::Receiver receiver() const;             // 受光器の節とチェックの値
    void storeElement(const PhotonicElementRow &r);
    void clearNetwork();       // 入力が変わったら前の結果を消す
    // 画面の neff / ng / 損失と熱光学シフト (shift_nm に共振のずれを返す)
    optics::Waveguide currentWaveguide(double *shift_nm = nullptr) const;

    Project      *m_p;
    bool          m_updating = false;   // refresh 中の itemChanged 再入ガード

    // シミュレーション設定 / Simulation
    QComboBox    *m_mode = nullptr;
    // 混合モードの駆動
    QWidget        *m_mxBox = nullptr;
    QCheckBox      *m_mxAuto = nullptr;
    QDoubleSpinBox *m_mxPower = nullptr, *m_mxLam = nullptr, *m_mxVpi = nullptr;
    QDoubleSpinBox *m_mxLen = nullptr, *m_mxBias = nullptr, *m_mxVpp = nullptr;
    QDoubleSpinBox *m_mxRate = nullptr, *m_mxBw = nullptr;

    // ネットリスト / Connections
    QTableWidget *m_net = nullptr;
    QLabel       *m_netStatus = nullptr;   // 取り込みの結果
    QFont         m_netFont;            // 波長列の等幅フォント
    // 回路全体の応答 (optics/PhotonicNetwork)
    QTableWidget *m_elems = nullptr;
    QComboBox    *m_netInput = nullptr;
    QLabel       *m_netProblems = nullptr, *m_netResult = nullptr;
    QPushButton  *m_netRun = nullptr;
    MiniPlot     *m_netPlot = nullptr;

    // 回路シミュレーション (optics/PhotonicCircuit)
    QComboBox      *m_device = nullptr;    // リング (全域通過/アドドロップ) / MZI
    QDoubleSpinBox *m_neff = nullptr, *m_ng = nullptr, *m_loss = nullptr;
    QDoubleSpinBox *m_radius = nullptr, *m_k1 = nullptr, *m_k2 = nullptr;
    QDoubleSpinBox *m_dL = nullptr, *m_shift = nullptr;
    QDoubleSpinBox *m_lam1 = nullptr, *m_lam2 = nullptr;
    QSpinBox       *m_points = nullptr;
    MiniPlot       *m_spectrum = nullptr;
    QLabel         *m_simResult = nullptr;

    // ノイズ・温度効果 / Noise & temperature
    // **必ず nullptr で初期化する**: コンストラクタは上のセクションを組み立てる
    // 途中で runCircuitSim() を呼ぶため、このセクションがまだ作られていない
    // 時点でこれらを読む。未初期化のままだとゴミポインタを触って落ちる
    // (CI の Linux GUI スモークが --domain optical で segfault した実例)。
    QCheckBox    *m_shot = nullptr, *m_thermal = nullptr, *m_rin = nullptr;
    QCheckBox    *m_phase = nullptr, *m_toShift = nullptr;
    QLineEdit    *m_lineWidth = nullptr;    // レーザ線幅 [MHz]
    QLabel       *m_phaseResult = nullptr;
    QLineEdit    *m_pnCorner = nullptr;     // 1/f のコーナー周波数 [kHz]
    QLineEdit    *m_pnF1 = nullptr, *m_pnF2 = nullptr;   // 範囲 [kHz]
    MiniPlot     *m_pnPlot = nullptr;       // RIN(f)
    double        m_pnDelay_s = 0.0;        // 素子の遅延 (素子応答と共有)
    QLabel       *m_netPath = nullptr;   // ネットリストから辿った経路
    QLineEdit    *m_temp = nullptr;
    // 受光器の雑音収支 (core/ReceiverNoise)
    QLineEdit    *m_rxPower = nullptr;   // 受光パワー [mW]
    QLineEdit    *m_rxResp = nullptr;    // 受光感度 [A/W]
    QLineEdit    *m_rxLoad = nullptr;    // 負荷抵抗 [Ω]
    QLineEdit    *m_rxBw = nullptr;      // 帯域 [GHz]
    QLineEdit    *m_rxRin = nullptr;     // RIN [dB/Hz]
    QLabel       *m_rxResult = nullptr;
};

} // namespace ofd
