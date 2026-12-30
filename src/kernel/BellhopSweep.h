// BellhopSweep.h — 1 つの受波器の到達を、いくつかの周波数で BELLHOP に計算させる。
//
// 本計算 (kernel/Runner) と同じカーネルを、一時フォルダーで 1 周波数ずつ起動する。
// プロジェクトのファイルには触れない。受波器が 1 点なので、到達ファイルは小さい。
#pragma once
#include <QObject>
#include <QProcess>
#include <QString>
#include <QTemporaryDir>
#include <QVector>
#include <memory>
#include <vector>

#include "../acoustics/core/ArrivalChannel.h"
#include "../core/Project.h"
#include "../io/BellhopIO.h"

namespace ofd {

class BellhopSweep : public QObject {
    Q_OBJECT
public:
    explicit BellhopSweep(QObject *parent = nullptr);
    ~BellhopSweep() override;

    // カーネルの実行ファイル。見つからなければ空
    static QString program();

    // 反射や射線の幅のために、到達の振幅そのものが周波数で変わる設定か。
    // 変わらなければ 1 回の計算で全部の周波数に使える (海水の吸収は式で直せる)
    static bool amplitudeVaries(const UnderwaterOpts &u);

    // 帯域 [low, high] Hz を対数で等分した n 個の周波数。n = 1 なら中央 (相乗平均)
    // 周波数だけを変えて繰り返す設定 (到達の計算、海面の形は固定)
    static UnderwaterOpts prepared(const UnderwaterOpts &u);
    static QVector<double> frequencies(double low_Hz, double high_Hz, int n);

    // 計算を始める。始められなければ false (理由は error())。終わると finished() を出す
    bool start(const UnderwaterOpts &u, const BellhopIO::Receiver &rx, const QVector<double> &freqs_Hz);
    void cancel();
    bool running() const { return m_dir != nullptr; }
    int done() const { return int(m_runs.size()); }
    int total() const { return int(m_freqs.size()); }

    const std::vector<acoustics::ChannelRun> &runs() const { return m_runs; }   // 周波数の昇順
    QString error() const { return m_error; }

signals:
    void progress();
    void finished(bool ok);                        // 中止のときは出さない

private:
    void next();
    void stepDone(bool started);
    void end(const QString &error);

    UnderwaterOpts m_opts;
    BellhopIO::Receiver m_rx;
    QVector<double> m_freqs;
    std::unique_ptr<QTemporaryDir> m_dir;
    QProcess *m_proc = nullptr;
    std::vector<acoustics::ChannelRun> m_runs;
    QString m_error;
};

} // namespace ofd
