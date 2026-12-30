#include "AbxPanel.h"

#include "../I18n.h"
#include "../acoustics/core/AbxTest.h"
#include "../acoustics/qt/QtAcousticAdapter.h"
#include "../core/Project.h"
#include "Worker.h"

#include <QCheckBox>
#include <QDesktopServices>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QProcess>
#include <QPushButton>
#include <QRandomGenerator>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
#include <QUrl>
#include <QVBoxLayout>

namespace ofd {

namespace {
void loadStrings()
{
    static bool done = false;
    if (done) return;
    done = true;
    I18n::reg("abx_hint",
              "▸ X が A と B のどちらと同じかを、答えを知らされずに当てる試験です (二重盲検)。A・B・X は何度でも"
              "聞けます。途中の正解数は、答え方が変わらないように最後まで出しません。",
              "▸ A double-blind test: decide whether X is A or B without being told. Listen to A, B and X as "
              "often as you like. The score stays hidden until the end so that it cannot influence you.");
    I18n::reg("abx_file_a", "A の WAV", "WAV for A");
    I18n::reg("abx_file_b", "B の WAV", "WAV for B");
    I18n::reg("abx_browse", "参照…", "Browse…");
    I18n::reg("abx_filter", "WAV (*.wav);;すべて (*)", "WAV (*.wav);;All (*)");
    I18n::reg("abx_trials", "回数", "Trials");
    I18n::reg("abx_match", "平均の音量 (RMS) を揃える", "Match the average level (RMS)");
    I18n::reg("abx_match_tip",
              "音量が違うと、それだけで聞き分けられてしまいます。大きい方を下げます。RMS は聴感の大きさそのものでは"
              "ないので、音色が大きく違うときは差が残ることがあります。",
              "A level difference alone gives the answer away. The louder file is attenuated. RMS is not "
              "perceived loudness, so some difference can remain when the spectra differ a lot.");
    I18n::reg("abx_start", "試験を始める", "Start the test");
    I18n::reg("abx_stop", "やめる", "Stop");
    I18n::reg("abx_play", "▶ %1", "▶ %1");
    I18n::reg("abx_ans", "X は %1", "X is %1");
    I18n::reg("abx_save", "結果を CSV に保存…", "Save the result as CSV…");
    I18n::reg("abx_idle", "2 つの WAV を選んでください。標本化周波数とチャンネル数は同じにします。",
              "Choose two WAV files with the same sample rate and channel count.");
    I18n::reg("abx_need", "A と B に、別々の WAV を選んでください。", "Choose two different WAV files for A and B.");
    I18n::reg("abx_busy", "準備しています…", "Preparing…");
    I18n::reg("abx_fail", "始められません: %1", "Cannot start: %1");
    I18n::reg("abx_err_read", "%1 を読めません (%2)", "cannot read %1 (%2)");
    I18n::reg("abx_err_rate", "標本化周波数が違います (%1 Hz と %2 Hz)。同じ条件で書き出してください。",
              "the sample rates differ (%1 Hz and %2 Hz). Render both the same way.");
    I18n::reg("abx_err_ch", "チャンネル数が違います (%1 と %2)。同じ条件で書き出してください。",
              "the channel counts differ (%1 and %2). Render both the same way.");
    I18n::reg("abx_err_silent", "無音か、値が正しくない WAV です。", "one of the files is silent or invalid.");
    I18n::reg("abx_err_write", "一時ファイルを書けません。", "cannot write the temporary files.");
    I18n::reg("abx_trial", "%1 / %2 回目。X はどちらですか?", "Trial %1 of %2. Which one is X?");
    I18n::reg("abx_gain", "音量の調整: A %1 dB、B %2 dB", "Level adjustment: A %1 dB, B %2 dB");
    I18n::reg("abx_noplay", "再生できるアプリが見つかりません。", "No application can play the file.");
    I18n::reg("abx_stopped", "途中でやめたので、判定はありません。", "Stopped early, so there is no verdict.");
    I18n::reg("abx_result",
              "%1 回中 %2 回正解。でたらめに答えて、これ以上当たる確率: %3 %",
              "%2 correct out of %1. Guessing would do at least this well with probability %3 %.");
    I18n::reg("abx_tiny", "<0.01", "<0.01");
    I18n::reg("abx_heard", "聞き分けられたと言えます (5 % 以下)。", "The difference was heard (5 % or less).");
    I18n::reg("abx_not_heard",
              "聞き分けられたとは言えません (5 % を超過。この回数では %1 回以上の正解が必要)。違いが無いことの"
              "証明にはなりません。",
              "Not shown to be audible (above 5 %; %1 correct needed for this number of trials). This does not "
              "prove that there is no difference.");
}
QString tr_(const char *k) { return I18n::tr(k); }
// 確率の表示 [%]。指数表記にしない
QString percent(double p)
{
    if (p < 1e-4) return I18n::tr("abx_tiny");
    return QString::number(100.0 * p, 'f', p < 0.01 ? 2 : p < 0.1 ? 1 : 0);
}
const char *const kLetter[3] = { "A", "B", "X" };
} // namespace

bool playWav(const QString &path, QObject *parent, QProcess **holder)
{
    static const struct { const char *exe; QStringList args; } kPlayers[] = {
        { "ffplay", { "-nodisp", "-autoexit", "-loglevel", "quiet" } },   // 窓を開かず末尾で終わる
        { "aplay", { "-q" } }, { "afplay", {} } };
    for (const auto &p : kPlayers) {
        const QString exe = QStandardPaths::findExecutable(QString::fromLatin1(p.exe));
        if (exe.isEmpty()) continue;
        if (!holder) return QProcess::startDetached(exe, p.args + QStringList{ path });
        if (*holder) {
            (*holder)->kill();
            (*holder)->waitForFinished(1000);
            delete *holder;
        }
        *holder = new QProcess(parent);
        (*holder)->start(exe, p.args + QStringList{ path });
        return (*holder)->waitForStarted(3000);
    }
    return QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

AbxPanel::AbxPanel(Project *project, QWidget *parent) : QWidget(parent), m_p(project)
{
    loadStrings();
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    auto *hint = new QLabel(tr_("abx_hint"), this);
    hint->setWordWrap(true);
    v->addWidget(hint);
    auto *form = new QFormLayout();
    for (int i = 0; i < 2; ++i) {
        auto *row = new QHBoxLayout();
        m_file[i] = new QLineEdit(this);
        m_file[i]->setObjectName(QStringLiteral("abx_file_%1").arg(i));
        auto *b = new QPushButton(tr_("abx_browse"), this);
        row->addWidget(m_file[i], 1);
        row->addWidget(b);
        form->addRow(tr_(i ? "abx_file_b" : "abx_file_a"), row);
        connect(b, &QPushButton::clicked, this, [this, i] {
            QString from = m_file[i]->text();
            if (from.isEmpty()) from = m_file[1 - i]->text();
            if (from.isEmpty()) from = m_p->operaAcoustic().auralizationOutputFile;
            const QString f = QFileDialog::getOpenFileName(this, tr_(i ? "abx_file_b" : "abx_file_a"), from, tr_("abx_filter"));
            if (!f.isEmpty()) m_file[i]->setText(f);
        });
    }
    auto *opt = new QHBoxLayout();
    m_trials = new QSpinBox(this);
    m_trials->setObjectName(QStringLiteral("abx_trials"));
    m_trials->setRange(5, 100);   // 5 回未満は全問正解でも 5 % に届かない
    m_trials->setValue(16);
    m_match = new QCheckBox(tr_("abx_match"), this);
    m_match->setObjectName(QStringLiteral("abx_match"));
    m_match->setChecked(true);
    m_match->setToolTip(tr_("abx_match_tip"));
    m_startBtn = new QPushButton(this);
    m_startBtn->setObjectName(QStringLiteral("abx_start"));
    opt->addWidget(m_trials);
    opt->addWidget(m_match);
    opt->addStretch(1);
    opt->addWidget(m_startBtn);
    form->addRow(tr_("abx_trials"), opt);
    v->addLayout(form);
    auto *row = new QHBoxLayout();
    for (int i = 0; i < 3; ++i) {
        m_playBtn[i] = new QPushButton(tr_("abx_play").arg(QString::fromLatin1(kLetter[i])), this);
        m_playBtn[i]->setObjectName(QStringLiteral("abx_play_%1").arg(i));
        row->addWidget(m_playBtn[i]);
        connect(m_playBtn[i], &QPushButton::clicked, this, [this, i] {
            play(i < 2 ? QStringLiteral("%1.wav").arg(QString::fromLatin1(kLetter[i]))
                       : QStringLiteral("X_%1.wav").arg(m_log.size() + 1));
        });
    }
    row->addStretch(1);
    for (int i = 0; i < 2; ++i) {
        m_answerBtn[i] = new QPushButton(tr_("abx_ans").arg(QString::fromLatin1(kLetter[i])), this);
        m_answerBtn[i]->setObjectName(QStringLiteral("abx_answer_%1").arg(i));
        row->addWidget(m_answerBtn[i]);
        connect(m_answerBtn[i], &QPushButton::clicked, this, [this, i] { answer(i == 1); });
    }
    v->addLayout(row);
    m_status = new QLabel(tr_("abx_idle"), this);
    m_status->setObjectName(QStringLiteral("abx_status"));
    m_status->setWordWrap(true);
    m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    v->addWidget(m_status);
    auto *save = new QHBoxLayout();
    m_saveBtn = new QPushButton(tr_("abx_save"), this);
    m_saveBtn->setObjectName(QStringLiteral("abx_save"));
    save->addWidget(m_saveBtn);
    save->addStretch(1);
    v->addLayout(save);
    connect(m_startBtn, &QPushButton::clicked, this, [this] { if (running()) stop(); else start(); });
    connect(m_saveBtn, &QPushButton::clicked, this, [this] {
        QString f = QFileDialog::getSaveFileName(this, tr_("abx_save"), QStringLiteral("abx_result.csv"),
                                                 QStringLiteral("CSV (*.csv)"));
        if (!f.isEmpty() && !saveCsv(f)) say(tr_("abx_err_write"));
    });
    updateButtons();
}

AbxPanel::~AbxPanel()
{
    if (m_proc) { m_proc->kill(); m_proc->waitForFinished(1000); }
}

void AbxPanel::say(const QString &text) { m_status->setText(text); }

void AbxPanel::setFiles(const QString &a, const QString &b)
{
    m_file[0]->setText(a);
    m_file[1]->setText(b);
}

void AbxPanel::updateButtons()
{
    const bool on = running();
    m_startBtn->setText(tr_(on ? "abx_stop" : "abx_start"));
    m_startBtn->setEnabled(!m_busy);
    for (QPushButton *b : m_playBtn) b->setEnabled(on);
    for (QPushButton *b : m_answerBtn) b->setEnabled(on);
    m_saveBtn->setEnabled(m_done);
    for (QLineEdit *e : m_file) e->setEnabled(!on && !m_busy);
    m_trials->setEnabled(!on && !m_busy);
    m_match->setEnabled(!on && !m_busy);
}

void AbxPanel::start()
{
    if (m_busy || running()) return;
    const QString a = m_file[0]->text().trimmed(), b = m_file[1]->text().trimmed();
    if (a.isEmpty() || b.isEmpty() || QFileInfo(a) == QFileInfo(b)) { say(tr_("abx_need")); return; }
    struct Data { std::unique_ptr<QTemporaryDir> dir; QString error; double gain[2] = { 0, 0 }; };
    auto d = std::make_shared<Data>();
    m_dir.reset();
    m_done = false;
    m_log.clear();
    m_names[0] = a;
    m_names[1] = b;
    m_total = m_trials->value();
    m_busy = true;
    updateButtons();
    say(tr_("abx_busy"));
    const bool match = m_match->isChecked();
    QThread *th = createWorker([a, b, match, d] {
        try {
            acoustics::AudioBuffer in[2];
            const QString path[2] = { a, b };
            for (int i = 0; i < 2; ++i) {
                const auto r = QtAcousticAdapter::readWav(path[i]);
                if (!r.success()) {
                    d->error = tr_("abx_err_read").arg(path[i], QString::fromStdString(r.message()));
                    return;
                }
                in[i] = r.value();
            }
            if (in[0].sampleRateHz != in[1].sampleRateHz) {
                d->error = tr_("abx_err_rate").arg(in[0].sampleRateHz).arg(in[1].sampleRateHz);
                return;
            }
            if (in[0].channelCount() != in[1].channelCount()) {
                d->error = tr_("abx_err_ch").arg(in[0].channelCount()).arg(in[1].channelCount());
                return;
            }
            const auto p = acoustics::abx::prepare(in[0], in[1], match);
            if (!p.success()) { d->error = tr_("abx_err_silent"); return; }
            d->gain[0] = p.value().gainADb;
            d->gain[1] = p.value().gainBDb;
            d->dir = std::make_unique<QTemporaryDir>();
            if (!d->dir->isValid()
                || !QtAcousticAdapter::writeWav(d->dir->filePath("A.wav"), p.value().a, acoustics::WavSampleFormat::Pcm24).success()
                || !QtAcousticAdapter::writeWav(d->dir->filePath("B.wav"), p.value().b, acoustics::WavSampleFormat::Pcm24).success())
                d->error = tr_("abx_err_write");
        } catch (const std::exception &e) { d->error = QString::fromUtf8(e.what()); }
    });
    connect(th, &QThread::finished, th, &QObject::deleteLater);
    connect(th, &QThread::finished, this, [this, d] {
        m_busy = false;
        if (!d->error.isEmpty()) {
            say(tr_("abx_fail").arg(d->error));
            updateButtons();
            return;
        }
        m_dir = std::move(d->dir);
        m_match->setToolTip(tr_("abx_match_tip") + QLatin1Char('\n')
            + tr_("abx_gain").arg(QString::number(d->gain[0], 'f', 1), QString::number(d->gain[1], 'f', 1)));
        nextTrial();
    });
    th->start();
}

void AbxPanel::nextTrial()
{
    // X は毎回、OS の乱数で A か B に決める。中身は A.wav / B.wav と同じ
    m_xIsB = QRandomGenerator::system()->bounded(2) == 1;
    const QString x = m_dir->filePath(QStringLiteral("X_%1.wav").arg(m_log.size() + 1));
    if (!QFile::copy(m_dir->filePath(m_xIsB ? "B.wav" : "A.wav"), x)) {
        m_dir.reset();
        m_log.clear();
        say(tr_("abx_fail").arg(tr_("abx_err_write")));
    } else {
        say(tr_("abx_trial").arg(m_log.size() + 1).arg(m_total));
    }
    updateButtons();
}

void AbxPanel::play(const QString &name)
{
    if (!running()) return;
    const QString path = m_dir->filePath(name);
    if (!(player ? player(path) : playWav(path, this, &m_proc))) say(tr_("abx_noplay"));
}

void AbxPanel::answer(bool isB)
{
    if (!running()) return;
    QFile::remove(m_dir->filePath(QStringLiteral("X_%1.wav").arg(m_log.size() + 1)));   // 再生中で消せなくても害は無い
    m_log.push_back({ m_xIsB, isB });
    if (m_log.size() < m_total) { nextTrial(); return; }
    int correct = 0;
    for (const Trial &t : m_log) correct += t.xIsB == t.answerB;
    const double p = acoustics::abx::chanceProbability(correct, m_total);
    m_done = true;
    say(tr_("abx_result").arg(m_total).arg(correct).arg(percent(p)) + QLatin1Char('\n')
        + (p <= 0.05 ? tr_("abx_heard") : tr_("abx_not_heard").arg(acoustics::abx::requiredCorrect(m_total, 0.05))));
    updateButtons();
}

void AbxPanel::stop()
{
    if (!running()) return;
    if (m_proc) m_proc->kill();
    m_dir.reset();
    m_log.clear();
    say(tr_("abx_stopped"));
    updateButtons();
}

bool AbxPanel::saveCsv(const QString &path) const
{
    if (!m_done) return false;
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    const auto quote = [](QString s) { return QLatin1Char('"') + s.replace(QLatin1Char('"'), QLatin1String("\"\"")) + QLatin1Char('"'); };
    QString s = QStringLiteral("a,%1\nb,%2\ntrial,x,answer,correct\n").arg(quote(m_names[0]), quote(m_names[1]));
    int correct = 0;
    for (int i = 0; i < m_log.size(); ++i) {
        const Trial &t = m_log[i];
        correct += t.xIsB == t.answerB;
        s += QStringLiteral("%1,%2,%3,%4\n").arg(i + 1).arg(QLatin1String(t.xIsB ? "B" : "A"),
                 QLatin1String(t.answerB ? "B" : "A")).arg(t.xIsB == t.answerB ? 1 : 0);
    }
    s += QStringLiteral("correct,%1\ntrials,%2\nchance_probability,%3\n").arg(correct).arg(m_total)
             .arg(acoustics::abx::chanceProbability(correct, m_total), 0, 'g', 6);
    const QByteArray b = "\xEF\xBB\xBF" + s.toUtf8();   // 表計算ソフトが日本語のパスを読めるように
    return f.write(b) == b.size() && f.flush();
}

} // namespace ofd
