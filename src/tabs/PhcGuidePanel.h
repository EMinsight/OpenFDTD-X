// PhcGuidePanel.h — フォトニック結晶の円を 1 列抜くか、半径や両側の間隔を変えた導波路の分散 (光解析タブ)。
//
// 格子と屈折率はバンド構造と同じ設定を使う。計算は別スレッド。
#pragma once
#include <QPointF>
#include <QVector>
#include <QWidget>
#include <memory>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSlider;
class QThread;

namespace ofd {

class FieldHeatmap;
class MiniPlot;
class Project;

class PhcGuidePanel : public QWidget {
    Q_OBJECT
public:
    explicit PhcGuidePanel(Project *project, QWidget *parent = nullptr);
    ~PhcGuidePanel() override;

    void compute();
    bool running() const { return m_thread != nullptr; }
    // 計算済みの FDTD の結果 (core/PhcScene で作った入力) から読んだ波数を、分散のグラフに重ねる
    void overlayFdtd();
    // 結果が無ければ false
    bool exportCsv(const QString &path, QString *err) const;

private:
    struct Input;
    struct Result;
    Input input() const;
    void refresh();
    void show_();
    void showPlot();
    void showModes();                    // 選べるモードを偏光に合わせる
    void showField();
    void clearFdtd();
    int  at() const;                     // 選んだ点 (PhcWaveguide::k の添字。無ければ -1)
    Project *m_p;
    QLineEdit *m_radius, *m_width;
    QPushButton *m_run, *m_save;
    QLabel *m_status;
    QComboBox *m_pol;
    QPushButton *m_fdtd;
    QLabel *m_fdtdNote;
    QVector<QPointF> m_fdtdPoints;       // (ka/2π, a/λ)
    int m_fdtdPol = 0;                   // 0 = E 偏光、1 = H 偏光
    double m_fdtdA = 0.0;                // 読んだときの格子定数 [nm]
    MiniPlot *m_plot;
    QWidget *m_fieldBox;
    QComboBox *m_mode, *m_what;
    QSlider *m_k;
    QLabel *m_point;
    FieldHeatmap *m_map;
    QString m_note;
    QThread *m_thread = nullptr;
    std::unique_ptr<Result> m_result;
    const Result *m_shown = nullptr;     // モードの一覧に出している結果
};

} // namespace ofd
