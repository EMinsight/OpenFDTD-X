// SourceMotionBox.h — 可聴化の書き出しで音源と頭を動かす設定 (.ofdx "acoustic.image_source.motion")。
// 音源を混ぜて鳴らすときは、音源を選んで 1 つずつ動かせる (2 つ目からは "acoustic.sources" の行の "motion")。
// 計算は acoustics/core/MovingSource。
#pragma once
#include <QStringList>
#include <QVector>
#include <QWidget>

#include "../core/Project.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;

namespace ofd {

namespace acoustics { struct MotionCheck; }

class SourceMotionBox : public QWidget {
    Q_OBJECT
public:
    explicit SourceMotionBox(Project *project, QWidget *parent = nullptr);

    void refresh();                                   // model → widgets
    // 混ぜて鳴らす音源の行 (AcousticOpts::sources の番号、鳴らす順) と名前。混ぜなければ空
    void setSources(const QVector<int> &rows, const QStringList &names);
    // 書き出せない設定なら、その理由。書き出せれば空
    QString problem() const;
    // 頭の向きの記録 (1 行に 時刻 [s]、左右、上下、傾き [°]) を読む。読めなければ理由を返し、設定は変えない
    QString readHead(const QString &path);
    static QString problemText(const acoustics::MotionCheck &m);
    static QString resultText(const acoustics::MotionCheck &m, int tailPoints, bool headTurns);

private:
    void apply();
    void show(int kind);
    void showHead();
    int  row() const;                                 // いま決めている音源の行。-1 なら image_source.motion
    AcousticOpts::ImageSource::Motion &target() const;

    Project *m_p;
    QVector<int> m_rows;
    QComboBox *m_which;                               // どの音源の動きを決めるか
    int  m_shown = -1;                                // 欄に出している音源の行
    QComboBox *m_kind;
    QWidget *m_circle;
    QDoubleSpinBox *m_radius, *m_period, *m_height, *m_start;
    QCheckBox *m_clockwise, *m_faces, *m_turn;
    QComboBox *m_turnKind;
    QWidget *m_sweep;
    QDoubleSpinBox *m_turnAngle, *m_turnPeriod;
    QPushButton *m_headFile;
    QPlainTextEdit *m_headPoints;
    QLabel *m_headNote;
    // m_headPoints の文を読んだもの。記録は長いので、設定が変わるたびには読み直さない
    QVector<AcousticOpts::ImageSource::Motion::Pose> m_headRead;
    int  m_badHead = 0;                               // 読めない行 (1 起点)
    QPlainTextEdit *m_points;
    QLabel *m_note;
    int  m_badLine = 0;                               // 読めない行 (1 起点)。0 なら全部読めた
    bool m_updating = false;
};

} // namespace ofd
