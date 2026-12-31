// PhcDefectPanel.h — フォトニック結晶の円を 1 つ抜くか、半径を変えたときの欠陥モード (光解析タブ)。
//
// 格子と屈折率はバンド構造と同じ設定を使う。計算は別スレッド。
#pragma once
#include <QWidget>
#include <memory>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QThread;

namespace ofd {

class FieldHeatmap;
class Project;

class PhcDefectPanel : public QWidget {
    Q_OBJECT
public:
    explicit PhcDefectPanel(Project *project, QWidget *parent = nullptr);
    ~PhcDefectPanel() override;

    void compute();
    bool running() const { return m_thread != nullptr; }

private:
    struct Input;
    struct Result;
    Input input() const;
    void refresh();
    void show_();
    void showField();
    Project *m_p;
    QLineEdit *m_radius;
    QPushButton *m_run;
    QLabel *m_status;
    QComboBox *m_pick;
    FieldHeatmap *m_map;
    QThread *m_thread = nullptr;
    std::unique_ptr<Result> m_result;
};

} // namespace ofd
