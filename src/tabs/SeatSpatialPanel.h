// SeatSpatialPanel.h — 客席の面の空間印象の分布 (BQI・LF・LFC)。
//
// ホール解析タブの寸法の直方体を、鏡像法 (acoustics/core/SpatialRir) で席ごとに計算する。
// 音源は舞台の前の 1 点、席はどれも音源を向く。代表の受音点では 80 ms 以降の IACC も求める。
// 計算は裏で行い、室か吸音率が変わったら結果を捨てる。
#pragma once
#include <QString>
#include <QWidget>
#include <array>
#include <atomic>
#include <memory>
#include <vector>

#include "../kernel/SpatialRirJob.h"

class QComboBox;
class QLabel;
class QPushButton;

namespace ofd {

class Project;
class SeatMapView;

class SeatSpatialPanel : public QWidget {
    Q_OBJECT
public:
    typedef std::array<double, 3> Point;
    // source と receivers は、室の寸法 (0〜1) に対する x・y と、床からの高さ [m]
    SeatSpatialPanel(Project *project, const Point &source, const std::vector<Point> &receivers, QWidget *parent = nullptr);
    ~SeatSpatialPanel() override;

    void start();                                  // 計算中なら中止
    bool running() const { return m_cancel != nullptr; }
    bool measuredHead() const { return m_used.directions > 0; }     // 結果が SOFA の頭によるものか
    // 代表の受音点 i の結果。無ければ nullptr
    const acoustics::SpatialMetrics *receiver(int i) const;
    const std::vector<acoustics::SpatialMetrics> &seats() const { return m_seats; }   // 格子 (前の列から) と受音点

signals:
    void resultChanged();

private:
    void refresh();
    void clear(const QString &status);
    void showResult();
    SpatialRirStatus prepare(SeatMapJob *job) const;

    Project *m_p;
    Point m_source;
    std::vector<Point> m_receivers;
    QPushButton *m_run;
    QComboBox *m_what;
    SeatMapView *m_view;
    QLabel *m_status;
    std::shared_ptr<std::atomic<bool>> m_cancel;
    QString m_key;
    HeadChoice m_used;
    std::vector<acoustics::SpatialMetrics> m_seats;
};

} // namespace ofd
