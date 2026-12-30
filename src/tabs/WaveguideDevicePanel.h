// WaveguideDevicePanel.h — 導波路・リング・MZI の値を、断面の固有モードから計算して出す (光解析タブ)。
//
// 断面 (幅・高さ・材料) は 3 つの欄で共通で、OpticalOpts に保存する。計算は別スレッド。
#pragma once
#include <QWidget>
#include <memory>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QThread;

namespace ofd {

class MiniPlot;
class Project;

class WaveguideDevicePanel : public QWidget {
    Q_OBJECT
public:
    enum Kind { Modes, Ring, Mzi };
    WaveguideDevicePanel(Project *project, Kind kind, QWidget *parent = nullptr);
    ~WaveguideDevicePanel() override;

    void compute();
    bool running() const { return m_thread != nullptr; }

private:
    struct Input;
    struct Result;
    static Result solve(const Input &in);
    Input input() const;
    void refresh();
    void show_();
    Project *m_p;
    Kind m_kind;
    QLineEdit *m_w, *m_h;
    QComboBox *m_core, *m_clad;
    QPushButton *m_run;
    QLabel *m_status;
    MiniPlot *m_plot;
    QThread *m_thread = nullptr;
    std::unique_ptr<Result> m_result;
    bool m_updating = false;
};

} // namespace ofd
