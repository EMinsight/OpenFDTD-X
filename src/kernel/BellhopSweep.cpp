// BellhopSweep.cpp
#include "BellhopSweep.h"
#include "Runner.h"
#include "../io/ArrReader.h"

#include <QFile>
#include <QTimer>
#include <cmath>

using namespace ofd;

namespace {
RunConfig config()
{
    RunConfig cfg;
    cfg.kernel = Kernel::Bellhop;
    return cfg;
}
const QString kCase = QStringLiteral("reception");
} // namespace

BellhopSweep::BellhopSweep(QObject *parent) : QObject(parent) {}
BellhopSweep::~BellhopSweep() { cancel(); }

QString BellhopSweep::program() { return Runner::resolvedSolverPath(config()); }

bool BellhopSweep::amplitudeVaries(const UnderwaterOpts &u)
{
    // 幾何学的な射線の幅は周波数によらない。ガウスビームの幅は波長で決まる
    return BellhopIO::surfaceSigma(u) > 0.0 || (u.beamType != QLatin1String("geometric") && u.beamType != QLatin1String("hat"));
}

QVector<double> BellhopSweep::frequencies(double low_Hz, double high_Hz, int n)
{
    QVector<double> f;
    if (n <= 1) return { std::sqrt(low_Hz * high_Hz) };
    for (int i = 0; i < n; ++i) f << low_Hz * std::pow(high_Hz / low_Hz, double(i) / (n - 1));
    return f;
}

UnderwaterOpts BellhopSweep::prepared(const UnderwaterOpts &u)
{
    UnderwaterOpts o = u;
    o.runMode = QStringLiteral("arrivals");
    // 形にする最短の波長は周波数から自動で決まる。どの周波数でも同じ海面になるように固定する
    if (BellhopIO::surfaceShaped(o)) o.waveShortest_m = BellhopIO::shortestWave(o);
    return o;
}

bool BellhopSweep::start(const UnderwaterOpts &u, const BellhopIO::Receiver &rx, const QVector<double> &freqs_Hz)
{
    cancel();
    m_runs.clear();
    m_error.clear();
    m_opts = prepared(u);
    m_rx = rx;
    m_freqs = freqs_Hz;
    if (program().isEmpty()) { m_error = QStringLiteral("bellhopcxx not found"); return false; }
    std::unique_ptr<QTemporaryDir> dir(new QTemporaryDir);
    if (!dir->isValid() || m_freqs.isEmpty()) { m_error = dir->errorString(); return false; }
    m_dir = std::move(dir);
    next();
    return true;
}

void BellhopSweep::cancel()
{
    if (m_proc) {
        m_proc->disconnect(this);
        m_proc->kill();
        m_proc->waitForFinished(3000);
        delete m_proc;
        m_proc = nullptr;
    }
    m_dir.reset();
}

void BellhopSweep::next()
{
    QFile::remove(m_dir->filePath(kCase + QStringLiteral(".arr")));
    m_opts.sonarFreq_kHz = m_freqs[int(m_runs.size())] / 1000.0;
    QString err;
    if (!BellhopIO::writeCase(m_opts, m_dir->path(), kCase, &m_rx, true, &err)) {
        // 呼び出し元が結果を受け取る用意をしてから知らせる
        QTimer::singleShot(0, this, [this, err] { if (m_dir) end(err); });
        return;
    }
    m_proc = new QProcess(this);
    m_proc->setWorkingDirectory(m_dir->path());
    m_proc->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_proc, &QProcess::finished, this, [this] { stepDone(true); });
    connect(m_proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) stepDone(false);
    });
    m_proc->start(program(), Runner::solverArguments(config(), m_dir->filePath(kCase + QStringLiteral(".env"))));
}

void BellhopSweep::stepDone(bool started)
{
    QProcess *proc = m_proc;
    m_proc = nullptr;
    proc->deleteLater();
    ArrHeader header;
    QVector<ArrArrival> arrivals;
    QString err;
    if (!started) return end(proc->errorString());
    if (proc->exitStatus() != QProcess::NormalExit || proc->exitCode() != 0
        || !ArrReader::readArrivals(m_dir->filePath(kCase + QStringLiteral(".arr")), 0, 0, header, arrivals, &err)) {
        // カーネルの最後の行に理由が出る
        const QStringList said = QString::fromLocal8Bit(proc->readAll()).split('\n', Qt::SkipEmptyParts);
        return end(said.isEmpty() ? err : said.last().trimmed());
    }
    m_runs.push_back(ArrReader::channelRun(header, arrivals));
    emit progress();
    if (!m_dir) return;                            // progress の受け手が中止した
    if (int(m_runs.size()) < int(m_freqs.size())) next();
    else end(QString());
}

void BellhopSweep::end(const QString &error)
{
    m_dir.reset();
    m_error = error;
    if (!error.isEmpty()) m_runs.clear();
    emit finished(error.isEmpty());
}
