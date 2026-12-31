// PhcFdtdPanel.h — フォトニック結晶の導波路を FDTD の形状として作る (光解析タブ)。中身は core/PhcScene。
#pragma once
#include <QWidget>
#include <functional>

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QDateTime;
class QSpinBox;

namespace ofd {

class Project;
class MiniPlot;
struct TouchstoneData;

// 今の設定から作った入力を計算した結果 (作業ディレクトリの test.snp) を読む。
// 使えなければ理由の文を返し、使えれば空の文字列
QString readPhcResult(const Project &p, TouchstoneData *d, QDateTime *when);

class PhcFdtdPanel : public QWidget {
    Q_OBJECT
public:
    explicit PhcFdtdPanel(Project *project, QWidget *parent = nullptr);
    // 編集中の欄を設定へ取り込む処理 (作る前に呼ぶ)
    void setCommit(std::function<void()> f) { m_commit = std::move(f); }
    // 今の形状などを置き換える。ask = 消える物があれば確認する
    void build(bool ask);
    // 計算した結果から、曲がりの反射率と透過率を出す
    void readBend();

private:
    void refresh();
    Project *m_p;
    std::function<void()> m_commit;
    QComboBox *m_kind, *m_pol, *m_bend;
    QDoubleSpinBox *m_cornerR, *m_cornerShift;
    QWidget *m_corner;
    QSpinBox *m_length, *m_rows, *m_cells;
    QPushButton *m_build, *m_read;
    QLabel *m_note, *m_status, *m_bendNote;
    MiniPlot *m_plot;
    QString m_shape;                     // 図を出したときの設定。変わったら消す
};

} // namespace ofd
