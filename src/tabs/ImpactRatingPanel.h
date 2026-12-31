// ImpactRatingPanel.h — 測定した床衝撃音レベル (1/3 オクターブ) から単一数値を求める欄。
// Ln,w と CI (ISO 717-2)、IIC (ASTM E989)。計算は acoustics/core/SoundInsulation。
#pragma once
#include <QWidget>

class QLabel;
class QPushButton;
class QTableWidget;

namespace ofd {

class MiniPlot;

class ImpactRatingPanel : public QWidget {
    Q_OBJECT
public:
    explicit ImpactRatingPanel(QWidget *parent = nullptr);

    // 「周波数, レベル」の表 (CSV など) を読む。帯域が 1 つも読めなければ何も変えずに false
    bool loadFile(const QString &path);

signals:
    void useAsBare(double lnw_dB);   // 求めた Ln,w を素床の値に使う

private:
    void recompute();

    QTableWidget *m_table;
    MiniPlot     *m_plot;
    QLabel       *m_result, *m_note;
    QPushButton  *m_use;
    double        m_lnw = 0.0;
};

} // namespace ofd
