// HeatingPanel.h — FDTD の結果から発熱・SAR・温度上昇の分布を出す節。
//
// SAR タブと連成解析タブが使う。計算は kernel/FieldHeating を別スレッドで回す。設定は
// Project::thermal() と Material::thermal (.ofdx "thermal")。
#pragma once
#include "../widgets/SectionBox.h"

#include <QPointer>
#include <QThread>
#include <QVector>
#include <atomic>
#include <memory>
#include <vector>

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSlider;
class QTableWidget;

namespace ofd {

class FieldHeatmap;
class MiniPlot;
class Project;
struct HeatingResult;

class HeatingPanel : public SectionBox {
    Q_OBJECT
public:
    explicit HeatingPanel(Project *project, QWidget *parent = nullptr);
    ~HeatingPanel() override;

    // 直近の計算結果。無い、または設定を変えて古くなったら nullptr
    const HeatingResult *result() const { return m_r.get(); }
    void refresh();                       // model → widgets
    void start();                         // 計算を始める (実行中なら中止する)
    void fileUpdated();                   // カーネルの実行が終わった
    bool running() const { return m_cancel != nullptr; }
    bool writeCsv(const QString &path, QString *err) const;

signals:
    void resultChanged();                 // 計算が終わった / 結果が古くなった

private:
    enum Quantity { Loss, Sar10g, Sar1g, Steady, After };
    void fillMaterials();
    void fillFrequencies();
    void onMaterialEdited(int row, int column);
    void applyPreset();
    void store();
    void stale();                         // 結果を捨てる
    void showResult();
    void showSlice();
    const std::vector<double> *values(int quantity) const;

    Project         *m_p;
    bool             m_updating = false;
    QString          m_file;              // 選んだファイル。空 = プロジェクトの隣
    QString          m_seen;              // 周波数を読んだファイルと更新時刻
    std::shared_ptr<HeatingResult>     m_r;
    std::shared_ptr<std::atomic<bool>> m_cancel;
    QVector<QPointer<QThread>> m_threads;    // 動いているか、中止して終わるのを待っている計算
    QLineEdit       *m_path;
    QComboBox       *m_freq, *m_kind, *m_edge, *m_preset, *m_quantity, *m_axis;
    QDoubleSpinBox  *m_power, *m_density, *m_film, *m_time;
    QTableWidget    *m_materials, *m_table;
    QPushButton     *m_run, *m_csv;
    QLabel          *m_status, *m_where;
    QWidget         *m_out;
    FieldHeatmap    *m_map;
    QSlider         *m_slice;
    MiniPlot        *m_plot;
};

} // namespace ofd
