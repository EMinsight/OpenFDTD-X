// ImpactRatingPanel.h — 測定した床衝撃音レベル (1/3 オクターブ) から単一数値を求める欄。
// Ln,w と CI (ISO 717-2)、IIC (ASTM E989)。計算は acoustics/core/SoundInsulation。
// 床仕上げと天井の低減量を帯域ごとに入れると、施工した後の値も求める。
#pragma once
#include <QStringList>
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

    enum Row { Measured, Covering, Ceiling, RowCount };   // 測定値 / 床仕上げ ΔL / 天井 ΔLd

    // 「周波数, レベル」の表 (CSV など) を読む。帯域が 1 つも読めなければ何も変えずに false
    bool loadFile(const QString &path, Row row = Measured);

    // 表の文字 (低い帯域から)。setLevels は数が合わなければ何も変えずに false
    QStringList levels(Row row = Measured) const;
    bool setLevels(const QStringList &cells, Row row = Measured);

signals:
    void edited(int row);            // 表の行 (Row) の値が変わった
    void useAsBare(double lnw_dB);   // 求めた Ln,w を素床の値に使う

private:
    void recompute();
    // 1 行を数にする (無い帯域は NaN)。戻り値は 100〜3150 Hz で値の無い帯域。used = 1 つでも書いてある
    QStringList read(Row row, double *out, bool *used) const;

    QTableWidget *m_table;
    MiniPlot     *m_plot;
    QLabel       *m_result, *m_note, *m_after;
    QPushButton  *m_use;
    double        m_lnw = 0.0;
};

} // namespace ofd
