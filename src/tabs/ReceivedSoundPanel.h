// ReceivedSoundPanel.h — 壁や囲いを通った後の音を WAV に書き出して聞く (防音・遮音設計タブ)
#pragma once
#include <QString>
#include <QWidget>
#include <functional>
#include <vector>

class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QProcess;
class QPushButton;

namespace ofd {

class Project;

// 帯域ごとの下がり方 [dB]。空なら計算できていない
struct SoundDrop {
    QString what;                       // 画面に出す説明
    std::vector<double> bandHz, drop_dB;
    double reverb_s = 0.0;              // drop_dB が前提とする受音室の残響時間。0 なら残響時間に依らない
};

class ReceivedSoundPanel : public QWidget {
    Q_OBJECT
public:
    ReceivedSoundPanel(Project *project, std::function<SoundDrop()> drop, QWidget *parent = nullptr);
    ~ReceivedSoundPanel() override;
    bool running() const { return m_busy; }
    void allowOverwrite(const QString &path) { m_mine = path; }

private:
    void render();
    void play(const QString &path);

    Project *m_p;
    std::function<SoundDrop()> m_drop;
    QLineEdit *m_in, *m_out;
    QDoubleSpinBox *m_room, *m_noise, *m_gain;
    QPushButton *m_run, *m_playIn, *m_playOut, *m_stop;
    QLabel *m_status;
    QProcess *m_player = nullptr;
    QString m_mine;                     // 上書きしてよい出力 (保存先の画面で選んだか、ここで書いたもの)
    QString m_written;                  // 最後に書けた出力
    bool m_busy = false;
};

} // namespace ofd
