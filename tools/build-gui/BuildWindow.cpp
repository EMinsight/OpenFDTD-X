// BuildWindow.cpp — OpenFDTD-X 本体を閉じた状態で更新・検証する独立ウィンドウ
#include "BuildWindow.h"
#include "I18n.h"
#include <QtWidgets>

namespace {
QString label(const char *id, const char *ja, const char *en)
{
    ofd::I18n::reg(id, ja, en);
    return ofd::I18n::tr(id);
}

QIcon mark()
{
    QPixmap pix(64, 64);
    pix.fill(Qt::transparent);
    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(QColor("#087b70"));
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(pix.rect(), 15, 15);
    p.setPen(QPen(Qt::white, 4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPolyline(QPolygonF{{9,33},{18,33},{25,15},{36,49},{44,25},{49,33},{55,33}});
    return QIcon(pix);
}

QLabel *plain(const QString &s)
{
    auto *l = new QLabel(s);
    l->setTextFormat(Qt::PlainText);
    return l;
}
}

BuildWindow::BuildWindow(const QString &repo) : process(this)
{
    const QString title = label("build_title", "一括ビルド", "Build manager");
    setWindowTitle("OpenFDTD-X  |  " + title);
    setWindowIcon(mark());
    resize(1060, 680);
    setMinimumSize(830, 560);
    setObjectName("window");
    setStyleSheet(R"(
        #window {background:#f2f5f7;}
        QWidget {color:#193247; font:14px 'Yu Gothic UI', 'Segoe UI';}
        QWidget:disabled {color:#81909b;}
        #title {font-size:21px; font-weight:700;}
        #state {font-size:16px; font-weight:700;}
        #detail, #time, #hint {color:#526879;}
        #time {font:16px 'Consolas';}
        #panel, QTabWidget::pane {background:white; border:1px solid #cedae2; border-radius:7px;}
        #section {font-weight:700; font-size:16px;}
        QComboBox, QSpinBox {min-height:33px;}
        QLineEdit, QPushButton {
            background:#fff; border:1px solid #bccbd6; border-radius:5px;
            padding:6px 10px; min-height:21px;
        }
        QPushButton {font-weight:600;}
        QPushButton:hover {background:#e9f5f4; border-color:#459c94;}
        QPushButton:pressed {background:#d3eae8;}
        QPushButton:disabled {background:#eff3f6; border-color:#dce5eb;}
        QPushButton#run:enabled {color:white; background:#087b70; border-color:#087b70;}
        QPushButton#run:hover {background:#066258;}
        QPushButton#stop:enabled {color:#b03332; border-color:#d98e89;}
        QCheckBox {spacing:8px;}
        QTabBar::tab {padding:9px 16px; font-weight:600; color:#526879;}
        QTabBar::tab:selected {color:#087b70; border-bottom:3px solid #087b70;}
        QTabBar::tab:hover {color:#087b70;}
        QPlainTextEdit {background:#112534; color:#d7ebed; border:0; border-radius:5px; padding:9px;}
        QTableWidget {background:white; alternate-background-color:#f4f8fa; border:0;}
        QHeaderView::section {background:#e7eff3; border:0; padding:7px; font-weight:600;}
    )");

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(20,18,20,16);
    layout->setSpacing(14);
    auto *header = new QHBoxLayout;
    auto *icon = new QLabel;
    icon->setPixmap(windowIcon().pixmap(36,36));
    header->addWidget(icon);
    auto *heading = plain("OpenFDTD-X   /   " + title);
    heading->setObjectName("title");
    header->addWidget(heading);
    header->addStretch();
    time = plain("00:00:00");
    time->setObjectName("time");
    header->addWidget(time);
    layout->addLayout(header);

    auto *location = new QHBoxLayout;
    const auto folder = label("build_folder", "OpenFDTD-X フォルダー", "OpenFDTD-X folder");
    location->addWidget(plain(folder));
    path = new QLineEdit(QDir::toNativeSeparators(repo));
    path->setReadOnly(true);
    path->setObjectName("path");
    path->setAccessibleName(folder);
    location->addWidget(path,1);
    auto *browse = new QPushButton(label("build_choose","変更…","Browse…"));
    location->addWidget(browse);
    connect(browse,&QPushButton::clicked,this,[this,folder] {
        const auto dir = QFileDialog::getExistingDirectory(this,folder,path->text());
        if (!dir.isEmpty()) path->setText(QDir::toNativeSeparators(dir));
    });
    layout->addLayout(location);

    auto *body = new QHBoxLayout;
    body->setSpacing(16);
    auto *panel = new QFrame;
    panel->setObjectName("panel");
    panel->setFixedWidth(271);
    auto *left = new QVBoxLayout(panel);
    left->setContentsMargins(16,16,16,16);
    left->setSpacing(12);
    settings = new QWidget;
    auto *form = new QVBoxLayout(settings);
    form->setContentsMargins(0,0,0,0);
    form->setSpacing(12);
    auto *section = plain(label("build_options","実行設定","Build options"));
    section->setObjectName("section");
    form->addWidget(section);
    pull = new QCheckBox(label("build_pull","GitHub から更新","Pull from GitHub"));
    pull->setObjectName("pull");
    pull->setChecked(true);
    strict = new QCheckBox(label("build_strict","未コミットの変更をエラー扱い","Fail on local changes"));
    strict->setObjectName("strict");
    connect(pull,&QCheckBox::toggled,strict,&QCheckBox::setEnabled);
    tests = new QCheckBox(label("build_tests","統合試験を実行（ngspice 含む）","Integration tests incl. ngspice"));
    tests->setObjectName("tests");
    tests->setChecked(true);
    form->addWidget(pull);
    form->addWidget(strict);
    form->addWidget(tests);
    auto *line = new QFrame;
    line->setFrameShape(QFrame::HLine);
    form->addWidget(line);
    const QString cfg = label("build_config","ビルド構成","Configuration");
    form->addWidget(plain(cfg));
    config = new QComboBox;
    config->setObjectName("config");
    config->setAccessibleName(cfg);
    config->addItem(label("build_auto","自動検出","Auto-detect"),"auto");
    config->addItem("CPU","cpu");
    config->addItem("CPU + CUDA","cpu,cuda");
    config->addItem("CPU + MPI","cpu,mpi");
    config->addItem("CPU + CUDA + MPI","cpu,cuda,mpi,cuda-mpi");
    form->addWidget(config);
    auto *parallel = new QHBoxLayout;
    const QString workers = label("build_jobs","並列ジョブ数","Parallel jobs");
    parallel->addWidget(plain(workers));
    jobs = new QSpinBox;
    jobs->setObjectName("jobs");
    jobs->setAccessibleName(workers);
    jobs->setRange(0,qMax(1,QThread::idealThreadCount()));
    jobs->setSpecialValueText(label("build_default","自動","Auto"));
    parallel->addWidget(jobs);
    form->addLayout(parallel);
    auto *hint = plain(label("build_hint","全 8 リポジトリが対象です。未取得のものは更新設定にかかわらず clone します。",
                             "All 8 repositories are included. Missing ones are cloned even with pull disabled."));
    hint->setObjectName("hint");
    hint->setWordWrap(true);
    form->addWidget(hint);
    left->addWidget(settings);
    left->addStretch();
    run = new QPushButton(label("build_start","一括ビルドを開始","Start build"));
    run->setObjectName("run");
    run->setMinimumHeight(30);
    stop = new QPushButton(label("build_stop","中止","Cancel"));
    stop->setObjectName("stop");
    stop->setEnabled(false);
    left->addWidget(run);
    left->addWidget(stop);
    body->addWidget(panel);

    auto *right = new QVBoxLayout;
    state = plain({});
    state->setObjectName("state");
    detail = plain(label("build_ready_hint","実行前に OpenFDTD-X 本体を閉じてください。","Close OpenFDTD-X before starting."));
    detail->setObjectName("detail");
    detail->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    right->addWidget(state);
    right->addWidget(detail);
    tabs = new QTabWidget;
    output = new QPlainTextEdit;
    output->setObjectName("output");
    output->setReadOnly(true);
    output->setMaximumBlockCount(12000);
    output->setStyleSheet("font:14px 'Consolas', 'Yu Gothic UI';");
    output->setPlaceholderText(label("build_placeholder","開始するとここに処理状況が表示されます。","Live output appears here when the build starts."));
    tabs->addTab(output,label("build_log","実行ログ","Output"));
    results = new QTableWidget(0,3);
    results->setObjectName("results");
    results->setHorizontalHeaderLabels({label("build_status","状態","Status"),label("build_target","対象","Target"),label("build_note","詳細","Details")});
    results->verticalHeader()->hide();
    results->setEditTriggers(QAbstractItemView::NoEditTriggers);
    results->setSelectionBehavior(QAbstractItemView::SelectRows);
    results->setAlternatingRowColors(true);
    results->setShowGrid(false);
    results->horizontalHeader()->setSectionResizeMode(0,QHeaderView::ResizeToContents);
    results->horizontalHeader()->setSectionResizeMode(1,QHeaderView::ResizeToContents);
    results->horizontalHeader()->setSectionResizeMode(2,QHeaderView::Stretch);
    tabs->addTab(results,label("build_results","結果一覧","Results"));
    right->addWidget(tabs,1);
    auto *files = new QHBoxLayout;
    files->addStretch();
    openLog = new QPushButton(label("build_show_log","実行ログを開く","Open log"));
    openTests = new QPushButton(label("build_show_tests","試験フォルダーを開く","Open test folder"));
    for (auto *button : {openLog,openTests}) {
        button->setEnabled(false);
        files->addWidget(button);
    }
    right->addLayout(files);
    body->addLayout(right,1);
    layout->addLayout(body,1);
    showState(label("build_ready","待機中","Ready"),"#526879");
    connect(&tick,&QTimer::timeout,this,&BuildWindow::refreshTime);
    connect(run,&QPushButton::clicked,this,&BuildWindow::start);
    connect(run,&QPushButton::clicked,browse,[this,browse]{browse->setEnabled(!process.running());});
    connect(stop,&QPushButton::clicked,this,&BuildWindow::requestCancel);
    connect(&process,&BuildProcess::line,this,&BuildWindow::receive);
    connect(&process,&BuildProcess::done,this,&BuildWindow::finish);
    connect(&process,&BuildProcess::done,browse,[browse]{browse->setEnabled(true);});
    connect(openLog,&QPushButton::clicked,this,[this]{QDesktopServices::openUrl(QUrl::fromLocalFile(transcript.fileName()));});
    connect(openTests,&QPushButton::clicked,this,[this]{QDesktopServices::openUrl(QUrl::fromLocalFile(log.testDir));});
}


void BuildWindow::showState(const QString &text,const QString &color)
{
    state->setText(text);
    state->setStyleSheet("color:"+color+";");
}

void BuildWindow::refreshTime()
{
    qint64 seconds = elapsed.elapsed()/1000;
    time->setText(QString("%1:%2:%3").arg(seconds/3600,2,10,QChar('0'))
                  .arg(seconds/60%60,2,10,QChar('0')).arg(seconds%60,2,10,QChar('0')));
}

void BuildWindow::start()
{
    if (process.running()) return;
    log = {};
    results->setRowCount(0);
    output->clear();
    tabs->setCurrentIndex(0);
    settings->setEnabled(false);
    run->setEnabled(false);
    stop->setEnabled(true);
    openTests->setEnabled(false);
    openLog->setEnabled(false);
    detail->clear();
    elapsed.start();
    refreshTime();
    tick.start(1000);
    showState(label("build_starting","起動中","Starting"),"#087b70");
    const auto logs = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/logs";
    transcript.setFileName(logs + QDateTime::currentDateTime().toString("/yyyyMMdd-HHmmss-zzz") + ".log");
    if (QDir().mkpath(logs) && transcript.open(QIODevice::WriteOnly|QIODevice::NewOnly)) {
        openLog->setEnabled(true);
    } else {
        output->appendPlainText(label("build_log_error","ログを保存できません。","Cannot save log."));
    }
    QStringList opts;
    if (!pull->isChecked()) opts << "-NoPull";
    else if (strict->isChecked()) opts << "-Strict";
    if (!tests->isChecked()) opts << "-SkipTests";
    if (config->currentIndex()) opts << "-Configs" << config->currentData().toString();
    if (jobs->value()) opts << "-Jobs" << QString::number(jobs->value());
    const auto repo = QDir::fromNativeSeparators(path->text());
    receive(repo + "/tools/update-and-build.windows.ps1 -Clone -Batch " + opts.join(' '));
    process.start(repo,opts);
}

void BuildWindow::receive(const QString &line)
{
    output->appendPlainText(line);
    if (transcript.isOpen()) {
        const auto bytes = line.toUtf8() + '\n';
        if (transcript.write(bytes) != bytes.size() || !transcript.flush()) {
            transcript.close();
            output->appendPlainText(label("build_log_error","ログを保存できません。","Cannot save log."));
        }
    }
    const auto prev = log.results.size();
    log.consume(line);
    if (!log.phase.isEmpty() && stop->isEnabled()) {
        showState(log.phase, "#087b70");
        detail->setText(log.current);
    }
    if (!log.testDir.isEmpty() && QDir(log.testDir).exists()) openTests->setEnabled(true);
    if (log.results.size() == prev) return;
    const auto &r = log.results.last();
    const int row = results->rowCount();
    results->insertRow(row);
    int col = 0;
    for (const QString &s : {r.state,r.target,r.note}) {
        auto *item = new QTableWidgetItem(s);
        item->setToolTip(s.toHtmlEscaped());
        results->setItem(row,col++,item);
    }
    results->item(row,0)->setForeground(QColor(r.state=="OK" ? "#087b70" : r.state=="NG" ? "#b03332" : "#946000"));
}

void BuildWindow::finish(int code,bool canceled)
{
    tick.stop();
    refreshTime();
    stop->setEnabled(false);
    settings->setEnabled(true);
    run->setEnabled(true);
    int ok=0, ng=0, skip=0;
    bool verified = false;
    for (const auto &r : log.results) {
        if (r.state=="OK" && r.target=="integration/logs") verified = true;
        if (r.state=="OK") ++ok;
        if (r.state=="NG") ++ng;
        if (r.state=="SKIP") ++skip;
    }
    const auto summary = label("build_summary","終了コード %1    /    OK  %2     NG  %3     SKIP  %4",
                               "Exit code %1    /    OK  %2     NG  %3     SKIP  %4")
                             .arg(code).arg(ok).arg(ng).arg(skip);
    receive(summary);
    transcript.close();
    detail->setText(summary);
    if (canceled)
        showState(label("build_canceled","中止しました","Canceled"),"#946000");
    else if (code!=0 || ng || !ok)
        showState(label("build_failed","失敗しました。実行ログを確認してください","Failed — check output"),"#b03332");
    else if (tests->isChecked() && !verified)
        showState(label("build_unverified","統合試験の完了を確認できません","Integration tests not verified"),"#946000");
    else if (skip)
        showState(label("build_skipped","一部を省略して完了","Completed with skipped steps"),"#946000");
    else
        showState(tests->isChecked() ? label("build_pass","ビルド・統合試験完了","Build and tests complete")
                                     : label("build_built","ビルド完了（試験なし）","Build complete (tests disabled)"),"#087b70");
    if (!canceled && results->rowCount()) tabs->setCurrentIndex(1);
}

void BuildWindow::requestCancel()
{
    if (!process.running() || !stop->isEnabled()) return;
    if (QMessageBox::question(this,windowTitle(),
        label("build_confirm","処理を中止しますか？ 途中の更新やビルドは元に戻りません。",
              "Cancel this run? Partial updates and builds will not be rolled back."),
        QMessageBox::Yes|QMessageBox::No,QMessageBox::No) == QMessageBox::Yes && process.running()) {
        stop->setEnabled(false);
        showState(label("build_canceling","中止処理中","Canceling"),"#946000");
        process.cancel();
    }
}

void BuildWindow::closeEvent(QCloseEvent *event)
{
    if (process.running()) {
        event->ignore();
        requestCancel();
    } else QWidget::closeEvent(event);
}
