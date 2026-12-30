// AbxPanel.h — 2 つの WAV の聞き比べ (二重盲検 ABX テスト)。音源モデリングタブ「可聴化」。
// 再生は外部プレイヤーに任せる (Qt Multimedia は使わない)。設定と結果はプロジェクトに
// 保存しない — 記録は CSV に書き出す。
#pragma once
#include <QVector>
#include <QWidget>
#include <functional>
#include <memory>

class QCheckBox;
class QLabel;
class QLineEdit;
class QProcess;
class QPushButton;
class QSpinBox;
class QTemporaryDir;

namespace ofd {

class Project;

// 外部プレイヤーで鳴らす。コマンド型 (ffplay / aplay / afplay) が無ければ OS の
// 既定のアプリで開く。holder を渡すと、前に鳴らしていたものを止めてから鳴らす
bool playWav(const QString &path, QObject *parent = nullptr, QProcess **holder = nullptr);

class AbxPanel : public QWidget {
    Q_OBJECT
public:
    explicit AbxPanel(Project *project, QWidget *parent = nullptr);
    ~AbxPanel() override;

    void setFiles(const QString &a, const QString &b);
    void start();                    // 準備して 1 回目へ
    void answer(bool isB);           // X の答え。最後の回なら結果を出す
    void stop();                     // やめる (それまでの答えは捨てる)
    bool running() const { return m_dir != nullptr && !m_done; }
    bool saveCsv(const QString &path) const;

    // 試験用: 再生の代わりに呼ぶ
    std::function<bool(const QString &)> player;

private:
    struct Trial { bool xIsB; bool answerB; };
    void nextTrial();
    void play(const QString &name);
    void updateButtons();
    void say(const QString &text);

    Project     *m_p;
    QLineEdit   *m_file[2];
    QCheckBox   *m_match;
    QSpinBox    *m_trials;
    QPushButton *m_startBtn, *m_playBtn[3], *m_answerBtn[2], *m_saveBtn;
    QLabel      *m_status;
    std::unique_ptr<QTemporaryDir> m_dir;   // 聞き比べ用の A・B・X
    QVector<Trial> m_log;
    QString      m_names[2];                // 始めたときの A・B のファイル
    int          m_total = 0;
    bool         m_xIsB = false;
    bool         m_done = false;
    bool         m_busy = false;
    QProcess    *m_proc = nullptr;
};

} // namespace ofd
