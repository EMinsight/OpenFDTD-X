// PhcBandPanel.h — フォトニック結晶のバンド構造とギャップを計算して出す (光解析タブ)。
//
// 格子・a・r/a は節の欄、屈折率はこのパネルの欄 (どちらも OpticalOpts に保存)。計算は別スレッド。
#pragma once
#include <QWidget>
#include <functional>
#include <memory>

class QLabel;
class QLineEdit;
class QPushButton;
class QThread;

namespace ofd {

class MiniPlot;
class Project;

class PhcBandPanel : public QWidget {
    Q_OBJECT
public:
    explicit PhcBandPanel(Project *project, QWidget *parent = nullptr);
    ~PhcBandPanel() override;

    // 「RCWA の対象層」の番号 (1 始まり)。編集中の値を取り込んでから返すこと
    void setLayer(std::function<int()> f) { m_layer = std::move(f); }
    void compute();
    void takeLayer();
    bool running() const { return m_thread != nullptr; }
    bool exportCsv(const QString &path, QString *err) const;

private:
    struct Input;
    struct Result;
    Input input() const;
    void refresh();
    void show_();
    Project *m_p;
    std::function<int()> m_layer;
    QLineEdit *m_circle, *m_back;
    QPushButton *m_run, *m_save;
    QLabel *m_status;
    MiniPlot *m_plot;
    QThread *m_thread = nullptr;
    std::unique_ptr<Result> m_result;
    QString m_note;
};

} // namespace ofd
