// RirSummaryPanel.h — 音響タブで選んだ指標・解析タイプ・帯域の結果。
//
// 設定中の RIR (実測RIR分析タブと同じファイル) を同じ手順で解析し、選んだ分だけを出す。
#pragma once
#include <QWidget>
#include <memory>

class QLabel;
class QPushButton;
class QTableWidget;

namespace ofd {

class MiniPlot;
class Project;

class RirSummaryPanel : public QWidget {
    Q_OBJECT
public:
    explicit RirSummaryPanel(Project *project, QWidget *parent = nullptr);
    ~RirSummaryPanel() override;

    void compute();
    // 設定が変わったあとの表示。読むファイルか解析の条件が変われば、結果は消す
    void refresh();
    // 対象帯域 (AcousticOpts::bandRange) に中心周波数が入るか
    static bool bandInRange(int range, double centerHz);

private:
    struct Result;
    QString inputKey() const;
    void show_();
    Project *m_p;
    QPushButton *m_run;
    QLabel *m_status;
    MiniPlot *m_plot;
    QTableWidget *m_table;
    std::unique_ptr<Result> m_result;
};

} // namespace ofd
