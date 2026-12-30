// SpeakerSystemPanel.h — 拡声用スピーカーの表 (指向性・エイミング・ゲイン) と自動エイミング
#pragma once
#include <QStringList>
#include <QVector>
#include <QWidget>

#include "../core/PaSystem.h"

class QComboBox;
class QLabel;
class QPushButton;
class QTableWidget;

namespace ofd {

class Project;

// 指向性の測定値 (表の CSV 1 つか、角度ごとの FRD の組) を読む。name はファイル名かフォルダ名
bool readSpeakerPolar(const QStringList &paths, QString *name, acoustics::SpeakerPolar *polar, QString *error);

class SpeakerSystemPanel : public QWidget {
    Q_OBJECT
public:
    explicit SpeakerSystemPanel(Project *project, QWidget *parent = nullptr);

    void refresh();                                // model → widgets
    int band() const;                              // pa::layout の帯域
    const QVector<PaSpeaker> &speakers() const { return m_sp; }
    // ファイルを読んで models に加え、選んだ行のスピーカーに割り当てる。読めなければ理由を表示して false
    bool importFiles(const QStringList &paths);

signals:
    void edited();                                 // スピーカーか帯域が変わった

private:
    void apply(int row, int column);
    void chooseDirectivity(int row, int index);
    void autoAim();
    void commit(const QString &note = QString());
    QList<int> selectedRows() const;

    Project *m_p;
    QTableWidget *m_table;
    QComboBox *m_band;
    QPushButton *m_aim, *m_reset, *m_remove;
    QLabel *m_note;
    QVector<PaSpeaker> m_sp;
    bool m_updating = false;
};

} // namespace ofd
