// CabinResponsePanel.h — 車室の周波数応答 (音源から耳まで、吸音内装込み)。
// 車内音響タブの寸法・音速と「吸音内装」のチェックを受け取り、直方体の空洞の応答
// (acoustics/core/CavityResponse) を、内装ありと無しで並べて描く。設定は保存しない (タブと同じ)。
#pragma once
#include <QWidget>

class QDoubleSpinBox;
class QLabel;
class QTableWidget;

namespace ofd {

class MiniPlot;

class CabinResponsePanel : public QWidget {
    Q_OBJECT
public:
    explicit CabinResponsePanel(QWidget *parent = nullptr);

    struct Room {
        double size_m[3] = { 0.0, 0.0, 0.0 };       // 前後・左右・上下
        double c_mps = 0.0, fMax_Hz = 0.0;
        bool roof = true, carpet = true, door = true, seat = true;
    };
    void setRoom(const Room &room);

private:
    void update();
    double cell(int row, int column) const;         // 表の値。読めなければ NaN

    Room m_room;
    QDoubleSpinBox *m_source[3], *m_ear[3], *m_bare;
    QTableWidget *m_trim, *m_peaks;
    MiniPlot *m_plot;
    QLabel *m_summary;
};

} // namespace ofd
