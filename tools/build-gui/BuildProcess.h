// BuildProcess.h — Windows 一括ビルドの起動とログ通知
#pragma once

#include <QProcess>
#include <QStringList>
#include <memory>

class BuildProcess : public QObject
{
    Q_OBJECT
public:
    explicit BuildProcess(QObject *parent = nullptr);
    ~BuildProcess() override;
    void start(const QString &repo, const QStringList &options);
    bool running() const;
    void cancel();

signals:
    void line(const QString &text);
    void done(int exitCode, bool canceled);

private:
    struct Job;
    void readOutput(bool flush);
    void finish(int code);

    QProcess m_process;
    std::unique_ptr<Job> m_job;
    QByteArray m_pending;
    bool m_active = false;
    bool m_canceled = false;
};
