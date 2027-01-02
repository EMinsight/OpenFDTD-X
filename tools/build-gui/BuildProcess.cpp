// BuildProcess.cpp — Windows 一括ビルドとその子プロセスをまとめて管理する
#include "BuildProcess.h"
#include "I18n.h"

#include <QDir>
#include <QFileInfo>
#include <QProcessEnvironment>
#include <QRegularExpression>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

using ofd::I18n;

namespace {
const bool registered = [] {
    I18n::reg("buildproc_missing", "ビルドスクリプトが見つかりません: %1", "Build script not found: %1");
    I18n::reg("buildproc_job", "ビルド用ジョブを作成できません (Windows エラー %1)",
              "Cannot create the build job (Windows error %1)");
    I18n::reg("buildproc_windows", "Windows 専用のビルドです。", "This build requires Windows.");
    return true;
}();
} // namespace

struct BuildProcess::Job
{
#ifdef Q_OS_WIN
    HANDLE handle = nullptr;
    STARTUPINFOEXW startup{};
    QByteArray storage;

    ~Job()
    {
        if (startup.lpAttributeList) DeleteProcThreadAttributeList(startup.lpAttributeList);
        if (handle) CloseHandle(handle);
    }

    bool prepare()
    {
        handle = CreateJobObjectW(nullptr, nullptr);
        if (!handle) return false;
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!SetInformationJobObject(handle, JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
            return false;

        // started 後に登録すると、それまでに派生したプロセスが中止対象から漏れる。
        SIZE_T bytes = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
        if (!bytes) return false;
        storage.resize(qsizetype(bytes));
        auto *list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
        if (!InitializeProcThreadAttributeList(list, 1, 0, &bytes)) return false;
        startup.lpAttributeList = list;
        return UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST,
                                         &handle, sizeof(handle), nullptr, nullptr);
    }
#endif
};

BuildProcess::BuildProcess(QObject *parent) : QObject(parent)
{
    m_process.setProcessChannelMode(QProcess::MergedChannels);
    m_process.setStandardInputFile(QProcess::nullDevice());
    connect(&m_process, &QProcess::readyReadStandardOutput, this, [this] { readOutput(false); });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (!m_canceled) emit line(m_process.errorString());
        if (error == QProcess::FailedToStart) finish(-1);
    });
    connect(&m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        finish(status == QProcess::NormalExit ? code : -1);
    });
#ifdef Q_OS_WIN
    m_process.setCreateProcessArgumentsModifier([this](QProcess::CreateProcessArguments *args) {
        // chcp と日本語版 MSVC のため、パイプを保ったまま非表示のコンソールを作る。
        auto &si = m_job->startup.StartupInfo;
        si = *args->startupInfo;
        si.cb = sizeof(STARTUPINFOEXW);
        si.dwFlags |= STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        args->startupInfo = &si;
        args->flags &= ~CREATE_NO_WINDOW;
        args->flags |= CREATE_NEW_CONSOLE | EXTENDED_STARTUPINFO_PRESENT;
    });
#endif
}

BuildProcess::~BuildProcess()
{
    disconnect(&m_process, nullptr, this, nullptr);
    cancel();
}

bool BuildProcess::running() const { return m_active; }

void BuildProcess::start(const QString &repo, const QStringList &options)
{
    if (running()) return;
    m_active = true;
    m_canceled = false;
#ifdef Q_OS_WIN
    const QDir dir(repo);
    const QString script = dir.absoluteFilePath("tools/update-and-build.windows.ps1");
    if (repo.isEmpty() || !QFileInfo(script).isFile()) {
        emit line(I18n::tr("buildproc_missing").arg(script));
        finish(-1);
        return;
    }

    // ps1 冒頭の環境検出から UTF-8 にする。パスや値を PowerShell の式に埋め込まない。
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("OFDX_BUILD_SCRIPT", QDir::toNativeSeparators(script));
    QString command = "[Console]::OutputEncoding = [Text.UTF8Encoding]::new($false); "
                      "& $env:OFDX_BUILD_SCRIPT -Clone -Batch";
    static const QRegularExpression parameter(R"(\A-[A-Za-z]+\z)");
    for (qsizetype i = 0; i < options.size(); ++i) {
        if (parameter.match(options[i]).hasMatch()) {
            command += ' ' + options[i];
        } else {
            const QString key = QStringLiteral("OFDX_BUILD_ARG_%1").arg(i);
            env.insert(key, options[i]);
            command += " $env:" + key;
        }
    }
    command += "; if ($null -eq $LASTEXITCODE) { exit 1 }; exit $LASTEXITCODE";
    m_job = std::make_unique<Job>();
    if (!m_job->prepare()) {
        const DWORD error = GetLastError();
        emit line(I18n::tr("buildproc_job").arg(error));
        finish(-1);
        return;
    }
    m_process.setProcessEnvironment(env);
    m_process.setWorkingDirectory(dir.absolutePath());
    const QString powershell = QDir(env.value("SystemRoot")).filePath(
        "System32/WindowsPowerShell/v1.0/powershell.exe");
    m_process.start(powershell, {"-NoLogo", "-NoProfile", "-NonInteractive", "-ExecutionPolicy",
                                 "Bypass", "-OutputFormat", "Text", "-Command", command});
#else
    Q_UNUSED(repo)
    Q_UNUSED(options)
    emit line(I18n::tr("buildproc_windows"));
    finish(-1);
#endif
}

void BuildProcess::cancel()
{
    if (!running() || m_canceled) return;
    m_canceled = true;
    // 最後のハンドルを閉じると、このビルドのプロセスツリーだけが終了する。
    m_job.reset();
}

void BuildProcess::readOutput(bool flush)
{
    // UTF-8 の途中で届く場合があるため、改行までバイト列のまま保持する。
    if (m_process.isOpen()) m_pending += m_process.readAllStandardOutput();
    qsizetype begin = 0;
    for (qsizetype i = 0; i < m_pending.size(); ++i) {
        if (m_pending[i] != '\n') continue;
        const bool cr = i > begin && m_pending[i - 1] == '\r';
        emit line(QString::fromUtf8(m_pending.constData() + begin, i - begin - int(cr)));
        begin = i + 1;
    }
    m_pending.remove(0, begin);
    if (flush && !m_pending.isEmpty()) {
        emit line(QString::fromUtf8(m_pending));
        m_pending.clear();
    }
}

void BuildProcess::finish(int code)
{
    if (!m_active) return;
    readOutput(true);
    m_job.reset();
    m_active = false;
    emit done(code, m_canceled);
}
