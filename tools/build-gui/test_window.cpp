// test_window.cpp — 一括ビルド画面の操作試験。実リポジトリの実行は --live 指定時のみ。
#include "BuildWindow.h"
#include "I18n.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QLabel>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QStandardPaths>
#include <QStyleFactory>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <cstdio>

namespace {
int error(const QString &reason)
{
    std::fprintf(stderr, "FAIL: %s\n", qUtf8Printable(reason));
    return 1;
}

// --live の既定構成では統合試験まで実行する。構成数は CUDA / MPI の検出結果に依存する。
int verifyLive(BuildWindow &window, const QStringList &rows, int code, bool canceled)
{
    auto *table = window.findChild<QTableWidget *>("results");
    auto *state = window.findChild<QLabel *>("state");
    auto *detail = window.findChild<QLabel *>("detail");
    auto *run = window.findChild<QPushButton *>("run");
    if (!table || !state || !detail || !run || !run->isEnabled())
        return error("missing controls or run still locked");
    if (table->rowCount() != rows.size() || (!canceled && !rows.isEmpty() && !table->isVisible()))
        return error("result table missing rows or not visible");

    int ok = 0, ng = 0, skip = 0;
    QStringList required{"gui", "gui/selftest", "gui/ctest", "integration/logs"};
    for (int row = 0; row < table->rowCount(); ++row) {
        QStringList cells;
        for (int col = 0; col < 3; ++col) {
            const auto *item = table->item(row, col);
            if (!item) return error(QString("missing cell %1,%2").arg(row).arg(col));
            cells << item->text();
        }
        if (cells.join(' ').simplified() != rows[row])
            return error("display differs from log: " + rows[row]);
        if (cells[0] == "OK") {
            ++ok;
            required.removeAll(cells[1]);
        } else if (cells[0] == "NG") ++ng;
        else if (cells[0] == "SKIP") ++skip;
        else return error("unknown status: " + cells[0]);
    }
    const auto summary = ofd::I18n::tr("build_summary").arg(code).arg(ok).arg(ng).arg(skip);
    if (detail->text() != summary) return error("wrong summary: " + detail->text());
    const char *key = canceled ? "build_canceled" : (code || ng || !ok) ? "build_failed"
                            : required.contains("integration/logs") ? "build_unverified"
                            : skip ? "build_skipped" : "build_pass";
    if (state->text() != ofd::I18n::tr(key)) return error("wrong state: " + state->text());
    std::printf("LIVE %s: %s\n", qUtf8Printable(state->text()), qUtf8Printable(summary));
    if (canceled || code) return canceled ? 1 : code;
    if (ng || !required.isEmpty()) return error("failed or incomplete integration results");
    return 0;
}

int capture(BuildWindow &window, const QDir &out, bool live)
{
    if (!out.mkpath(".")) return error("cannot create " + out.absolutePath());
    if (!live)
        return window.grab().save(out.filePath("preview.png")) ? 0 : error("preview.png");

    auto *run = window.findChild<QPushButton *>("run");
    auto *process = window.findChild<BuildProcess *>();
    if (!run || !process || !run->isEnabled()) return error("run button or process unavailable");
    QFile log(out.filePath("run.log"));
    if (!log.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return error(log.errorString());
    QEventLoop loop;
    bool finished = false, saved = true, canceled = false, inResults = false;
    QStringList rows;
    int result = 1;
    QObject::connect(process, &BuildProcess::line, &loop, [&](const QString &line) {
        const QByteArray bytes = line.toUtf8() + '\n';
        if (log.write(bytes) != bytes.size() || !log.flush()) saved = false;
        // 画面側の BuildLog とは独立に一覧を取り出し、順序や同名の行も照合する。
        const auto text = line.simplified();
        if (text == "== 結果") inResults = true;
        else if (inResults && (text.startsWith("OK ") || text.startsWith("NG ") || text.startsWith("SKIP ")))
            rows << text;
    });
    QObject::connect(process, &BuildProcess::done, &loop, [&](int code, bool stopped) {
        result = code;
        canceled = stopped;
        finished = true;
        loop.quit();
    });
    run->click();
    if (!window.grab().save(out.filePath("start.png"))) saved = false;
    if (!finished && !process->running()) return error("build did not start");
    if (!finished) loop.exec();
    QApplication::processEvents();
    if (!window.grab().save(out.filePath("finish.png"))) saved = false;
    if (!saved) return error("failed to save log or screenshots");
    return verifyLive(window, rows, result, canceled);
}

// 日本語の 1 文字目の途中でパイプを分割。結果の最終行は改行せずに終了させる。
const char stub[] = R"PS(
param([switch] $Clone, [switch] $Batch, [switch] $NoPull, [switch] $SkipTests,
      [switch] $Strict, [string] $Configs, [int] $Jobs)
$ErrorActionPreference = 'Stop'
[Console]::WriteLine('STUB_STARTED')
[Console]::Out.Flush()
$mode = Get-Content -LiteralPath "$PSScriptRoot\mode.txt" -Raw
if (!$Clone -or !$Batch -or $SkipTests.IsPresent -eq ($mode -in 'pass','partial') -or $Configs -ne 'cpu' -or $Jobs -ne 1 -or
    $NoPull.IsPresent -ne ($mode -ne 'fail') -or $Strict.IsPresent -ne ($mode -eq 'fail')) {
    throw 'unexpected build options'
}
$bytes = [Text.Encoding]::UTF8.GetBytes("分割した日本語の出力`r`n")
$pipe = [Console]::OpenStandardOutput()
$pipe.Write($bytes, 0, 1)
$pipe.Flush()
Start-Sleep -Milliseconds 100
$pipe.Write($bytes, 1, $bytes.Length - 1)
$pipe.Flush()
[Console]::WriteLine('== ビルド')
[Console]::WriteLine('  [gui] configure')
if ($mode -eq 'cancel') {
    [Console]::WriteLine('READY')
    Start-Sleep -Seconds 30
    exit 42
}
[Console]::WriteLine('== 結果')
if ($mode -eq 'fail') {
    [Console]::Write('  NG   gui    configure')
    exit 7
}
if ($mode -eq 'pass') { [Console]::WriteLine('  OK   integration/logs  verified') }
if ($mode -eq 'ok') { [Console]::WriteLine('  SKIP OpenFDTD/pull  未コミット') }
[Console]::Write('  OK   gui    完了')
exit 0
)PS";

int exercise(BuildWindow &window, const QDir &repo)
{
    auto *process = window.findChild<BuildProcess *>();
    auto *run = window.findChild<QPushButton *>("run");
    auto *pull = window.findChild<QCheckBox *>("pull");
    auto *tests = window.findChild<QCheckBox *>("tests");
    auto *strict = window.findChild<QCheckBox *>("strict");
    auto *config = window.findChild<QComboBox *>("config");
    auto *jobs = window.findChild<QSpinBox *>("jobs");
    auto *state = window.findChild<QLabel *>("state");
    auto *results = window.findChild<QTableWidget *>("results");
    auto *output = window.findChild<QPlainTextEdit *>("output");
    if (!process || !run || !pull || !tests || !strict || !config || !jobs ||
        !state || !results || !output) return error("missing controls");
    config->setCurrentIndex(1);
    jobs->setValue(1);
    for (const QByteArray &mode : {QByteArray("ok"), QByteArray("fail"), QByteArray("cancel"),
                                  QByteArray("pass"), QByteArray("partial")}) {
        tests->setChecked(mode == "pass" || mode == "partial");
        pull->setChecked(mode == "fail");
        strict->setChecked(mode == "fail");
        QFile choice(repo.filePath("tools/mode.txt"));
        if (!choice.open(QIODevice::WriteOnly) || choice.write(mode) != mode.size())
            return error("cannot set test mode");
        choice.close();
        QEventLoop loop;
        QElapsedTimer elapsed;
        QTimer deadline;
        deadline.setSingleShot(true);
        deadline.setTimerType(Qt::PreciseTimer);
        qint64 startupMs = -1;
        QString timeout;
        bool finished = false, canceled = false;
        int result = -1;
        QObject::connect(process, &BuildProcess::done, &loop, [&](int code, bool stopped) {
            deadline.stop();
            result = code;
            canceled = stopped;
            finished = true;
            loop.quit();
        });
        QObject::connect(process, &BuildProcess::line, &loop, [&](const QString &line) {
            // プロセス作成直後は PowerShell の初期化中。模擬スクリプトの開始で一度だけ切り替える。
            if (line == "STUB_STARTED" && startupMs < 0 && timeout.isEmpty()) {
                startupMs = elapsed.elapsed();
                deadline.start(15000);
            }
            if (mode == "cancel" && line == "READY")
                QTimer::singleShot(0, process, &BuildProcess::cancel);
        });
        QObject::connect(&deadline, &QTimer::timeout, &loop, [&] {
            const bool starting = startupMs < 0;
            timeout = QString("%1: timeout during %2 after %3 ms")
                .arg(QString::fromLatin1(mode), starting ? "PowerShell startup" : "stub execution")
                .arg(elapsed.elapsed() - (starting ? 0 : startupMs));
            // 中止が正常に完了してもタイムアウト自体は失敗として報告する。
            QTimer::singleShot(5000, &loop, &QEventLoop::quit);
            process->cancel();
        });
        elapsed.start();
        deadline.start(60000);
        run->click();
        const QString runningState = state->text();
        if (!finished && (run->isEnabled() || !process->running())) return error("run not locked");
        if (!finished) loop.exec();
        const auto text = output->toPlainText();
        if (!timeout.isEmpty()) return error(timeout + "\n" + text.right(1000));
        if (startupMs < 0) return error("missing STUB_STARTED: " + text.right(1000));
        if (!finished || process->running() || !run->isEnabled() || state->text() == runningState)
            return error("window did not return to idle");
        if (!text.contains("分割した日本語の出力") || text.contains(QChar::ReplacementCharacter))
            return error("unexpected output: " + text);
        if (canceled != (mode == "cancel") || results->rowCount() != (canceled ? 0 : (mode == "ok" || mode == "pass") ? 2 : 1))
            return error("unexpected cancellation or row count: " + text);
        const char *key = canceled ? "build_canceled" : mode == "ok" ? "build_skipped"
            : mode == "pass" ? "build_pass" : mode == "partial" ? "build_unverified" : "build_failed";
        if (state->text() != ofd::I18n::tr(key)) return error("wrong state: " + state->text());
        if (!canceled && (result != (mode == "fail" ? 7 : 0) ||
            results->findItems(mode == "fail" ? "configure" : "完了", Qt::MatchExactly).isEmpty()))
            return error("wrong exit code or missing final row: " + text);
        std::printf("PASS %s: %s (startup %lld ms, execution %lld ms)\n", mode.constData(),
                    qUtf8Printable(state->text()), startupMs, elapsed.elapsed() - startupMs);
        std::fflush(stdout);
    }
    return 0;
}
} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setStyle(QStyleFactory::create("Fusion"));
    ofd::I18n::instance().setLanguage("ja");
    ofd::I18n::instance().installQtTranslation();
    const QStringList args = app.arguments();
    if (args.size() == 4 && (args[1] == "--preview" || args[1] == "--live")) {
        if (args[2].isEmpty() || args[3].isEmpty()) return error("empty path");
        BuildWindow window(QDir(args[2]).absolutePath());
        window.setAttribute(Qt::WA_DontShowOnScreen);
        window.show();
        app.processEvents();
        return capture(window, QDir(args[3]), args[1] == "--live");
    }
    if (args.size() != 1) return error("usage: test_window [--preview|--live <repo> <outdir>]");
    QStandardPaths::setTestModeEnabled(true);
    QTemporaryDir temp(QDir::tempPath() + "/build gui 日本語 XXXXXX");
    if (!temp.isValid()) return error(temp.errorString());
    const QDir repo(temp.path());
    if (!repo.mkdir("tools")) return error("cannot create tools folder");
    QFile script(repo.filePath("tools/update-and-build.windows.ps1"));
    const QByteArray bytes = QByteArray::fromHex("efbbbf") + stub;
    if (!script.open(QIODevice::WriteOnly) || script.write(bytes) != bytes.size())
        return error("cannot write stub");
    script.close();
    BuildWindow window(repo.absolutePath());
    window.show();
    app.processEvents();
    return exercise(window, repo);
}
