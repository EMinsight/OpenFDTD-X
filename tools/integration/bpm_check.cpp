// bpm_check.cpp — GUI の入出力と OpenBPM の実カーネルで ONN の透過率を検証する。
#include "core/Project.h"
#include "io/ActivationCurve.h"
#include "io/H5Reader.h"
#include "kernel/Runner.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTimer>
#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace ofd;

namespace {
int fail(const QString &message)
{
    std::fprintf(stderr, "FAIL: %s\n", qUtf8Printable(message));
    return 1;
}

int checkResults(const QDir &dir, double beta, double aeff)
{
    // onn_activation.ofd のガウシアン入射界と伝搬長。実効面積は実行ログとも照合する。
    constexpr double waist = 4.7e-6;
    constexpr double area = 3.141592653589793 * waist * waist;
    constexpr double length = 200e-6;
    if (!std::isfinite(aeff) || std::abs(aeff / area - 1) > 0.001)
        return fail(QString("missing or unexpected A_eff: %1").arg(aeff));

    QString err;
    QVector<ActivationPoint> pts;
    if (!ActivationCurve::load(dir.filePath("activation_curve.csv"), pts, &err))
        return fail("activation_curve.csv: " + err);
    if (pts.size() != 8)
        return fail(QString("expected 8 sweep points, got %1").arg(pts.size()));

    double previous = 1.0, worst = 0.0;
    for (int i = 0; i < pts.size(); ++i) {
        const auto &v = pts[i];
        const double pin = 2.0 * std::pow(100.0, i / 7.0);
        if (!std::isfinite(v.pin) || std::abs(v.pin / pin - 1) > 1e-5 ||
            !std::isfinite(v.pout) || v.pout <= 0 || v.pout > v.pin ||
            !std::isfinite(v.T) || v.T <= 0 || v.T > previous ||
            std::abs(v.pout / v.pin - v.T) > 1e-5)
            return fail(QString("invalid sweep point %1: Pin=%2 Pout=%3 T=%4")
                        .arg(i + 1).arg(v.pin).arg(v.pout).arg(v.T));

        const double exact = ActivationCurve::analyticTransmission(v.pin, beta, aeff, length);
        if (!std::isfinite(exact) || exact <= 0)
            return fail("invalid analytic transmission");
        const double delta = std::abs(v.T / exact - 1);
        std::printf("Pin %.8g T %.8g analytic %.8g rel %.6g%%\n",
                    v.pin, v.T, exact, 100 * delta);
        worst = std::max(worst, delta);
        previous = v.T;
    }
    if (worst > 0.07)
        return fail(QString("TPA relative error %1% exceeds 7%").arg(100 * worst));

    QVector<double> data;
    int rows = 0, cols = 0;
    if (!H5Reader::read2D(dir.filePath("time_series_data.h5"), "/field/Ixz",
                          data, rows, cols, &err))
        return fail("time_series_data.h5 /field/Ixz: " + err);
    if (rows != 200 || cols != 90 || data.size() != 18000)
        return fail(QString("expected Ixz 200 x 90, got %1 x %2").arg(rows).arg(cols));
    double peak = 0.0;
    for (double d : data) {
        if (!std::isfinite(d) || d < 0) return fail("invalid Ixz intensity");
        peak = std::max(peak, d);
    }
    if (peak == 0) return fail("empty Ixz field");
    std::printf("PASS Aeff=%.8g worst=%.6g%% Ixz=%dx%d peak=%.8g\n",
                aeff, 100 * worst, rows, cols, peak);
    return 0;
}
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments();
    if ((args.size() != 3 && args.size() != 4) || args[1].isEmpty() ||
        (args[2] != "cpu" && args[2] != "gpu")) {
        std::fprintf(stderr, "Usage: bpm_check <OpenBPM-root> <cpu|gpu> [output-parent]\n");
        return 2;
    }
    if (!H5Reader::available()) return fail("configure the GUI with -DUSE_HDF5=ON");

    const QDir repo(args[1]);
    RunConfig cfg;
    cfg.binaryDir = repo.absoluteFilePath("bin");
    cfg.kernel = Kernel::BPM;
    cfg.mode = RunMode::Solver;
    cfg.threads = 2;
    cfg.engine = args[2] == "gpu" ? Engine::GPU : Engine::CPU;
    // 設定や PATH にある別のバイナリで成功扱いにしない。
    QString name = cfg.engine == Engine::GPU ? "obpm_cuda" : "obpm";
#ifdef Q_OS_WIN
    name += ".exe";
#endif
    const QFileInfo exe(QDir(cfg.binaryDir), name);
    if (!exe.isFile() || !exe.isExecutable() || exe != QFileInfo(Runner::solverBinary(cfg)))
        return fail("expected solver: " + exe.absoluteFilePath());

    // 実行ごとに専用フォルダーを作り、サンプル本体や前回の結果を上書きしない。
    const QDir parent(args.value(3, QDir::currentPath()));
    if (!QDir().mkpath(parent.absolutePath()))
        return fail("cannot create output parent: " + parent.absolutePath());
    QTemporaryDir output(parent.absoluteFilePath(args[2] + "-XXXXXX"));
    if (!output.isValid()) return fail(output.errorString());
    output.setAutoRemove(false);
    const QDir dir(output.path());
    cfg.workingDir = dir.absolutePath();
    std::printf("OUTPUT=%s\n", qUtf8Printable(cfg.workingDir));
    std::fflush(stdout);

    // 外部の同名サイドカーを読み込まず、GUI が生成した .ofd と .ofdx だけを検査する。
    QFile sample(repo.absoluteFilePath("data/sample/onn_activation.ofd"));
    if (!dir.mkdir("input")) return fail("cannot create input folder");
    const QString input = dir.filePath("input/onn_activation.ofd");
    if (!sample.copy(input)) return fail(sample.fileName() + ": " + sample.errorString());
    QString err;
    Project p;
    if (!p.load(input, &err)) return fail("project load: " + err);
    const auto &opt = p.optical();
    if (!Runner::producesActivationCurve(p, cfg) || !opt.tpaEnabled ||
        opt.tpaMaterialId != 3 || opt.tpaBeta_cmGW != 424 || opt.psPoints != 8 ||
        !opt.psLog || opt.psPmin_W != 2 || opt.psPmax_W != 200)
        return fail("unexpected ONN activation sample settings");
    const QString reason = Runner::engineUnsupportedReason(p, cfg.engine);
    if (!reason.isEmpty()) return fail(reason);

    bool finished = false, ok = false, timedOut = false;
    double aeff = 0;
    Runner runner;
    QObject::connect(&runner, &Runner::logLine, [&](const QString &line) {
        if (!line.startsWith("step iz :")) std::printf("%s\n", qUtf8Printable(line));
        const double a = ActivationCurve::aeffFromLogLine(line);
        if (a > 0) aeff = a;
    });
    QObject::connect(&runner, &Runner::finished, [&](bool result) {
        finished = true;
        ok = result;
        app.quit();
    });
    QTimer::singleShot(120000, &runner, [&]() {
        timedOut = true;
        runner.stop();
        app.quit();
    });
    runner.start(&p, cfg);
    if (!finished) app.exec();
    if (timedOut) return fail("OpenBPM timed out after 120 s");
    if (!finished || !ok) return fail("OpenBPM execution failed");
    if (QFileInfo(dir.filePath("onn_activation.ofd")).size() <= 0 ||
        QFileInfo(dir.filePath("onn_activation.ofdx")).size() <= 0)
        return fail("missing GUI-generated .ofd or .ofdx");
    return checkResults(dir, opt.tpaBeta_cmGW, aeff);
}
