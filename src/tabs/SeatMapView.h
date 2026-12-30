// SeatMapView.h — 上から見た室に、客席の格子の値を色で描く (左が舞台)
#pragma once
#include <QString>
#include <QWidget>
#include <vector>

namespace ofd {

class SeatMapView : public QWidget {
public:
    explicit SeatMapView(QWidget *parent = nullptr);

    // x・y は室の寸法に対する割合 (0〜1)
    struct Mark {
        double x, y, v;
        QString name;
        bool source;                               // 音源は黒丸、それ以外は白い輪
    };
    // 室の長さと幅 [m]、格子の値、印、色の下限 (赤) と上限 (緑)
    void set(double length, double width, const std::vector<Mark> &cells, const std::vector<Mark> &marks, double low, double high);
    void setSuffix(const QString &unit) { m_unit = unit; }      // ツールチップの単位

protected:
    void paintEvent(QPaintEvent *) override;
    bool event(QEvent *e) override;

private:
    QRectF plan() const;
    QRectF cell(const Mark &c) const;
    QColor colour(double v) const;

    double m_l = 1, m_w = 1, m_low = 0, m_high = 1;
    QString m_unit;
    std::vector<Mark> m_cells, m_marks;
};

} // namespace ofd
