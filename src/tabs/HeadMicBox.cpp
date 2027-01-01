// HeadMicBox.cpp — ダミーヘッドのマイクの設定
#include "HeadMicBox.h"

#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include "../I18n.h"
#include "../acoustics/core/SpatialRir.h"
#include "AuralRender.h"

namespace ofd {

namespace {
void registerTexts()
{
    static bool done = false;
    if (done) return;
    done = true;
    I18n::reg("hmic_on", "ダミーヘッドのマイクで録った音にする", "Record with dummy-head microphones");
    I18n::reg("hmic_on_tip",
              "両耳の音に、録音用ダミーヘッドのマイクの特性を付けます。初めの値は Neumann KU 100 の公表値です。頭の形は上の「頭のモデル」で"
              "決まります。KU 100 の耳の形まで入れるには、KU 100 で測った SOFA ファイルを選んでください。",
              "Adds the microphones of a recording dummy head to the two-ear sound. The initial values are the published ones of the "
              "Neumann KU 100. The head itself comes from the head model above. To include the ears of the KU 100, choose a SOFA file "
              "measured on one.");
    I18n::reg("hmic_why", "出力が両耳で、RIR を計算するときに使えます。", "Available when the output is two ears and the RIR is calculated.");
    I18n::reg("hmic_flat", "拡散音場で平坦にする", "Flat in a diffuse field");
    I18n::reg("hmic_flat_tip",
              "全方向から来る音の平均が平坦になるように、左右を同じだけ補正します (100 Hz〜16 kHz)。左右の差と、向きによる音色の違いは"
              "残ります。録音用のダミーヘッドと同じ考え方で、ヘッドホンでもスピーカーでも自然な音色に近づきます。",
              "Corrects both ears alike so that sound arriving from all directions is flat on average (100 Hz to 16 kHz). The difference "
              "between the ears and the change of tone with direction stay. Recording dummy heads are made this way; it brings the tone "
              "closer to natural on headphones and loudspeakers.");
    I18n::reg("hmic_level", "音源の大きさ (1 m)", "Source level (1 m)");
    I18n::reg("hmic_level_tip",
              "入力の音全体の平均を、1 m でこの音圧レベルとみなします。雑音との比と、過大入力の判定に使います。書き出す音の大きさは変わりません。"
              "音源を混ぜて鳴らすときは、音源リストのレベルを使います。",
              "The average of the whole input is taken to be this sound pressure level at 1 m. It sets the ratio to the noise and the "
              "overload check, not the loudness of the file. When sources are mixed, the levels in the source list are used.");
    I18n::reg("hmic_noise", "自己雑音", "Self-noise");
    I18n::reg("hmic_noise_tip", "マイクの等価雑音レベル (A 特性)。同じ強さの白色雑音で代えます。0 にすると雑音を足しません。",
              "Equivalent noise level of the microphones (A-weighted), replaced by white noise of the same level. 0 adds no noise.");
    I18n::reg("hmic_most", "最大音圧", "Maximum level");
    I18n::reg("hmic_most_tip", "歪まずに録れる最大の音圧レベル。超えたら知らせますが、音は歪ませません。",
              "The highest level recorded without distortion. Going over it is reported, but the sound is not distorted.");
    I18n::reg("hmic_near", "耳元の音 (ASMR) の設定にする", "Set up close-to-the-ear sound (ASMR)");
    I18n::reg("hmic_near_tip",
              "出力を両耳にし、音源を頭の中心から 20 cm で左右の耳の間を 8 秒で往復させ、1 m で 40 dB (ささやき声くらい) として"
              "ダミーヘッドのマイクで録ります。入れた値は、あとから変えられます。",
              "Sets the output to two ears, moves the source from ear to ear 20 cm from the centre of the head in 8 seconds, and records it "
              "with the dummy head as 40 dB at 1 m (about a whisper). Every value can be changed afterwards.");
    I18n::reg("hmic_near_mix", "音源を混ぜて鳴らすときは使えません。音源ごとの動きで決めてください。",
              "Not available when sources are mixed. Set the motion of each source instead.");
    I18n::reg("hmic_near_wav", "RIR を計算する設定 (受音点の選択) のときに使えます。",
              "Available when the RIR is calculated for a chosen receiver.");
    I18n::reg("hmic_note", "耳に触れる音・こする音は計算できません。", "Sound made by touching or brushing the ears cannot be calculated.");
    I18n::reg("hmic_done", "ダミーヘッドのマイク: 耳での最大は %1 dB (音源を 1 m で %2 dB とみなして)。",
              "Dummy-head microphones: %1 dB at most at the ears (taking the source as %2 dB at 1 m).");
    I18n::reg("hmic_done_noise", " 自己雑音は %1 dB(A)。", " Self-noise: %1 dB(A).");
    I18n::reg("hmic_over", " マイクの最大音圧 %1 dB を超えています。実物では歪みます (この音は歪ませていません)。",
              " This is over the maximum level of %1 dB. Real microphones would distort; this sound is not distorted.");
}
} // namespace

HeadMicBox::HeadMicBox(Project *project, QWidget *parent) : QWidget(parent), m_p(project)
{
    registerTexts();
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    auto *top = new QHBoxLayout();
    m_on = new QCheckBox(I18n::tr("hmic_on"), this);
    m_on->setObjectName(QStringLiteral("headMic"));
    top->addWidget(m_on);
    top->addStretch(1);
    m_near = new QPushButton(I18n::tr("hmic_near"), this);
    m_near->setObjectName(QStringLiteral("headMicNear"));
    top->addWidget(m_near);
    v->addLayout(top);

    m_values = new QWidget(this);
    auto *h = new QHBoxLayout(m_values);
    h->setContentsMargins(0, 0, 0, 0);
    const auto spin = [&](const char *name, const char *label, double lo, double hi, const char *unit) {
        auto *s = new QDoubleSpinBox(m_values);
        s->setObjectName(QString::fromLatin1(name));
        s->setDecimals(1);
        s->setRange(lo, hi);
        s->setSuffix(QString::fromLatin1(unit));
        s->setKeyboardTracking(false);
        s->setToolTip(I18n::tr((QByteArray(label) + "_tip").constData()));
        h->addWidget(new QLabel(I18n::tr(label), m_values));
        h->addWidget(s);
        connect(s, &QDoubleSpinBox::valueChanged, this, [this] { apply(); });
        return s;
    };
    m_level = spin("headMicLevel", "hmic_level", -20.0, 180.0, " dB");
    m_noise = spin("headMicNoise", "hmic_noise", 0.0, 80.0, " dB(A)");
    m_most = spin("headMicMost", "hmic_most", 60.0, 200.0, " dB");
    h->addStretch(1);
    v->addWidget(m_values);
    m_flat = new QCheckBox(I18n::tr("hmic_flat"), this);
    m_flat->setObjectName(QStringLiteral("headMicFlat"));
    m_flat->setToolTip(I18n::tr("hmic_flat_tip"));
    v->addWidget(m_flat);
    m_note = new QLabel(I18n::tr("hmic_note"), this);
    m_note->setWordWrap(true);
    m_note->setStyleSheet(QStringLiteral("color:#7A7A7A; font-size:11px;"));
    v->addWidget(m_note);
    connect(m_on, &QCheckBox::toggled, this, [this] { apply(); });
    connect(m_flat, &QCheckBox::toggled, this, [this] { apply(); });
    connect(m_near, &QPushButton::clicked, this, [this] { nearEars(); });
    refresh(false, false);
}

void HeadMicBox::refresh(bool ears, bool computed)
{
    const AcousticOpts::ImageSource &s = m_p->acoustic().imageSource;
    const AcousticOpts::ImageSource::Microphone &m = s.microphone;
    m_updating = true;
    m_on->setChecked(m.on);
    m_flat->setChecked(m.flat);
    m_level->setValue(m.source_dB);
    m_noise->setValue(m.noise_dBA);
    m_most->setValue(m.most_dB);
    m_updating = false;
    m_on->setEnabled(ears);
    m_on->setToolTip(I18n::tr(ears ? "hmic_on_tip" : "hmic_why"));
    for (QWidget *w : { m_values, static_cast<QWidget *>(m_flat), static_cast<QWidget *>(m_note) }) w->setVisible(ears && m.on);
    m_level->setEnabled(!s.mixSources);
    m_near->setEnabled(computed && !s.mixSources);
    m_near->setToolTip(I18n::tr(s.mixSources ? "hmic_near_mix" : computed ? "hmic_near_tip" : "hmic_near_wav"));
}

void HeadMicBox::apply()
{
    if (m_updating) return;
    AcousticOpts::ImageSource::Microphone &m = m_p->acoustic().imageSource.microphone;
    m.on = m_on->isChecked();
    m.flat = m_flat->isChecked();
    m.source_dB = m_level->value();
    m.noise_dBA = m_noise->value();
    m.most_dB = m_most->value();
    for (QWidget *w : { m_values, static_cast<QWidget *>(m_flat), static_cast<QWidget *>(m_note) }) w->setVisible(m.on);
    m_p->touch();
}

void HeadMicBox::nearEars()
{
    AcousticOpts::ImageSource &s = m_p->acoustic().imageSource;
    s.format = int(acoustics::SpatialFormat::Binaural);
    s.faceSource = false;                             // 音源は動くので、正面は方位で決める
    SourceMotion &m = s.motion;
    m.kind = SourceMotion::Swing;
    m.radius_m = 0.2;
    m.period_s = 8.0;
    m.height_m = 0.0;
    m.start_deg = 0.0;
    s.microphone = AcousticOpts::ImageSource::Microphone();
    s.microphone.on = true;
    s.microphone.source_dB = 40.0;
    m_p->touch();
    emit presetApplied();
}

QString HeadMicBox::resultText(const AuralRenderResult &r, const AcousticOpts::ImageSource::Microphone &m)
{
    QString text = I18n::tr("hmic_done").arg(QString::number(r.earPeak_dB, 'f', 1), QString::number(r.sourceLevel_dB, 'f', 1));
    if (m.noise_dBA > 0.0) text += I18n::tr("hmic_done_noise").arg(QString::number(m.noise_dBA, 'f', 1));
    if (r.earPeak_dB > m.most_dB) text += I18n::tr("hmic_over").arg(QString::number(m.most_dB, 'f', 1));
    return text;
}

} // namespace ofd
