// ReceivedSoundPanel.cpp — 壁や囲いを通った後の音
#include "ReceivedSoundPanel.h"
#include "../kernel/ChildProcess.h"

#include "../I18n.h"
#include "../acoustics/core/BandGain.h"
#include "../acoustics/qt/QtAcousticAdapter.h"
#include "../core/Project.h"
#include "AbxPanel.h"
#include "Worker.h"

#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QProcess>
#include <QPushButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <memory>

namespace ofd {

namespace {
void loadStrings()
{
    static bool once = false;
    if (once) return;
    once = true;
    I18n::reg("rcs_hint",
              "上で計算した帯域ごとの下がり方を WAV にかけて、受音側で聞こえる音を作ります。元の音との大きさの差も"
              "そのまま残ります。使えるのは「間仕切壁」と「設備機器囲い」です。",
              "Applies the reduction computed above, band by band, to a WAV file to give the sound on the receiving side. "
              "The difference in level from the original is kept. Available for the partition and the machine enclosure.");
    I18n::reg("rcs_in", "元の音 (WAV)", "Original sound (WAV)");
    I18n::reg("rcs_out", "受音側の音 (書き出す WAV)", "Received sound (WAV to write)");
    I18n::reg("rcs_browse", "選ぶ…", "Browse…");
    I18n::reg("rcs_filter", "WAV ファイル (*.wav)", "WAV files (*.wav)");
    I18n::reg("rcs_gain", "受音側だけ増幅", "Amplify the received sound by");
    I18n::reg("rcs_gain_tip", "小さすぎて聞こえないときに使います。0 dB 以外では、元の音との大きさの差は正しくありません。",
              "For sounds too quiet to hear. Unless this is 0 dB, the difference in level from the original is not right.");
    I18n::reg("rcs_run", "書き出す", "Render");
    I18n::reg("rcs_play_in", "▶ 元の音", "▶ Original");
    I18n::reg("rcs_play_out", "▶ 受音側の音", "▶ Received");
    I18n::reg("rcs_stop", "■ 止める", "■ Stop");
    I18n::reg("rcs_busy", "計算しています…", "Calculating…");
    I18n::reg("rcs_e_drop", "この画面には帯域ごとの下がり方がありません。「間仕切壁」か「設備機器囲い」で、曲線が出る入力にしてください"
              " (間仕切壁は、受音室の寸法と壁の面積も要ります)。",
              "This page has no reduction per band. Use the partition or the machine enclosure with inputs that give a curve "
              "(the partition also needs the receiving room size and the wall area).");
    I18n::reg("rcs_e_in", "元の音の WAV を選んでください。", "Choose the WAV of the original sound.");
    I18n::reg("rcs_e_out", "書き出す WAV の名前を入れてください。", "Enter a name for the WAV to write.");
    I18n::reg("rcs_e_same", "元の音と同じファイルには書けません。", "The original sound cannot be overwritten.");
    I18n::reg("rcs_e_exists", "%1 は既にあります。上書きするときは「選ぶ…」で指定してください。",
              "%1 already exists. To overwrite it, pick it with Browse….");
    I18n::reg("rcs_e_fail", "書き出せませんでした: %1", "Could not render: %1");
    I18n::reg("rcs_e_silent", "元の音が無音です。", "The original sound is silent.");
    I18n::reg("rcs_done", "書き出しました: %1\n%2\n平均の大きさは元の音より %3 dB (A 特性で %4 dB) 小さくなります。",
              "Written: %1\n%2\nOn average it is %3 dB (%4 dB A-weighted) quieter than the original.");
    I18n::reg("rcs_done_gain", "書き出した WAV は、そこから %1 dB 増幅してあります。", "The WAV was then amplified by %1 dB.");
    I18n::reg("rcs_done_clip", "⚠ %1 サンプルが上限を超えたので、音が歪みます。増幅を下げてください。",
              "⚠ %1 samples exceed full scale and are distorted. Lower the amplification.");
    I18n::reg("rcs_done_note",
              "%1〜%2 Hz の外は端の帯域の値を使います。受音室の響き、側路伝搬、暗騒音は入っていません。",
              "Outside %1–%2 Hz the value of the end band is used. The reverberation of the receiving room, flanking "
              "transmission and background noise are not included.");
    I18n::reg("rcs_noplay", "再生できるアプリが見つかりません。", "No application can play the file.");
    I18n::reg("rcs_nofile", "ファイルがありません: %1", "No such file: %1");
}
QString tr_(const char *k) { return I18n::tr(k); }
} // namespace

ReceivedSoundPanel::ReceivedSoundPanel(Project *project, std::function<SoundDrop()> drop, QWidget *parent)
    : QWidget(parent), m_p(project), m_drop(std::move(drop))
{
    loadStrings();
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    auto *hint = new QLabel(tr_("rcs_hint"), this);
    hint->setWordWrap(true);
    v->addWidget(hint);
    auto *form = new QFormLayout();
    const auto file = [&](const char *label, const char *name, bool save) {
        auto *row = new QHBoxLayout();
        auto *edit = new QLineEdit(this);
        edit->setObjectName(QLatin1String(name));
        auto *b = new QPushButton(tr_("rcs_browse"), this);
        row->addWidget(edit, 1);
        row->addWidget(b);
        form->addRow(tr_(label), row);
        connect(b, &QPushButton::clicked, this, [this, edit, label, save] {
            QString from = edit->text();
            if (from.isEmpty()) from = save ? m_in->text() : m_p->operaAcoustic().auralizationDryFile;
            const QString f = save ? QFileDialog::getSaveFileName(this, tr_(label), from, tr_("rcs_filter"))
                                   : QFileDialog::getOpenFileName(this, tr_(label), from, tr_("rcs_filter"));
            if (f.isEmpty()) return;
            edit->setText(f);
            if (save) m_mine = f;                    // 上書きの確認は保存先の画面が済ませている
        });
        return edit;
    };
    m_in = file("rcs_in", "rcs_in", false);
    m_out = file("rcs_out", "rcs_out", true);
    m_gain = new QDoubleSpinBox(this);
    m_gain->setObjectName(QStringLiteral("rcs_gain"));
    m_gain->setRange(0.0, 80.0);
    m_gain->setDecimals(0);
    m_gain->setSingleStep(5.0);
    m_gain->setSuffix(QStringLiteral(" dB"));
    m_gain->setToolTip(tr_("rcs_gain_tip"));
    m_gain->setMaximumWidth(110);
    form->addRow(tr_("rcs_gain"), m_gain);
    v->addLayout(form);
    auto *row = new QHBoxLayout();
    m_run = new QPushButton(tr_("rcs_run"), this);
    m_run->setObjectName(QStringLiteral("rcs_run"));
    m_playIn = new QPushButton(tr_("rcs_play_in"), this);
    m_playOut = new QPushButton(tr_("rcs_play_out"), this);
    m_playOut->setObjectName(QStringLiteral("rcs_play_out"));
    m_stop = new QPushButton(tr_("rcs_stop"), this);
    for (QPushButton *b : { m_run, m_playIn, m_playOut, m_stop }) row->addWidget(b);
    row->addStretch(1);
    v->addLayout(row);
    m_playOut->setEnabled(false);
    m_stop->setEnabled(false);
    m_status = new QLabel(this);
    m_status->setObjectName(QStringLiteral("rcs_status"));
    m_status->setWordWrap(true);
    m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    v->addWidget(m_status);
    connect(m_run, &QPushButton::clicked, this, &ReceivedSoundPanel::render);
    connect(m_playIn, &QPushButton::clicked, this, [this] { play(m_in->text().trimmed()); });
    connect(m_playOut, &QPushButton::clicked, this, [this] { play(m_written); });
    connect(m_stop, &QPushButton::clicked, this, [this] { if (m_player) m_player->kill(); });
}

// 再生中に消すと、先に消えた停止ボタンへ finished が届いて落ちる
ReceivedSoundPanel::~ReceivedSoundPanel() { stopChildProcesses(this); }

void ReceivedSoundPanel::play(const QString &path)
{
    if (path.isEmpty()) { m_status->setText(tr_("rcs_e_in")); return; }
    if (!QFileInfo(path).isFile()) { m_status->setText(tr_("rcs_nofile").arg(path)); return; }
    if (!playWav(path, this, &m_player)) { m_status->setText(tr_("rcs_noplay")); return; }
    if (!m_player) return;                           // OS の既定のアプリが開いた
    m_stop->setEnabled(m_player->state() != QProcess::NotRunning);
    connect(m_player, &QProcess::finished, this, [this] { m_stop->setEnabled(false); });
}

void ReceivedSoundPanel::render()
{
    if (m_busy) return;
    const SoundDrop drop = m_drop();
    const QString in = m_in->text().trimmed(), name = m_out->text().trimmed();
    if (drop.bandHz.empty()) { m_status->setText(tr_("rcs_e_drop")); return; }
    if (in.isEmpty()) { m_status->setText(tr_("rcs_e_in")); return; }
    // 無いファイルどうしの QFileInfo は「同じ」になるので、先に確かめる
    if (!QFileInfo(in).isFile()) { m_status->setText(tr_("rcs_nofile").arg(in)); return; }
    if (name.isEmpty()) { m_status->setText(tr_("rcs_e_out")); return; }
    // 名前だけなら、元の音と同じフォルダに書く
    const QString out = QDir::cleanPath(QFileInfo(in).absoluteDir().absoluteFilePath(name));
    if (QFileInfo(in) == QFileInfo(out)) { m_status->setText(tr_("rcs_e_same")); return; }
    if (QFileInfo::exists(out) && out != QDir::cleanPath(m_mine)) { m_status->setText(tr_("rcs_e_exists").arg(out)); return; }
    if (m_player) m_player->kill();                  // 書き換えるファイルを再生したままにしない

    struct Done { QString error; double drop_dB = 0, dropA_dB = 0; std::size_t clipped = 0; };
    auto r = std::make_shared<Done>();
    const double gain = m_gain->value();
    const QString silent = tr_("rcs_e_silent");
    m_busy = true;
    m_run->setEnabled(false);
    m_playOut->setEnabled(false);
    m_status->setText(tr_("rcs_busy"));
    QThread *th = createWorker([r, in, out, drop, gain, silent] {
        using namespace acoustics;
        // 例外 (メモリ不足など) をスレッドの外へ漏らさない
        try {
            const AcousticResult<AudioBuffer> x = QtAcousticAdapter::readWav(in);
            if (!x.success()) { r->error = QString::fromStdString(x.message()); return; }
            std::vector<double> g;
            for (double d : drop.drop_dB) g.push_back(-d);
            AcousticResult<AudioBuffer> y = applyBandGain(x.value(), drop.bandHz, g);
            if (!y.success()) { r->error = QString::fromStdString(y.message()); return; }
            if (!std::isfinite(meanLevel_dB(x.value(), false))) { r->error = silent; return; }
            r->drop_dB = meanLevel_dB(x.value(), false) - meanLevel_dB(y.value(), false);
            r->dropA_dB = meanLevel_dB(x.value(), true) - meanLevel_dB(y.value(), true);
            const double k = std::pow(10.0, gain / 20.0);
            for (std::vector<double> &c : y.value().channels)
                for (double &v : c) {
                    v *= k;
                    if (std::fabs(v) > 1.0) ++r->clipped;
                }
            // 壁を通った音はとても小さいので、16 bit では粗くなる
            const AcousticResult<bool> w = QtAcousticAdapter::writeWav(out, y.value(), WavSampleFormat::Pcm24);
            if (!w.success()) r->error = QString::fromStdString(w.message());
        } catch (const std::exception &e) { r->error = QString::fromLocal8Bit(e.what()); }
    });
    connect(th, &QThread::finished, th, &QObject::deleteLater);
    connect(th, &QThread::finished, this, [this, r, out, drop, gain] {
        m_busy = false;
        m_run->setEnabled(true);
        if (!r->error.isEmpty()) {
            m_playOut->setEnabled(!m_written.isEmpty() && m_written != out);
            m_status->setText(tr_("rcs_e_fail").arg(r->error));
            return;
        }
        m_mine = m_written = out;
        m_playOut->setEnabled(true);
        QString t = tr_("rcs_done").arg(out, drop.what, QString::number(r->drop_dB, 'f', 1), QString::number(r->dropA_dB, 'f', 1));
        if (gain > 0.0) t += QLatin1Char('\n') + tr_("rcs_done_gain").arg(gain);
        if (r->clipped) t += QLatin1Char('\n') + tr_("rcs_done_clip").arg(r->clipped);
        t += QLatin1Char('\n') + tr_("rcs_done_note").arg(drop.bandHz.front()).arg(drop.bandHz.back());
        m_status->setText(t);
    });
    th->start();
}

} // namespace ofd
