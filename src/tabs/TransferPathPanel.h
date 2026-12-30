// TransferPathPanel.h — 伝達経路解析 (TPA)。経路ごとの伝達関数と力の CSV から、耳の音圧への寄与を出す。
// 計算は acoustics/core/TransferPath。データは保存しない (CSV を読み直す)。
#pragma once
#include <QWidget>
#include <complex>
#include <vector>

class QCheckBox;
class QComboBox;
class QLabel;
class QTableWidget;

namespace ofd {

class MiniPlot;

class TransferPathPanel : public QWidget {
    Q_OBJECT
public:
    explicit TransferPathPanel(QWidget *parent = nullptr);

    // CSV の中身を読む。読めなければ前のデータを残し、理由 (行番号つき) を欄に出して false を返す。
    bool load(const QString &csv);
    static QString example();

private:
    void open();
    void saveExample();
    void refresh();

    QStringList m_paths;
    std::vector<double> m_f;                                       // 昇順 [Hz]
    std::vector<std::vector<std::complex<double>>> m_pressure;     // [経路][周波数] Pa (実効値)
    QComboBox *m_line;
    QCheckBox *m_aWeight;
    QTableWidget *m_table;
    MiniPlot *m_plot;
    QLabel *m_summary;
};

} // namespace ofd
