// SourceMotionBox.h — 可聴化の書き出しで 1 番目の音源と頭を動かす設定 (.ofdx "acoustic.image_source.motion")。
// 計算は acoustics/core/MovingSource。
#pragma once
#include <QWidget>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPlainTextEdit;

namespace ofd {

class Project;
namespace acoustics { struct MotionCheck; }

class SourceMotionBox : public QWidget {
    Q_OBJECT
public:
    explicit SourceMotionBox(Project *project, QWidget *parent = nullptr);

    void refresh();                                   // model → widgets
    // 書き出せない設定なら、その理由。書き出せれば空
    QString problem() const;
    static QString problemText(const acoustics::MotionCheck &m);
    static QString resultText(const acoustics::MotionCheck &m, int tailPoints, bool headTurns);

private:
    void apply();
    void show(int kind);

    Project *m_p;
    QComboBox *m_kind;
    QWidget *m_circle;
    QDoubleSpinBox *m_radius, *m_period, *m_height;
    QCheckBox *m_clockwise, *m_faces, *m_turn;
    QDoubleSpinBox *m_turnAngle, *m_turnPeriod;
    QPlainTextEdit *m_points;
    QLabel *m_note;
    int  m_badLine = 0;                               // 読めない行 (1 起点)。0 なら全部読めた
    bool m_updating = false;
};

} // namespace ofd
