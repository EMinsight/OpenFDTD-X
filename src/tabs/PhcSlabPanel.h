// PhcSlabPanel.h — 薄い板 (スラブ) の実効屈折率を求め、フォトニック結晶の屈折率に入れる (光解析タブ)。
#pragma once
#include <QVector>
#include <QWidget>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;

namespace ofd {

class Project;

class PhcSlabPanel : public QWidget {
    Q_OBJECT
public:
    explicit PhcSlabPanel(Project *project, QWidget *parent = nullptr);

private:
    void refresh();
    void apply();
    double index() const;                // 選んだ偏光の実効屈折率 (無ければ 0)
    bool   insideCircle() const;         // 板の材料が円の中 (柱) か、外 (孔) か
    Project *m_p;
    QVector<QLineEdit *> m_edit;
    QComboBox *m_pol;
    QPushButton *m_apply;
    QLabel *m_status;
};

} // namespace ofd
