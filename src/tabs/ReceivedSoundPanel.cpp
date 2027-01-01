// ReceivedSoundPanel.cpp — 壁や囲いを通った後の音
#include "ReceivedSoundPanel.h"
#include "../kernel/ChildProcess.h"

#include "../I18n.h"
#include "../acoustics/core/BandGain.h"
#include "../acoustics/core/RoomTail.h"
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
#include <string>

namespace ofd {

namespace {
void loadStrings()
{
    static bool once = false;
    if (once) return;
    once = true;
    I18n::reg("rcs_hint",
              "上で計算した帯域ごとの下がり方を WAV にかけて、受音側で聞こえる音を作ります。元の音との大きさの差も"
              "そのまま残ります。使えるのは「間仕切壁」「外壁・窓」「ダクト・配管音」「設備機器囲い」「会話プライバシー」です。",
              "Applies the reduction computed above, band by band, to a WAV file to give the sound on the receiving side. "
              "The difference in level from the original is kept. Available for the partition, the facade, the duct, the machine enclosure and speech privacy.");
    I18n::reg("rcs_in", "元の音 (WAV)", "Original sound (WAV)");
    I18n::reg("rcs_out", "受音側の音 (書き出す WAV)", "Received sound (WAV to write)");
    I18n::reg("rcs_browse", "選ぶ…", "Browse…");
    I18n::reg("rcs_filter", "WAV ファイル (*.wav)", "WAV files (*.wav)");
    I18n::reg("rcs_room", "受音室の残響時間", "Reverberation time of the room");
    I18n::reg("rcs_room_tip",
              "受音室の響きを付けます。間仕切壁では、響く部屋ほど大きく聞こえる分 (10 log₁₀(T / 0.5)) も入れます。",
              "Adds the reverberation of the receiving room. For the partition, the level also rises with the reverberation: "
              "10 log₁₀(T / 0.5).");
    I18n::reg("rcs_done_louder", "残響時間を %1 秒から %2 秒に変えたので、下がり方はそれより %3 dB 小さくなっています (上の値に含みます)。",
              "With %2 s instead of %1 s of reverberation, the reduction is %3 dB less (included above).");
    I18n::reg("rcs_done_quieter", "残響時間を %1 秒から %2 秒に変えたので、下がり方はそれより %3 dB 大きくなっています (上の値に含みます)。",
              "With %2 s instead of %1 s of reverberation, the reduction is %3 dB more (included above).");
    I18n::reg("rcs_noise", "暗騒音", "Background noise");
    I18n::reg("rcs_noise_tip",
              "受音室に元からある音を、ピンクノイズで足します。元の音より何 dB 小さいか (A 特性) で決めます。"
              "例: 元の音が 85 dB、暗騒音が 35 dB なら 50。",
              "Adds the sound already present in the receiving room, as pink noise. Give how far it is below the original "
              "(A-weighted): 50 for an original of 85 dB and a background of 35 dB.");
    I18n::reg("rcs_noise_unit", " dB 小さい", " dB lower");
    I18n::reg("rcs_off", "入れない", "None");
    I18n::reg("rcs_gain", "受音側だけ増幅", "Amplify the received sound by");
    I18n::reg("rcs_gain_tip", "小さすぎて聞こえないときに使います。0 dB 以外では、元の音との大きさの差は正しくありません。",
              "For sounds too quiet to hear. Unless this is 0 dB, the difference in level from the original is not right.");
    I18n::reg("rcs_run", "書き出す", "Render");
    I18n::reg("rcs_play_in", "▶ 元の音", "▶ Original");
    I18n::reg("rcs_play_out", "▶ 受音側の音", "▶ Received");
    I18n::reg("rcs_stop", "■ 止める", "■ Stop");
    I18n::reg("rcs_busy", "計算しています…", "Calculating…");
    I18n::reg("rcs_e_drop", "この画面には帯域ごとの下がり方がありません。「間仕切壁」「外壁・窓」「ダクト・配管音」「設備機器囲い」「会話プライバシー」で、入力をそろえてください"
              " (間仕切壁は受音室の寸法と壁の面積が、外壁・窓は「周波数ごとに計算する」を入れることが要ります)。",
              "This page has no reduction per band. Use the partition, the facade, the duct, the machine enclosure or speech privacy with complete inputs "
              "(the partition also needs the receiving room size and the wall area; the facade needs \"Calculate per frequency band\").");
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
    I18n::reg("rcs_over", "受音側の音は、平均で暗騒音より %1 dB 大きいです (A 特性)。",
              "On average the received sound is %1 dB above the background noise (A-weighted).");
    I18n::reg("rcs_under", "受音側の音は、平均で暗騒音より %1 dB 小さいです (A 特性)。",
              "On average the received sound is %1 dB below the background noise (A-weighted).");
    I18n::reg("rcs_done_room", "残響時間 %1 秒の響きを付けました。時間の並びは乱数で作った近似で、初期反射と、周波数による違いはありません。",
              "A reverberation of %1 s was added: a random decay without early reflections and equal at all frequencies.");
    I18n::reg("rcs_done_note",
              "%1〜%2 Hz の外は端の帯域の値を使います。入っていないもの: %3。",
              "Outside %1–%2 Hz the value of the end band is used. Not included: %3.");
    I18n::reg("rcs_no_room", "受音室の響き", "the reverberation of the receiving room");
    I18n::reg("rcs_no_flank", "側路伝搬", "flanking transmission");
    I18n::reg("rcs_no_noise", "暗騒音", "background noise");
    I18n::reg("rcs_and", "、", ", ");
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
    const auto option = [&](const char *label, const char *name, double top, int decimals, double step, const QString &unit) {
        auto *s = new QDoubleSpinBox(this);
        s->setObjectName(QLatin1String(name));
        s->setRange(0.0, top);
        s->setDecimals(decimals);
        s->setSingleStep(step);
        s->setSuffix(unit);
        s->setSpecialValueText(tr_("rcs_off"));      // 0 のとき
        s->setToolTip(tr_((std::string(label) + "_tip").c_str()));
        s->setMaximumWidth(150);
        form->addRow(tr_(label), s);
        return s;
    };
    m_room = option("rcs_room", "rcs_room", acoustics::kLongestTail, 2, 0.1, QStringLiteral(" s"));
    m_noise = option("rcs_noise", "rcs_noise", 140.0, 0, 5.0, tr_("rcs_noise_unit"));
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

    struct Done { QString error; double drop_dB = 0, dropA_dB = 0, above_dB = 0; std::size_t clipped = 0; };
    auto r = std::make_shared<Done>();
    const double gain = m_gain->value(), room = m_room->value(), noise = m_noise->value();
    // 残響時間を決めた下がり方なら、響く部屋ほど大きくなる
    const double louder = room > 0.0 && drop.reverb_s > 0.0 ? 10.0 * std::log10(room / drop.reverb_s) : 0.0;
    const QString silent = tr_("rcs_e_silent");
    m_busy = true;
    m_run->setEnabled(false);
    m_playOut->setEnabled(false);
    m_status->setText(tr_("rcs_busy"));
    QThread *th = createWorker([r, in, out, drop, gain, room, noise, louder, silent] {
        using namespace acoustics;
        // 例外 (メモリ不足など) をスレッドの外へ漏らさない
        try {
            const AcousticResult<AudioBuffer> x = QtAcousticAdapter::readWav(in);
            if (!x.success()) { r->error = QString::fromStdString(x.message()); return; }
            std::vector<double> g;
            for (double d : drop.drop_dB) g.push_back(louder - d);
            AcousticResult<AudioBuffer> y = applyBandGain(x.value(), drop.bandHz, g);
            if (!y.success()) { r->error = QString::fromStdString(y.message()); return; }
            if (!std::isfinite(meanLevel_dB(x.value(), false))) { r->error = silent; return; }
            r->drop_dB = meanLevel_dB(x.value(), false) - meanLevel_dB(y.value(), false);
            r->dropA_dB = meanLevel_dB(x.value(), true) - meanLevel_dB(y.value(), true);
            if (room > 0.0) {
                y = addRoomTail(y.value(), room);
                if (!y.success()) { r->error = QString::fromStdString(y.message()); return; }
            }
            if (noise > 0.0) {
                const AcousticResult<AudioBuffer> hiss = pinkNoise(y.value().sampleRateHz, y.value().sampleCount(), y.value().channelCount());
                if (!hiss.success()) { r->error = QString::fromStdString(hiss.message()); return; }
                const double size = std::pow(10.0, (meanLevel_dB(x.value(), true) - noise - meanLevel_dB(hiss.value(), true)) / 20.0);
                for (std::size_t c = 0; c < y.value().channelCount(); ++c)
                    for (std::size_t i = 0; i < y.value().sampleCount(); ++i) y.value().channels[c][i] += size * hiss.value().channels[c][i];
                r->above_dB = noise - r->dropA_dB;
            }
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
    connect(th, &QThread::finished, this, [this, r, out, drop, gain, room, noise, louder] {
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
        if (room > 0.0) t += QLatin1Char('\n') + tr_("rcs_done_room").arg(room);
        if (louder != 0.0)
            t += QLatin1Char('\n') + tr_(louder > 0.0 ? "rcs_done_louder" : "rcs_done_quieter").arg(drop.reverb_s).arg(room).arg(std::fabs(louder), 0, 'f', 1);
        if (noise > 0.0) t += QLatin1Char('\n') + tr_(r->above_dB < 0.0 ? "rcs_under" : "rcs_over").arg(std::fabs(r->above_dB), 0, 'f', 1);
        QStringList left;
        if (!(room > 0.0)) left << tr_("rcs_no_room");
        left << tr_("rcs_no_flank");
        if (!(noise > 0.0)) left << tr_("rcs_no_noise");
        t += QLatin1Char('\n') + tr_("rcs_done_note").arg(drop.bandHz.front()).arg(drop.bandHz.back()).arg(left.join(tr_("rcs_and")));
        m_status->setText(t);
    });
    th->start();
}

} // namespace ofd
