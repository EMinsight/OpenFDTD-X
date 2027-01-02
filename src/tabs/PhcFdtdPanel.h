// PhcFdtdPanel.h — フォトニック結晶の導波路を FDTD の形状として作る (光解析タブ)。中身は core/PhcScene。
#pragma once
#include "../core/PhcScene.h"
#include "../kernel/Runner.h"

#include <QElapsedTimer>
#include <QWidget>
#include <functional>

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QDateTime;
class QSpinBox;

namespace ofd {

class Project;
class MiniPlot;
struct SweepResult;
struct TouchstoneData;
class SweepRunner;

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
    // 計算した波形から、共振器の共振の波長と Q 値を出す
    void readCavity();
    // 角の円の候補を順に計算して、狙う波長でよく通るものを探す。計算中なら中止する
    void searchCorner();
    bool searching() const;
    void setRunConfig(const RunConfig &cfg) { m_run = cfg; }

private:
    void refresh();
    Project *m_p;
    std::function<void()> m_commit;
    QComboBox *m_kind, *m_pol, *m_bend;
    QDoubleSpinBox *m_cornerR, *m_cornerShift;
    QWidget *m_corner, *m_cavity;
    QSpinBox *m_count;
    QDoubleSpinBox *m_cavityShift;
    QSpinBox *m_length, *m_rows, *m_cells;
    QPushButton *m_build, *m_read, *m_readQ;
    void cornerDone(int index, const SweepResult &r);
    void showSearch();
    SweepRunner *m_sweep;
    RunConfig m_run;
    QLineEdit *m_from, *m_to;            // 狙う波長 [nm] (空 = ギャップ全体)
    QPushButton *m_search, *m_use;
    QLabel *m_searchNote;
    QVector<PhcCorner> m_corners;        // 計算中・計算済みの候補
    QVector<PhcBend> m_cornerBends;
    QVector<Probe> m_cornerProbes;
    int m_cornerCount = 0;               // 終わった数
    bool m_cornerStopped = false;
    PhcCorner m_best;
    QString m_searchDir;                 // 計算した場所
    QString m_searchShape;               // 探したときの設定 (角の円を除く)
    QElapsedTimer m_clock;
    QLabel *m_note, *m_status, *m_bendNote;
    MiniPlot *m_plot;
    QString m_shape;                     // 図を出したときの設定。変わったら消す
};

} // namespace ofd
