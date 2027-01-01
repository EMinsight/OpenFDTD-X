// HeadMicBox.h — 両耳の可聴化を、ダミーヘッドのマイクで録った音にする設定 (.ofdx "acoustic.image_source.microphone")。
// 計算は acoustics/core/HeadMicrophone。
#pragma once
#include <QWidget>

#include "../core/Project.h"

class QCheckBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;

namespace ofd {

struct AuralRenderResult;

class HeadMicBox : public QWidget {
    Q_OBJECT
public:
    explicit HeadMicBox(Project *project, QWidget *parent = nullptr);

    // model → widgets。ears = 両耳の音を計算して書き出す設定か、computed = RIR を計算する設定か
    void refresh(bool ears, bool computed);
    static QString resultText(const AuralRenderResult &r, const AcousticOpts::ImageSource::Microphone &m);

signals:
    void presetApplied();                             // 出力形式や音源の動きも変わった

private:
    void apply();
    void nearEars();                                  // 耳元の音の設定をまとめて入れる

    Project *m_p;
    QCheckBox *m_on, *m_flat;
    QWidget *m_values;
    QDoubleSpinBox *m_level, *m_noise, *m_most;
    QPushButton *m_near;
    QLabel *m_note;
    bool m_updating = false;
};

} // namespace ofd
