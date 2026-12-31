// acoustics_check.cpp — GUI の AcousticRunner から OpenAcoustics の実ソルバーを検証する。
// 引数は OpenAcoustics のルートと出力先。解析解と許容差は同リポジトリの
// data/sample/ga_freefield.ofd と tube_a03.ofd に記載された検証条件に従う。
#include "acoustics/io/WavReader.h"
#include "kernel/AcousticRunner.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>

#include <cmath>
#include <cstdio>
#include <vector>

using namespace ofd;

namespace {

bool checkResponse(const std::vector<double> &x, double fs, bool ga, QTextStream &out)
{
    if (ga) {
        // 距離 10 m の直接音。分数遅延を含むので振幅は到達前後 1 ms の和で測る。
        constexpr double arrival = 10.0 / 343.0;
        const double expected = 1.0 / (4.0 * std::acos(-1.0) * 10.0);
        double gain = 0;
        std::size_t peak = 0;
        for (std::size_t i = 0; i < x.size(); ++i) {
            if (std::abs(i / fs - arrival) < 0.001) gain += x[i];
            if (std::abs(x[i]) > std::abs(x[peak])) peak = i;
        }
        out << "GA arrival_s=" << peak / fs << " gain=" << gain << Qt::endl;
        return std::abs(peak / fs / arrival - 1) <= 0.01
            && std::abs(gain / expected - 1) <= 0.01;
    }

    // 管の左右端での反射率。格子分散の影響を避け、窓内エネルギー比から求める。
    const auto energy = [&](double begin, double end) {
        double sum = 0;
        for (std::size_t i = 0; i < x.size(); ++i)
            if (i / fs >= begin && i / fs < end) sum += x[i] * x[i];
        return sum;
    };
    const double incident = energy(0.002, 0.014);
    if (!(incident > 0)) return false;
    const double left = std::sqrt(energy(0.0155, 0.028) / incident);
    const double right = std::sqrt(energy(0.030, 0.042) / incident);
    const double expected = std::sqrt(1.0 - 0.3);
    out << "FDTD reflection_left=" << left << " reflection_right=" << right << Qt::endl;
    return std::abs(left / expected - 1) <= 0.03 && std::abs(right / expected - 1) <= 0.03;
}

bool run(const QDir &repo, const QDir &output, AcousticBackend backend, QTextStream &out)
{
    const bool ga = backend == AcousticBackend::ExternalGeometric;
    const QString name = ga ? "ga" : "fdtd";
    const QString sample = ga ? "ga_freefield.ofd" : "tube_a03.ofd";
    const QString solver = "ofdx_acoustic_" + name;
    const auto fail = [&](const QString &reason) {
        out << name << " FAIL: " << reason << Qt::endl;
        return false;
    };
    if (!output.mkdir(name)) return fail("cannot create fresh output directory");
    const QDir work(output.absoluteFilePath(name));
    for (const QString &file : {sample, sample + 'x'}) {
        const QString src = repo.absoluteFilePath("data/sample/" + file);
        if (!QFile::copy(src, work.filePath(file))) return fail("cannot copy " + src);
    }

    AcousticRunConfig cfg;
    cfg.backend = backend;
    cfg.workingDir = work.absolutePath();
    cfg.inputFile = sample;
    cfg.threads = 2;
    QString expected = repo.absoluteFilePath("bin/" + solver);
#ifdef Q_OS_WIN
    expected += ".exe";
#endif
    // PATH 上に同名の旧版があっても、今回ビルドした実行ファイルだけを使う。
    const QString resolved = AcousticRunner::resolveSolver(cfg);
    if (!QFileInfo(expected).isFile() || QFileInfo(resolved) != QFileInfo(expected))
        return fail("expected " + expected + ", found " + resolved);

    QEventLoop loop;
    bool started = false, finished = false, ok = false;
    int step = 0, total = 0;
    QString rir;
    AcousticRunner runner;
    QObject::connect(&runner, &AcousticRunner::started, [&] { started = true; });
    QObject::connect(&runner, &AcousticRunner::progress, [&](int current, int last) {
        step = current;
        total = last;
    });
    QObject::connect(&runner, &AcousticRunner::logLine, [&](const QString &line) {
        if (!line.startsWith("progress ")) out << line << Qt::endl;
    });
    QObject::connect(&runner, &AcousticRunner::rirReady, [&](const QString &path) { rir = path; });
    QObject::connect(&runner, &AcousticRunner::finished, [&](bool result) {
        ok = result;
        finished = true;
        loop.quit();
    });
    QTimer::singleShot(60000, &loop, &QEventLoop::quit);
    runner.start(cfg);
    if (!finished) loop.exec();
    if (!finished) {
        runner.stop();
        return fail("timeout after 60 s");
    }
    out << name << " progress=" << step << '/' << total << " rir=" << rir << Qt::endl;
    if (!started || !ok || total <= 0 || step != total || rir != work.filePath("rir.wav"))
        return fail("incomplete solver run");
    if (!runner.ignored().isEmpty()) return fail("ignored settings: " + runner.ignored().join(", "));
    if (!runner.warnings().isEmpty()) return fail("unexpected solver warnings");

    QJsonObject meta;
    for (const char *file : {"metadata.json", "metrics.json", "solver.log"}) {
        QFile f(work.filePath(file));
        if (!f.open(QIODevice::ReadOnly) || !f.size()) return fail("missing/empty " + f.fileName());
        if (!f.fileName().endsWith(".json")) continue;
        const auto object = QJsonDocument::fromJson(f.readAll()).object();
        if (object.isEmpty()) return fail("invalid " + f.fileName());
        if (f.fileName().endsWith("metadata.json")) meta = object;
    }
    if (meta.value("contract_version").toInt() != 1 || meta.value("solver").toString() != solver
        || meta.value("input_file").toString() != sample)
        return fail("unexpected solver, input or contract version");

    // Windows の日本語パスも扱えるよう、ファイルの読み込みは QFile に任せる。
    QFile wave(rir);
    if (!wave.open(QIODevice::ReadOnly)) return fail("cannot open " + rir);
    const QByteArray bytes = wave.readAll();
    const auto decoded = acoustics::readWavFromMemory(
        reinterpret_cast<const unsigned char *>(bytes.constData()), bytes.size());
    if (!decoded.success()) return fail("invalid WAV");
    const auto &w = decoded.value();
    if (w.channelCount() != 1 || !w.sampleCount() || !(w.sampleRateHz > 0)
        || w.sampleRateHz != meta.value("sample_rate").toDouble()
        || double(w.sampleCount()) != meta.value("steps").toDouble())
        return fail("WAV and metadata mismatch");
    for (double value : w.channels.front())
        if (!std::isfinite(value)) return fail("non-finite RIR sample");
    if (!checkResponse(w.channels.front(), w.sampleRateHz, ga, out))
        return fail("response outside tolerance");
    out << name << " PASS" << Qt::endl;
    return true;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTextStream out(stdout);
    const QStringList args = app.arguments();
    if (args.size() != 3 || args[1].isEmpty() || args[2].isEmpty()) {
        out << "usage: acoustics_check <OpenAcoustics root> <output directory>" << Qt::endl;
        return 2;
    }
    const QDir repo(args[1]), output(args[2]);
    if (!output.mkpath(".") || output.exists("ga") || output.exists("fdtd")) {
        out << "Need writable output directory without ga/ or fdtd/: "
            << output.absolutePath() << Qt::endl;
        return 2;
    }
    // 個人の設定に影響されず、本体と同じ探索を通す。
    QTemporaryDir settings;
    if (!settings.isValid()) return 2;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    for (auto scope : {QSettings::UserScope, QSettings::SystemScope})
        QSettings::setPath(QSettings::IniFormat, scope, settings.path());
    qunsetenv("OFDX_ACOUSTIC_SOLVER");
    qputenv("OPENFDTD_ACOUSTICS_HOME", repo.absoluteFilePath("bin").toLocal8Bit());
    const bool ga = run(repo, output, AcousticBackend::ExternalGeometric, out);
    const bool fdtd = run(repo, output, AcousticBackend::ExternalFDTD, out);
    return ga && fdtd ? 0 : 1;
}
