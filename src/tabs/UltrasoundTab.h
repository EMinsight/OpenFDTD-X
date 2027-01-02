// UltrasoundTab.h — 超音波解析タブ (specialized-acoustics.jsx UltrasoundTab 相当)。
// MHz 帯の超音波伝搬 (k-Wave / Field II 相当) を 4 用途で切替:
//   医療イメージング — アレイ型式・素子数・中心周波数・フォーカス深度
//   HIFU治療         — 集束型式・音響出力・焦点音圧 (非線形域)
//   NDT非破壊検査    — 探触子 (垂直/斜角/PAUT/TOFD) と検査対象
//   パラメトリックアレイ — 1次周波数と差音 (指向性スピーカー)
// 媒質表は用途で切替 (NDT: 鋼/CFRP/水、医療: 水/軟組織/脂肪/肝臓/骨)。
// 非線形 (B/A) の既定 ON は HIFU のときだけ (モックの checked={app==="hifu"})。
// 設定は既定と違うものだけを AcousticOpts::ultrasound (.ofdx) に残す。
// 媒質表は文献値データベース (src/acoustics/core/FocusedField) の表示で、
// 選択した行は HIFU の焦点音場計算に使われ、ボタンで Project の材料 (ρ, c)
// へも反映できる。焦点音圧・MI・Gol'dberg 数は O'Neil (1949) の閉形式による
// 実計算 (固定のサンプル値ではない)。
// 「ビームプロファイル」はアレイの送受信ビーム (ArrayBeam)、探触子と
// パラメトリックアレイの閉形式 (UltrasoundProbe) を計算して描く。
// 「画像の合成」(UltrasoundImagePanel) は、点散乱体の受信波形から B モード・SAFT・TFM を作る。
#pragma once
#include <QScrollArea>
#include <memory>

#include "../acoustics/core/ArrayBeam.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;
class QTableWidget;

namespace ofd {

class FieldHeatmap;
class UltrasoundImagePanel;
class MiniPlot;
class Project;
class SavedInputs;

class UltrasoundTab : public QScrollArea {
    Q_OBJECT
public:
    explicit UltrasoundTab(Project *project, QWidget *parent = nullptr);
    ~UltrasoundTab() override;

private slots:
    void refresh();
    void onAppChanged();       // 用途 → トランスデューサ/媒質/出力 を切替
    void updateHifu();         // 入力 + 選択媒質 → 焦点音場 (実計算)
    void refreshMaterials();   // Project::materials() → 反映先コンボ
    void syncInputs();         // 用途・型式で使う入力だけを見せる
    void clearResult();        // 設定が変わった: ビームの結果と画像を消す
    void computeBeam();        // いまの設定でビームなどを計算して描く
    void applyMediumToMaterial();  // 選択媒質の ρ, c を材料へ書き込む

private:
    void registerInputs();
    std::unique_ptr<SavedInputs> m_saved;
    ofd::acoustics::ultrasound::Medium currentMedium() const;
    QWidget *buildMedicalTrans();
    QWidget *buildArrayBox();
    QWidget *buildHifuTrans();
    QWidget *buildFocusSection(QWidget *parent);
    QWidget *buildHeatSection(QWidget *parent);
    void fillHeat();               // 選んだ媒質の熱の代表値を入れる
    // 加熱・熱線量とキャビテーション。結果の文を返し、図を描く
    QString heatReport(const ofd::acoustics::ultrasound::FocusedSource &src,
                       const ofd::acoustics::ultrasound::Medium &med, bool shock);
    QWidget *buildNdtTrans();
    QWidget *buildSonarTrans();
    QWidget *buildMedicalOut();
    QWidget *buildHifuOut();
    QWidget *buildNdtOut();
    QWidget *buildSonarOut();
    void fillMediumTable(bool ndt);
    void clearBeam();
    // アレイの設定を読む。使えなければ、理由の文を返す
    QString arrayInput(ofd::acoustics::ultrasound::ArrayBeamInput *in) const;
    void syncImage();              // 「画像の合成」を見せるかと、走査のしかた
    void drawNormalScan(double D, double h, double z, double T, double f, double alpha, double c);

    Project        *m_p;
    bool            m_updating = false;
    int             m_appIdx = 0;      // mock: useState("medical") 0=medical
    QComboBox      *m_app;
    QStackedWidget *m_transStack;
    QStackedWidget *m_outStack;

    // 医療イメージング / medical
    QComboBox *m_arrayType;
    QLineEdit *m_centerFreq;
    // アレイの寸法 (医療と NDT の PAUT で共用)
    QWidget   *m_arrayBox = nullptr;
    QLineEdit *m_elements, *m_pitch, *m_radius, *m_bandwidth, *m_focusDepth;
    // HIFU (入力 + 実計算の表示欄)
    QComboBox *m_hifuType;
    QLineEdit *m_hifuFreq, *m_hifuPower;
    QLineEdit *m_hifuAperture = nullptr;   // 開口径 (直径) [mm]
    QLineEdit *m_hifuFocal = nullptr;      // 曲率半径 R [mm]
    QLabel *m_hifuMedium = nullptr;        // 評価に使った媒質
    QLabel *m_hifuPressure = nullptr;      // 焦点音圧
    QLabel *m_hifuIntensity = nullptr;     // 焦点強度
    QLabel *m_hifuGain = nullptr;          // 音圧利得 kh
    QLabel *m_hifuAtten = nullptr;         // 音源→焦点の減衰
    QLabel *m_hifuBeamWidth = nullptr;     // −6 dB 幅
    QLabel *m_hifuMi = nullptr;            // 機械指標 MI
    QLabel *m_hifuShock = nullptr;         // 衝撃形成距離
    QLabel *m_hifuGoldberg = nullptr;      // Gol'dberg 数
    QLabel *m_hifuRegime = nullptr;        // 非線形域バッジ
    QLabel *m_hifuNote = nullptr;          // 仮定と適用範囲の注記
    QWidget *m_focusSection = nullptr;     // 焦点音場セクション (HIFU のみ表示)
    QWidget *m_heatSection = nullptr;      // 加熱と組織の値 (熱線量かキャビテーションを選んだとき)
    QLineEdit *m_heatOn = nullptr, *m_heatDuty = nullptr, *m_heatOff = nullptr, *m_heatDose = nullptr;
    QLineEdit *m_heatK = nullptr, *m_heatC = nullptr, *m_heatFlow = nullptr;
    QLineEdit *m_cavP = nullptr, *m_cavSigma = nullptr;
    QString m_heatId;                      // 熱の代表値を入れた媒質
    // NDT
    QComboBox *m_probeType, *m_ndtTarget;
    QLineEdit *m_pressure, *m_txPower;      // MI / TI の計算に使う送信の強さ
    QLineEdit *m_ndtFreq, *m_ndtD, *m_ndtFbh, *m_ndtDepth, *m_ndtT, *m_ndtCw, *m_ndtPcs, *m_ndtCycles;
    // パラメトリックアレイ / sonar
    QLineEdit *m_primFreq, *m_diffFreq, *m_sonarD, *m_sonarSpl, *m_sonarR;

    // 媒質 / medium (文献値データベース + 材料への反映)
    QTableWidget *m_medTable;
    QCheckBox    *m_powerLaw, *m_nonlinear;
    QComboBox    *m_matTarget = nullptr;     // 反映先の材料
    QPushButton  *m_applyMedium = nullptr;
    QLabel       *m_applyStatus = nullptr;

    // ビームフォーミング / beamforming
    QCheckBox *m_txFocus, *m_rxFocus, *m_apod, *m_planeWave;
    QLineEdit *m_steerAngle, *m_pwCount, *m_pwAngle;
    QWidget   *m_bfSection = nullptr;

    // 計算結果
    QLabel       *m_result = nullptr;
    MiniPlot     *m_plot = nullptr, *m_plot2 = nullptr;
    FieldHeatmap *m_psf = nullptr, *m_cscan = nullptr;
    QWidget      *m_imageSection = nullptr;
    UltrasoundImagePanel *m_imagePanel = nullptr;

    // 出力 / outputs
    QCheckBox *m_oBeam, *m_oPsf, *m_oBmode, *m_oMiTi;          // medical
    QCheckBox *m_oIspta, *m_oCem43, *m_oCavitation;            // hifu
    QCheckBox *m_oScan, *m_oDac, *m_oSaft;                     // ndt
    QCheckBox *m_oDiffEff, *m_oBeamPattern;                    // sonar
};

} // namespace ofd
