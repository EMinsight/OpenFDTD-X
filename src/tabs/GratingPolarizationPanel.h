// GratingPolarizationPanel.h — 解き終えた RCWA の結果から、任意の直線偏光で入射したときの
// 次数ごとの効率と偏光の状態、0 次の反射の Ψ と Δ を出す (光学ソルバタブの RCWA のページ)。
//
// orcwa は TE と TM の複素振幅 (rcwa_amplitudes.csv) を出すので、偏光角を変えても解き直さない。
// 向きと偏光に直すには周期・入射角・両側の屈折率が要る。それを今の設定から取るので、同じ
// フォルダーの rcwa_orders.csv の効率と照合し、合わなければ (計算の後で設定を変えたら) 出さない。
#pragma once
#include "../io/RcwaEfficiency.h"
#include "../optics/GratingPolarization.h"

#include <QWidget>

class QComboBox;
class QLabel;
class QPushButton;
class QTableWidget;

namespace ofd {

class MiniPlot;
class Project;
struct OpticalOpts;

class GratingPolarizationPanel : public QWidget {
    Q_OBJECT
public:
    explicit GratingPolarizationPanel(Project *project, QWidget *parent = nullptr);

    void setAngle(double psi_deg);               // 偏光角。計算し直さずに表へ効く
    void load();                                 // 作業フォルダーの結果を読む
    bool loadFrom(const QString &dir);
    bool exportCsv(const QString &path, QString *err) const;

    // 今の設定での向きの計算の前提。freqHz は分散材料のため
    static grating::Setup setup(const OpticalOpts &o, double freqHz);

private:
    void refresh();                              // 設定が変わった → 照合し直す
    void rebuild();
    void clear(const QString &why, bool bad);
    double worstMismatch(QString *where) const;

    Project         *m_p;
    double           m_psi = 0.0;
    rcwa::Amplitudes m_amps;
    rcwa::Orders     m_orders;
    QString          m_file, m_loaded;           // 読んだファイルと、読んだときの更新時刻
    QPushButton     *m_read, *m_save;
    QComboBox       *m_freq, *m_side;
    QLabel          *m_status, *m_zero;
    QWidget         *m_out;
    QTableWidget    *m_table;
    MiniPlot        *m_plot;
};

} // namespace ofd
