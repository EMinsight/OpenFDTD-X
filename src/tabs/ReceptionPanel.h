// ReceptionPanel.h — 水中音響タブの「受信波形」。
//
// 選んだ受波器に届く到達 (振幅・位相・遅延) から、広い帯域の受信波形を作る。計算は
// acoustics/core/ArrivalChannel。到達は、この受波器だけを BELLHOP に計算させるか
// (kernel/BellhopSweep)、直前の計算の到達ファイル (.arr) から読む。
#pragma once
#include <QString>
#include <QWidget>
#include <vector>

#include "../acoustics/core/ArrivalChannel.h"
#include "../io/ArrReader.h"
#include "../io/BellhopIO.h"

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QTableWidget;

namespace ofd {

class BellhopSweep;
class MiniPlot;
class Project;

class ReceptionPanel : public QWidget {
    Q_OBJECT
public:
    explicit ReceptionPanel(Project *project, QWidget *parent = nullptr);
    ~ReceptionPanel() override;

    // 直前の計算の到達ファイル。空なら、無くなったとみなす
    void setArrivals(const QString &path);
    const QString &arrivals() const { return m_arrPath; }

    void start();                                  // この受波器の到達を計算する。計算中なら中止
    // WAV に書く。received なら受信波形、そうでなければインパルス応答。最大値が 1 になるようにそろえる
    bool exportWav(const QString &path, bool received);
    bool hasResult() const { return !m_out.impulse.empty(); }
    const acoustics::ChannelOutput &output() const { return m_out; }
    const acoustics::ChannelSummary &summary() const { return m_summary; }

    // 自動の値を解いたあとの設定
    struct Settings {
        BellhopIO::Receiver receiver;
        double center_Hz = 0.0, low_Hz = 0.0, high_Hz = 0.0, sampleRate_Hz = 0.0;
        int    runs = 1;
    };
    Settings settings() const;

public slots:
    void refresh();                                // model → widgets

signals:
    void wavExported(const QString &path);

private:
    void apply();
    void projectChanged();
    void updateState();                            // 自動の値の表示とボタン
    bool useFile() const;
    QString key() const;                           // 計算の入力。変わったら結果は古い
    void readFile();
    void clear(const QString &status);
    void compute();                                // 到達 → 波形・指標・図
    void showPlot();
    void exportDialog(bool received);

    Project *m_p;
    BellhopSweep *m_sweep;
    bool m_updating = true;                        // 作り終わって refresh() するまで apply() しない

    QString m_arrPath;
    ArrHeader m_arr;
    bool m_arrVaries = false;                      // その計算の振幅が、周波数で変わる設定だったか
    std::vector<acoustics::ChannelRun> m_runs;
    bool m_fromFile = false;
    BellhopIO::Receiver m_at;                      // m_runs の受波器
    QString m_key;
    acoustics::ChannelOutput m_out;
    acoustics::ChannelSummary m_summary;
    double m_ring = 0.0;                           // 最初の到達より前の、帯域を絞った尾 [s]
    double m_fs = 0.0;

    QComboBox *m_source, *m_pulse, *m_runCount, *m_rate, *m_show;
    QDoubleSpinBox *m_depth, *m_range, *m_low, *m_high, *m_ms;
    QPushButton *m_run, *m_saveIr, *m_saveRx;
    QLabel *m_auto, *m_status, *m_tableNote, *m_saved;
    QTableWidget *m_table;
    MiniPlot *m_paths, *m_plot;
};

} // namespace ofd
