// PhcFdtdPanel.h — フォトニック結晶の導波路を FDTD の形状として作る (光解析タブ)。中身は core/PhcScene。
#pragma once
#include <QWidget>
#include <functional>

class QComboBox;
class QLabel;
class QPushButton;
class QSpinBox;

namespace ofd {

class Project;

class PhcFdtdPanel : public QWidget {
    Q_OBJECT
public:
    explicit PhcFdtdPanel(Project *project, QWidget *parent = nullptr);
    // 編集中の欄を設定へ取り込む処理 (作る前に呼ぶ)
    void setCommit(std::function<void()> f) { m_commit = std::move(f); }
    // 今の形状などを置き換える。ask = 消える物があれば確認する
    void build(bool ask);

private:
    void refresh();
    Project *m_p;
    std::function<void()> m_commit;
    QComboBox *m_kind, *m_pol;
    QSpinBox *m_length, *m_rows, *m_cells;
    QPushButton *m_build;
    QLabel *m_note, *m_status;
};

} // namespace ofd
