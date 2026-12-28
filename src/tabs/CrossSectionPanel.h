// CrossSectionPanel.h — 伝送線路タブの「任意の断面」の節。
//
// 層と導体の表から、多導体線路の行列・モード・結合を em/CrossSection で求める。
// 線路長・周波数・基準インピーダンス・導電率はタブの上の欄を使う。
// 設定は Project::tline().section (.ofdx "transmission_line.cross_section")。
#pragma once
#include "../em/CrossSection.h"
#include "../widgets/SectionBox.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QTimer;

namespace ofd {

class MiniPlot;
class Project;
struct TransmissionLineOpts;

class CrossSectionPanel : public SectionBox {
    Q_OBJECT
public:
    explicit CrossSectionPanel(Project *project, QWidget *parent = nullptr);

    void refresh();                     // model → widgets
    void recompute();                   // 少し待ってまとめて計算する
    const em::XsResult &result() const { return m_r; }
    // 2N ポートの S を書く。書けた点数 (失敗なら 0 と理由)
    int writeTouchstone(const QString &path, QString *err);

private:
    void solve();
    void showResult(const TransmissionLineOpts &t);
    void showMatrix();
    void fillTables();
    void onLayerEdited(int row, int column);
    void onConductorEdited(int row, int column);
    void edited();

    Project      *m_p;
    bool          m_updating = false;
    em::XsResult  m_r;
    QTimer       *m_timer;
    QWidget      *m_body;               // 使うときだけ出す
    QCheckBox    *m_show, *m_bottom, *m_top;
    QComboBox    *m_preset, *m_kind;
    QTableWidget *m_layers, *m_conductors, *m_table, *m_matrix;
    QWidget      *m_view;
    QSpinBox     *m_drive, *m_watch;
    QWidget      *m_result;
    MiniPlot     *m_plot;
    QLabel       *m_note;
    QPushButton  *m_save;
};

} // namespace ofd
