#pragma once
#include "BuildLog.h"
#include "BuildProcess.h"
#include <QElapsedTimer>
#include <QFile>
#include <QTimer>
#include <QWidget>

class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QComboBox;
class QSpinBox;
class QCheckBox;
class QTableWidget;
class QTabWidget;

class BuildWindow : public QWidget
{
public:
    explicit BuildWindow(const QString &repo);
protected:
    void closeEvent(QCloseEvent *event) override;
private:
    void start();
    void receive(const QString &line);
    void finish(int code, bool canceled);
    void requestCancel();
    void refreshTime();
    void showState(const QString &text, const QString &color);

    BuildProcess process;
    BuildLog log;
    QFile transcript;
    QElapsedTimer elapsed;
    QTimer tick;
    QWidget *settings;
    QLineEdit *path;
    QCheckBox *pull, *tests, *strict;
    QComboBox *config;
    QSpinBox *jobs;
    QPushButton *run, *stop, *openLog, *openTests;
    QLabel *state, *detail, *time;
    QTabWidget *tabs;
    QPlainTextEdit *output;
    QTableWidget *results;
};
