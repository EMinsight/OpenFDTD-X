// AcousticRunner.cpp
#include "AcousticRunner.h"
#include "ScratchDir.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSettings>
#include <QPointer>
#include <QStandardPaths>

using namespace ofd;

AcousticRunner::AcousticRunner(QObject *parent) : QObject(parent) {}
AcousticRunner::~AcousticRunner() { if (m_proc) m_proc->kill(); }

bool AcousticRunner::isRunning() const {
    return m_proc && m_proc->state() != QProcess::NotRunning;
}

// HOME / kernel/ / PATH 探索で使う既定バイナリ名。実ソルバーの正式名は
// 未確定 (ADR-0007 未決事項) のため暫定 — CI・開発では
// $OFDX_ACOUSTIC_SOLVER または cfg.executable の直接指定が優先される。
// バックエンド → 実行ファイル名の候補 (先頭が本命)。
// 幾何音響は OpenAcoustics の実装名が `ofdx_acoustic_ga`。旧称
// `ofdx_acoustic_geom` は該当バイナリが存在した実績が無いが、既にその名前で
// 配置している環境を壊さないよう候補として後ろに残す。
static QStringList solverBaseNames(AcousticBackend backend) {
    return (backend == AcousticBackend::ExternalGeometric)
               ? QStringList{ QStringLiteral("ofdx_acoustic_ga"),
                              QStringLiteral("ofdx_acoustic_geom") }
               : QStringList{ QStringLiteral("ofdx_acoustic_fdtd") };
}

// 外部音響ソルバーの既定パス (グローバル設定)。他カーネルの
// Runner::kernelDirSetting と同じ QSettings 領域に置く。
QString AcousticRunner::solverPathSetting()
{
    QSettings s(QSettings::defaultFormat(), QSettings::UserScope,
                QStringLiteral("OpenFDTD"), QStringLiteral("Kernels"));
    return s.value(QStringLiteral("OFDX_ACOUSTIC_SOLVER")).toString();
}

void AcousticRunner::setSolverPathSetting(const QString &path)
{
    QSettings s(QSettings::defaultFormat(), QSettings::UserScope,
                QStringLiteral("OpenFDTD"), QStringLiteral("Kernels"));
    if (path.isEmpty()) s.remove(QStringLiteral("OFDX_ACOUSTIC_SOLVER"));
    else                s.setValue(QStringLiteral("OFDX_ACOUSTIC_SOLVER"), path);
}

namespace {
// フォルダー (とその bin/) の中で、バックエンドの候補の名前を探す
QString solverIn(const QString &dir, const QStringList &bases)
{
    for (const QString &b : bases)
        for (const QString &sub : { QString(), QStringLiteral("bin/") }) {
            QString full = QDir(dir).absoluteFilePath(sub + b);
#ifdef Q_OS_WIN
            full += QLatin1String(".exe");
#endif
            if (QFileInfo(full).isFile()) return full;
        }
    return QString();
}

// 明示された場所。ファイルならそのもの、フォルダーなら中の、名前の合うソルバー
QString solverAt(const QString &path, const QStringList &bases)
{
    const QFileInfo fi(path);
    if (fi.isDir()) return solverIn(path, bases);
    return fi.exists() ? path : QString();
}
} // namespace

QString AcousticRunner::nearbySolverDir(const QString &from)
{
    // tools/update-and-build は、このリポジトリと並べて OpenAcoustics を置き、
    // バイナリを OpenAcoustics/bin に作る。GUI の実行ファイルは build/ の中
    // (macOS は .app の中) なので、上へたどる
    QDir dir(from.isEmpty() ? QCoreApplication::applicationDirPath() : from);
    for (int i = 0; i < 7; ++i) {
        const QString bin = QDir::cleanPath(dir.absoluteFilePath(QStringLiteral("OpenAcoustics/bin")));
        for (AcousticBackend b : { AcousticBackend::ExternalFDTD, AcousticBackend::ExternalGeometric })
            if (!solverIn(bin, solverBaseNames(b)).isEmpty()) return bin;
        if (!dir.cdUp()) break;
    }
    return QString();
}

QString AcousticRunner::resolveSolver(const AcousticRunConfig &cfg)
{
    // ⓪ 明示指定 (`.ofdx` solver.executable / UI 入力) は探索より優先。
    //    指定が実在しない場合は PATH 等へフォールバックしない (誤った
    //    バイナリを黙って使わないため)。
    if (!cfg.executable.isEmpty())
        return solverAt(cfg.executable, solverBaseNames(cfg.backend));

    // ①' GUI の「カーネルパスの設定」で指定した既定パス。
    //     他のカーネル (Runner: binaryDir → GUI 設定 → 環境変数 → PATH) と
    //     並びを揃える。既定は空なので、未設定なら従来の探索と完全に同じ。
    const QString uiSolver = solverPathSetting();
    if (!uiSolver.isEmpty())
        return solverAt(uiSolver, solverBaseNames(cfg.backend));

    // ① $OFDX_ACOUSTIC_SOLVER: 絶対パス直接指定 (CI/開発オーバーライド)
    const QString envSolver = qEnvironmentVariable("OFDX_ACOUSTIC_SOLVER");
    if (!envSolver.isEmpty())
        return solverAt(envSolver, solverBaseNames(cfg.backend));

    return resolveSolverByName(cfg.backend);
}

QString AcousticRunner::resolveSolverByName(AcousticBackend backend)
{
    // ② $OPENFDTD_ACOUSTICS_HOME 配下 → ③ アプリ実行ディレクトリ kernel/
    const QString dirs[] = {
        qEnvironmentVariable("OPENFDTD_ACOUSTICS_HOME"),
        QCoreApplication::applicationDirPath() + "/kernel",
        QCoreApplication::applicationDirPath(),
    };
    const QStringList bases = solverBaseNames(backend);
    for (const QString &b : bases) {
        QString base = b;
#ifdef Q_OS_WIN
        base += ".exe";
#endif
        for (const QString &d : dirs) {
            if (d.isEmpty()) continue;
            const QString full = QDir(d).absoluteFilePath(base);
            if (QFileInfo::exists(full)) return full;
        }
        // ④ PATH (実在確認込み)
        const QString onPath = QStandardPaths::findExecutable(base);
        if (!onPath.isEmpty()) return onPath;
    }
    return QString();
}

QString AcousticRunner::resolveSolverForHybrid(AcousticBackend backend)
{
    // ハイブリッド実行は 2 つのソルバーを続けて起動するので、バックエンドを
    // 区別しない上書き ($OFDX_ACOUSTIC_SOLVER / カーネルパス設定 /
    // solver.executable) をそのまま使うと**両方に同じバイナリ**を渡して
    // しまう。ファイル名がそのバックエンドの候補と一致するときだけ上書きを
    // 採用し、それ以外は名前による探索へ落とす。
    const QStringList bases = solverBaseNames(backend);
    const auto matches = [&bases](const QString &path) {
        if (path.isEmpty() || !QFileInfo::exists(path)) return false;
        const QString stem = QFileInfo(path).completeBaseName();
        for (const QString &b : bases)
            if (stem.compare(b, Qt::CaseInsensitive) == 0) return true;
        return false;
    };
    const QString overrides[] = { solverPathSetting(),
                                  qEnvironmentVariable("OFDX_ACOUSTIC_SOLVER") };
    for (const QString &o : overrides) {
        if (QFileInfo(o).isDir()) {
            const QString full = solverIn(o, bases);
            if (!full.isEmpty()) return full;
        } else if (matches(o)) return o;
    }
    // 名前が一致しない上書き (= もう一方のソルバーを指している) でも、
    // **その隣**は探す。カーネルパス設定も $OFDX_ACOUSTIC_SOLVER も 1 個
    // しか持てないので、「2 本を同じ場所に置いて片方を指定した」が最も
    // 自然な設定になるため (どちらを指定してももう一方が見つかる)。
    for (const QString &o : overrides) {
        if (o.isEmpty() || !QFileInfo(o).isFile()) continue;
        const QDir dir(QFileInfo(o).absolutePath());
        for (const QString &b : bases) {
            QString base = b;
#ifdef Q_OS_WIN
            base += ".exe";
#endif
            const QString full = dir.absoluteFilePath(base);
            if (QFileInfo::exists(full)) return full;
        }
    }
    return resolveSolverByName(backend);
}

QStringList AcousticRunner::ignoredSettings(const QJsonObject &acoustic,
                                            const QJsonObject &metadata,
                                            AcousticBackend backend)
{
    QStringList out;
    const auto need = [&out](bool wanted, bool applied, const char *key) {
        if (wanted && !applied) out << QLatin1String(key);
    };
    const auto on = [](const QJsonObject &o, const char *key) {
        return o.value(QLatin1String(key)).toBool(false);
    };
    const auto has = [&metadata](const char *key) {
        return metadata.contains(QLatin1String(key));
    };

    // ── 両ソルバーが読む設定 ──
    const bool multi = on(acoustic, "multi_source");
    need(multi, on(metadata, "multi_source"), "acs_multisrc");
    need(on(acoustic, "angle_dependent_absorption"),
         on(metadata, "angle_dependent_absorption"), "acs_angledep");

    bool driven = false, directed = false;
    const QJsonArray feeds = acoustic.value(QLatin1String("feeds")).toArray();
    for (int i = 0; i < (multi ? int(feeds.size()) : qMin(1, int(feeds.size()))); ++i) {
        const QJsonObject f = feeds.at(i).toObject();
        driven |= f.value(QLatin1String("gain")).toDouble(1.0) != 1.0
               || f.value(QLatin1String("delay_s")).toDouble(0.0) != 0.0;
        const QJsonValue d = f.value(QLatin1String("directivity"));
        directed |= !d.isUndefined() && !d.isNull()
                 && d.toString() != QLatin1String("omni") && d.toDouble(0.0) != 1.0;
    }
    const QJsonObject src =
        metadata.value(QLatin1String("sources")).toArray().at(0).toObject();
    need(driven, src.contains(QLatin1String("gain"))
                     && src.contains(QLatin1String("delay_s")), "acs_ign_feeds");
    need(directed, src.contains(QLatin1String("directivity"))
                       || src.contains(QLatin1String("directivity_a")), "acs_feeds_col_dir");

    const bool ga = backend == AcousticBackend::ExternalGeometric;
    need(!acoustic.value(QLatin1String("obstacles")).toArray().isEmpty(),
         ga ? has("obstacle_materials")
            : metadata.value(QLatin1String("geometry_voxels")).toArray().at(0)
                  .toObject().contains(QLatin1String("boundary_alpha")),
         "acs_ign_obstacles");
    const QJsonObject room = acoustic.value(QLatin1String("room")).toObject();
    const bool mesh = room.value(QLatin1String("mesh")).isObject();
    need(!mesh && !room.value(QLatin1String("fill")).toArray().isEmpty(),
         has("room_fill"), "acs_ign_fill");

    if (!ga) {
        need(on(acoustic, "frequency_dependent_impedance"),
             on(metadata, "frequency_dependent_impedance"), "acs_fdimp");
        return out;
    }

    // ── 幾何音響だけの設定 ──
    const QJsonObject g = acoustic.value(QLatin1String("ga")).toObject();
    if (!on(g, "diffraction")) return out;
    if (!on(metadata, "diffraction")) return out << QStringLiteral("acs_ga_diffr");
    const int order = g.value(QLatin1String("diffraction_order")).toInt(1);
    need(order > 1, metadata.value(QLatin1String("diffraction_order")).toInt(0) == order,
         "acs_ga_difforder");
    need(order >= 2 && on(g, "diffraction_between_obstacles"),
         on(metadata, "diffraction_between_obstacles"), "acs_ga_diffrgap");
    const QJsonValue refl = g.value(QLatin1String("diffraction_reflections"));
    need(order >= 3 && refl.isDouble(),
         metadata.value(QLatin1String("diffraction_reflections")).toInt(-1) == refl.toInt(),
         "acs_ga_diffrefl");
    // 値は回折した稜線の数 (0 もありうる) なので、キーがあるかだけを見る
    need(mesh && on(g, "diffraction_room_edges"), has("diffraction_room_edges"),
         "acs_ga_diffrroom");
    need(on(g, "diffraction_absorption"), on(metadata, "diffraction_absorption"),
         "acs_ga_diffrabs");
    return out;
}

void AcousticRunner::finish(bool ok)
{
    // 受け手が結果を読み終えるまで占有を続ける。受け手が次の計算を始めていれば残す
    const QPointer<AcousticRunner> self(this);
    emit finished(ok);
    if (self && !isRunning()) m_dirLock.release();
}

void AcousticRunner::fail(const QString &reason)
{
    emit logLine("error: " + reason);
    finish(false);
}

void AcousticRunner::start(const AcousticRunConfig &cfg)
{
    if (isRunning()) return;
    m_cfg = cfg;
    m_roomMeshIgnored = false;

    // 外部プロセスを起動する backend は ExternalFDTD / ExternalGeometric のみ
    if (m_cfg.backend != AcousticBackend::ExternalFDTD &&
        m_cfg.backend != AcousticBackend::ExternalGeometric) {
        fail(QStringLiteral("backend does not launch an external solver "
                            "(only ExternalFDTD / ExternalGeometric do)"));
        return;
    }

    if (m_cfg.workingDir.isEmpty()) {
        m_cfg.workingDir = scratchDir(QStringLiteral("openfdtd-x-acoustics"));
    }
    QDir().mkpath(m_cfg.workingDir);
    if (!m_dirLock.held() && !m_dirLock.acquire(m_cfg.workingDir)) {
        fail(QStringLiteral("another calculation is using %1 — not started")
                 .arg(m_dirLock.busyDir()));
        return;
    }

    m_warnings.clear();
    m_ignored.clear();
    const QString solver = resolveSolver(m_cfg);
    if (solver.isEmpty()) {
        fail(QStringLiteral("acoustic solver not found (searched: explicit "
                            "executable, $OFDX_ACOUSTIC_SOLVER, "
                            "$OPENFDTD_ACOUSTICS_HOME, app dir kernel/, "
                            "PATH)"));
        return;
    }

    QString program;
    QStringList args;
    if (m_cfg.processes > 1) {
        program = "mpiexec";
        args << "-n" << QString::number(m_cfg.processes) << solver;
    } else {
        program = solver;
    }
    args << QDir(m_cfg.workingDir).absolutePath();
    if (!m_cfg.inputFile.isEmpty()) args << m_cfg.inputFile;

    m_proc = new QProcess(this);
    m_proc->setWorkingDirectory(m_cfg.workingDir);
    m_proc->setProcessChannelMode(QProcess::MergedChannels);

    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("OMP_NUM_THREADS", QString::number(m_cfg.threads));
    m_proc->setProcessEnvironment(env);

    connect(m_proc, &QProcess::readyRead, this, &AcousticRunner::onReadyRead);
    connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &AcousticRunner::onFinished);
    connect(m_proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
        emit logLine("error: " + m_proc->errorString()
                     + " (" + m_proc->program() + ")");
        // FailedToStart では QProcess::finished が来ないため自前で閉じる
        if (m_proc->state() == QProcess::NotRunning) {
            m_proc->deleteLater();
            m_proc = nullptr;
            finish(false);
        }
    });

    emit logLine(QStringLiteral("$ cd %1").arg(m_cfg.workingDir));
    emit logLine(QStringLiteral("$ %1 %2").arg(program, args.join(' ')));
    m_proc->start(program, args);
    emit started();
}

void AcousticRunner::stop()
{
    if (!isRunning()) return;
    m_proc->terminate();
    if (!m_proc->waitForFinished(2000))
        m_proc->kill();
}

void AcousticRunner::onReadyRead()
{
    if (!m_proc) return;
    // 進捗行: "progress <step>/<total>" (ADR-0007 — モックが参照実装)
    static const QRegularExpression progressRe(
        "^progress\\s+(\\d+)\\s*/\\s*(\\d+)$");
    while (m_proc->canReadLine()) {
        const QString line = QString::fromUtf8(m_proc->readLine())
                                 .remove('\r').trimmed();
        if (line.isEmpty()) continue;
        emit logLine(line);
        const auto m = progressRe.match(line);
        if (m.hasMatch())
            emit progress(m.captured(1).toInt(),
                          qMax(1, m.captured(2).toInt()));
    }
}

void AcousticRunner::onFinished(int exitCode, QProcess::ExitStatus status)
{
    const bool ok = (status == QProcess::NormalExit && exitCode == 0);
    m_proc->deleteLater();
    m_proc = nullptr;

    if (!ok) {
        emit logLine(QStringLiteral("=== failed (exit %1) ===").arg(exitCode));
        finish(false);
        return;
    }

    // 出力契約の検証 (ADR-0007 Decision 4)。違反時は部分出力を採用しない。
    const QDir wd(m_cfg.workingDir);
    const QString rirName = m_cfg.outputRirFile.isEmpty()
        ? QStringLiteral("rir.wav") : m_cfg.outputRirFile;
    const QString rirPath = wd.absoluteFilePath(rirName);
    if (!QFileInfo::exists(rirPath)) {
        fail(QStringLiteral("contract violation: solver exited 0 but %1 "
                            "was not produced in %2")
                 .arg(rirName, m_cfg.workingDir));
        return;
    }
    const QString metaPath = wd.absoluteFilePath(QStringLiteral("metadata.json"));
    if (!QFileInfo::exists(metaPath)) {
        fail(QStringLiteral("contract violation: metadata.json was not "
                            "produced in %1").arg(m_cfg.workingDir));
        return;
    }
    const auto readObject = [](const QString &path) {
        QFile f(path);
        return f.open(QIODevice::ReadOnly)
                   ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
    };
    const QJsonObject meta = readObject(metaPath);
    if (m_cfg.roomMesh) {
        m_roomMeshIgnored = !meta.value(QStringLiteral("room_mesh")).isObject();
        if (m_roomMeshIgnored) {
            fail(QStringLiteral("the solver ignored the mesh room (no room_mesh in "
                                "metadata.json) and computed the box around it — "
                                "the result is not used"));
            return;
        }
    }

    // 計算中に画面の設定が変わりうるので、実際に渡したファイル (hall.ofd の隣の
    // hall.ofdx) と比べる
    if (!m_cfg.inputFile.isEmpty())
        m_ignored = ignoredSettings(
            readObject(wd.absoluteFilePath(m_cfg.inputFile + QLatin1Char('x')))
                .value(QStringLiteral("acoustic")).toObject(),
            meta, m_cfg.backend);

    // ソルバーは入力の読み替えや対象外の事項を solver.log にだけ書く (標準出力には
    // 出ない)。無音の結果なども含むので、画面のログへ写す
    QFile log(wd.absoluteFilePath(QStringLiteral("solver.log")));
    if (log.open(QIODevice::ReadOnly)) {
        static const QRegularExpression warnRe(
            QStringLiteral("^(\\w+: )?warning:"));
        const QStringList lines =
            QString::fromUtf8(log.readAll()).split(QLatin1Char('\n'));
        for (const QString &raw : lines) {
            const QString line = raw.trimmed();
            if (!warnRe.match(line).hasMatch()) continue;
            m_warnings << line;
            emit logLine(line);
        }
    }

    emit rirReady(rirPath);
    emit logLine(QStringLiteral("=== normal end ==="));
    finish(true);
}
