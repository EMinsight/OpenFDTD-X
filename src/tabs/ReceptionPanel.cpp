// ReceptionPanel.cpp — 射線の到達から作る受信波形
#include "ReceptionPanel.h"

#include "../I18n.h"
#include "../acoustics/io/WavWriter.h"
#include "../core/Project.h"
#include "../kernel/BellhopSweep.h"
#include "../widgets/MiniPlot.h"

#include <QComboBox>
#include <QDateTime>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStandardItemModel>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

using namespace ofd;
using acoustics::ChannelInput;
using acoustics::ChannelPath;
using acoustics::ChannelPulse;
using acoustics::ChannelRun;

namespace {

const int kRows = 12;                              // 表に出す経路
const int kPoints = 1500;                          // 図の横の点数

const bool s_i18n = [] {
    I18n::reg("uwr_intro",
        "受波器に届く音の経路 (射線の到達) から、受信波形を作ります。経路ごとの遅延・拡がり・反射の位相を、"
        "下の帯域の全部の周波数に当てはめて足し合わせます。海水の吸収は、周波数ごとに式で直します。",
        "The received waveform is built from the sound paths (ray arrivals) that reach the receiver. The delay, spreading "
        "and reflection phase of every path are applied to all frequencies of the band below and added up. Sea-water "
        "absorption is corrected for each frequency by formula.");
    I18n::reg("uwr_source", "到達の出どころ", "Arrivals from");
    I18n::reg("uwr_src_one", "この受波器だけを BELLHOP で計算", "BELLHOP run for this receiver only");
    I18n::reg("uwr_src_file", "直前の計算の到達ファイル (.arr)", "Arrival file (.arr) of the last run");
    I18n::reg("uwr_src_tip", "到達ファイルは「計算モード」を「到達時間」にして計算すると作られます。受波器はその格子の、もっとも近い点になります。",
              "The arrival file is made by a run with Run mode set to Arrivals. The receiver is then the nearest point of its grid.");
    I18n::reg("uwr_depth", "受波器の深度", "Receiver depth");
    I18n::reg("uwr_range", "受波器の距離", "Receiver range");
    I18n::reg("uwr_band", "帯域 (下限・上限)", "Band (low, high)");
    I18n::reg("uwr_auto", "自動", "Automatic");
    I18n::reg("uwr_pulse", "送信波形", "Transmitted pulse");
    I18n::reg("uwr_p_none", "なし (インパルス応答だけ)", "None (impulse response only)");
    I18n::reg("uwr_p_tone", "単一周波数のバースト", "Tone burst");
    I18n::reg("uwr_p_chirp", "周波数掃引 (下限から上限へ)", "Frequency sweep (low to high)");
    I18n::reg("uwr_ms", "送信波形の長さ", "Pulse length");
    I18n::reg("uwr_runs", "計算する周波数の数", "Number of frequencies to run");
    I18n::reg("uwr_fs", "標本化周波数", "Sample rate");
    I18n::reg("uwr_run", "この受波器の到達を計算", "Compute the arrivals at this receiver");
    I18n::reg("uwr_stop", "中止", "Stop");
    I18n::reg("uwr_running", "BELLHOP で計算中… %1 / %2", "Running BELLHOP… %1 / %2");
    I18n::reg("uwr_values", "この設定では: 深度 %1 m、距離 %2 km、帯域 %3〜%4 kHz、標本化周波数 %5 kHz、計算する周波数 %6 個。",
              "With these settings: depth %1 m, range %2 km, band %3 to %4 kHz, sample rate %5 kHz, %6 frequencies to run.");
    I18n::reg("uwr_varies",
        "海面の粗さやガウスビームの幅のために、経路の振幅が周波数で変わる設定です。複数の周波数で計算し、間を補います。",
        "The amplitude of the paths depends on frequency here, because of the sea-surface roughness or the width of Gaussian "
        "beams. Several frequencies are run and interpolated.");
    I18n::reg("uwr_varies_one",
        "海面の粗さやガウスビームの幅のために、経路の振幅が周波数で変わる設定ですが、1 つの周波数の計算で代表させています。",
        "The amplitude of the paths depends on frequency here, because of the sea-surface roughness or the width of Gaussian "
        "beams, but a single frequency represents the whole band.");
    I18n::reg("uwr_nokernel", "BELLHOP (bellhopcxx) が見つかりません。ツールの「カーネルパスの設定…」で場所を指定してください。",
              "BELLHOP (bellhopcxx) was not found. Set its location with Kernel paths… in the Tools menu.");
    I18n::reg("uwr_idle", "まだ計算していません。", "Not computed yet.");
    I18n::reg("uwr_stale", "設定が変わりました。もう一度計算してください。", "The settings have changed. Compute again.");
    I18n::reg("uwr_failed", "計算できませんでした: %1", "The computation failed: %1");
    I18n::reg("uwr_none", "この受波器には音が届いていません。別の深度か距離を選んでください。",
              "No sound reaches this receiver. Choose another depth or range.");
    I18n::reg("uwr_bad_band", "帯域の下限は上限より小さくしてください。", "The lower end of the band must be below the upper end.");
    I18n::reg("uwr_bad_fs", "標本化周波数は、帯域の上限の 2.5 倍以上にしてください。",
              "The sample rate must be at least 2.5 times the upper end of the band.");
    I18n::reg("uwr_bad_long", "到達が多いか、時間が長すぎて波形を作れません。帯域を狭くするか、標本化周波数を下げてください。",
              "There are too many arrivals, or the time is too long. Narrow the band or lower the sample rate.");
    I18n::reg("uwr_done",
        "深度 %1 m、距離 %2 km、%3 kHz: 経路 %4 本。最初の到達は送信の %5 s 後です。\n"
        "伝搬損失は %6 dB (干渉を含む)、%7 dB (エネルギーの和)。音源レベル %8 dB のとき、受信レベルは %9 dB (エネルギーの和) です。",
        "Depth %1 m, range %2 km, %3 kHz: %4 paths. The first one arrives %5 s after transmission.\n"
        "Transmission loss: %6 dB (with interference), %7 dB (energy sum). For a source level of %8 dB the received level is "
        "%9 dB (energy sum).");
    I18n::reg("uwr_spread", "遅延の広がり (標準偏差) は %1 ms、最初の到達からの平均の遅れは %2 ms です。",
              "Delay spread (standard deviation) %1 ms, mean delay after the first arrival %2 ms.");
    I18n::reg("uwr_absorb_on", "海水の吸収を含みます。", "Sea-water absorption is included.");
    I18n::reg("uwr_absorb_off", "海水の吸収は入っていません (「伝搬損失」の「吸収損失 (Thorp)」で選べます)。",
              "Sea-water absorption is not included (choose Absorption loss (Thorp) under Transmission loss).");
    I18n::reg("uwr_c_delay", "遅れ [ms]", "Delay [ms]");
    I18n::reg("uwr_c_loss", "損失 [dB]", "Loss [dB]");
    I18n::reg("uwr_c_launch", "射出角 [°]", "Launch angle [deg]");
    I18n::reg("uwr_c_arrive", "到来角 [°]", "Arrival angle [deg]");
    I18n::reg("uwr_c_surface", "海面の反射", "Surface bounces");
    I18n::reg("uwr_c_bottom", "海底の反射", "Bottom bounces");
    I18n::reg("uwr_table",
        "表は、損失の小さい順に %1 本までを、届く順に並べています。角度は水平が 0 で、下向きが正です。"
        "図のレベルと音圧は、音源から 1 m の音圧を 0 dB、1 とした値です。",
        "The table lists up to %1 paths with the least loss, in order of arrival. Angles are from the horizontal, positive "
        "downwards. Levels and pressures in the plots are relative to the pressure at 1 m from the source (0 dB, 1).");
    I18n::reg("uwr_x", "最初の到達からの時間 [ms]", "Time after the first arrival [ms]");
    I18n::reg("uwr_y_db", "レベル [dB]", "Level [dB]");
    I18n::reg("uwr_y_lin", "音圧 (相対値)", "Pressure (relative)");
    I18n::reg("uwr_y_ir", "インパルス応答", "Impulse response");
    I18n::reg("uwr_show", "図の種類", "Plot");
    I18n::reg("uwr_s_wave", "波形", "Waveform");
    I18n::reg("uwr_s_env", "包絡のレベル", "Envelope level");
    I18n::reg("uwr_s_comp", "整合フィルターの出力のレベル (パルス圧縮)", "Matched-filter output level (pulse compression)");
    I18n::reg("uwr_save_ir", "インパルス応答を WAV で保存…", "Save the impulse response as WAV…");
    I18n::reg("uwr_save_rx", "受信波形を WAV で保存…", "Save the received waveform as WAV…");
    I18n::reg("uwr_saved",
        "%1 に保存しました (%2 s、%3 Hz)。最大値が 1 になるようにそろえてあり、1 は音源から 1 m の音圧の %4 倍です。"
        "最初の到達は %5 ms の位置です。",
        "Saved %1 (%2 s at %3 Hz). It is scaled so that the peak is 1, and 1 stands for %4 times the pressure at 1 m from "
        "the source. The first arrival is at %5 ms.");
    I18n::reg("uwr_saved_ir",
        "%1 に保存しました (%2 s、%3 Hz)。最大値が 1 になるようにそろえてあります。最初の到達は %5 ms の位置です。"
        "音響編集・解析タブの畳み込みに使えます。",
        "Saved %1 (%2 s at %3 Hz). It is scaled so that the peak is 1. The first arrival is at %5 ms. It can be used for "
        "convolution on the Audio editing tab.");
    I18n::reg("uwr_save_ng", "保存できませんでした: %1", "Could not be saved: %1");
    return true;
}();

QLabel *note(QWidget *parent)
{
    auto *l = new QLabel(parent);
    l->setWordWrap(true);
    l->setStyleSheet(QStringLiteral("color:#666;font-size:11px;"));
    return l;
}

} // namespace

ReceptionPanel::ReceptionPanel(Project *project, QWidget *parent)
    : QWidget(parent), m_p(project), m_sweep(new BellhopSweep(this))
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    auto *intro = note(this);
    intro->setText(I18n::tr("uwr_intro"));
    v->addWidget(intro);

    auto *f = new QFormLayout();
    f->setHorizontalSpacing(8);
    f->setVerticalSpacing(4);
    m_source = new QComboBox(this);
    m_source->setObjectName("uwr_source");
    m_source->addItems({ I18n::tr("uwr_src_one"), I18n::tr("uwr_src_file") });
    m_source->setToolTip(I18n::tr("uwr_src_tip"));
    f->addRow(I18n::tr("uwr_source"), m_source);
    const auto spin = [this](const char *name, double max, int decimals, const QString &unit) {
        auto *s = new QDoubleSpinBox(this);
        s->setObjectName(name);
        s->setRange(0.0, max);
        s->setDecimals(decimals);
        s->setSuffix(QLatin1Char(' ') + unit);
        s->setSpecialValueText(I18n::tr("uwr_auto"));
        s->setKeyboardTracking(false);
        connect(s, &QDoubleSpinBox::valueChanged, this, &ReceptionPanel::apply);
        return s;
    };
    m_depth = spin("uwr_depth", 12000, 1, "m");
    m_range = spin("uwr_range", 20000, 3, "km");
    m_low = spin("uwr_low", 1000, 3, "kHz");
    m_high = spin("uwr_high", 1000, 3, "kHz");
    f->addRow(I18n::tr("uwr_depth"), m_depth);
    f->addRow(I18n::tr("uwr_range"), m_range);
    auto *band = new QHBoxLayout();
    band->addWidget(m_low);
    band->addWidget(m_high);
    f->addRow(I18n::tr("uwr_band"), band);
    m_pulse = new QComboBox(this);
    m_pulse->setObjectName("uwr_pulse");
    m_pulse->addItems({ I18n::tr("uwr_p_none"), I18n::tr("uwr_p_tone"), I18n::tr("uwr_p_chirp") });
    f->addRow(I18n::tr("uwr_pulse"), m_pulse);
    m_ms = spin("uwr_ms", 10000, 2, "ms");
    m_ms->setSpecialValueText(QString());
    m_ms->setMinimum(0.01);
    f->addRow(I18n::tr("uwr_ms"), m_ms);
    m_runCount = new QComboBox(this);
    m_runCount->setObjectName("uwr_runs");
    m_runCount->addItem(I18n::tr("uwr_auto"), 0);
    for (int n : { 1, 3, 5, 9, 17, 33 }) m_runCount->addItem(QString::number(n), n);
    f->addRow(I18n::tr("uwr_runs"), m_runCount);
    m_rate = new QComboBox(this);
    m_rate->setObjectName("uwr_fs");
    m_rate->addItem(I18n::tr("uwr_auto"), 0);
    for (int fs : { 8000, 24000, 44100, 48000, 96000, 192000, 384000, 768000 })
        m_rate->addItem(QStringLiteral("%1 Hz").arg(fs), fs);
    f->addRow(I18n::tr("uwr_fs"), m_rate);
    v->addLayout(f);
    m_auto = note(this);
    m_auto->setObjectName("uwr_auto_note");
    v->addWidget(m_auto);

    auto *row = new QHBoxLayout();
    m_run = new QPushButton(I18n::tr("uwr_run"), this);
    m_run->setObjectName("uwr_run");
    row->addWidget(m_run);
    row->addStretch(1);
    v->addLayout(row);
    m_status = new QLabel(I18n::tr("uwr_idle"), this);
    m_status->setObjectName("uwr_status");
    m_status->setWordWrap(true);
    v->addWidget(m_status);

    m_paths = new MiniPlot(this);
    m_paths->setImpulseMode(true);
    m_paths->setXMargin(0.03);
    m_paths->setMinimumHeight(150);
    v->addWidget(m_paths);
    m_table = new QTableWidget(0, 6, this);
    m_table->setObjectName("uwr_table");
    m_table->setHorizontalHeaderLabels({ I18n::tr("uwr_c_delay"), I18n::tr("uwr_c_loss"), I18n::tr("uwr_c_launch"),
                                         I18n::tr("uwr_c_arrive"), I18n::tr("uwr_c_surface"), I18n::tr("uwr_c_bottom") });
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_table->verticalHeader()->hide();
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    v->addWidget(m_table);
    m_tableNote = note(this);
    m_tableNote->setText(I18n::tr("uwr_table").arg(kRows));
    v->addWidget(m_tableNote);

    auto *showRow = new QHBoxLayout();
    showRow->addWidget(new QLabel(I18n::tr("uwr_show"), this));
    m_show = new QComboBox(this);
    m_show->setObjectName("uwr_show");
    m_show->addItems({ I18n::tr("uwr_s_wave"), I18n::tr("uwr_s_env"), I18n::tr("uwr_s_comp") });
    m_show->setCurrentIndex(1);
    showRow->addWidget(m_show, 1);
    v->addLayout(showRow);
    m_plot = new MiniPlot(this);
    m_plot->setObjectName("uwr_plot");
    m_plot->setMinimumHeight(190);
    v->addWidget(m_plot);
    auto *save = new QHBoxLayout();
    m_saveIr = new QPushButton(I18n::tr("uwr_save_ir"), this);
    m_saveIr->setObjectName("uwr_save_ir");
    m_saveRx = new QPushButton(I18n::tr("uwr_save_rx"), this);
    m_saveRx->setObjectName("uwr_save_rx");
    save->addWidget(m_saveIr);
    save->addWidget(m_saveRx);
    save->addStretch(1);
    v->addLayout(save);
    m_saved = note(this);
    m_saved->setObjectName("uwr_saved");
    v->addWidget(m_saved);

    for (QComboBox *c : { m_pulse, m_runCount, m_rate }) connect(c, &QComboBox::currentIndexChanged, this, &ReceptionPanel::apply);
    connect(m_source, &QComboBox::currentIndexChanged, this, [this] {
        if (m_updating) return;
        m_sweep->cancel();
        clear(I18n::tr("uwr_idle"));
        if (useFile()) readFile();
        updateState();
    });
    connect(m_show, &QComboBox::currentIndexChanged, this, &ReceptionPanel::showPlot);
    connect(m_run, &QPushButton::clicked, this, &ReceptionPanel::start);
    connect(m_saveIr, &QPushButton::clicked, this, [this] { exportDialog(false); });
    connect(m_saveRx, &QPushButton::clicked, this, [this] { exportDialog(true); });
    connect(m_sweep, &BellhopSweep::progress, this, [this] {
        m_status->setText(I18n::tr("uwr_running").arg(m_sweep->done()).arg(m_sweep->total()));
    });
    connect(m_sweep, &BellhopSweep::finished, this, [this](bool ok) {
        if (ok) {
            m_runs = m_sweep->runs();
            m_fromFile = false;
            compute();
        } else {
            clear(I18n::tr("uwr_failed").arg(m_sweep->error()));
        }
        updateState();
    });
    connect(m_p, &Project::changed, this, &ReceptionPanel::projectChanged);
    connect(m_p, &Project::loaded, this, [this] {      // 前のプロジェクトの結果は残さない
        m_sweep->cancel();
        m_arrPath.clear();
        clear(I18n::tr("uwr_idle"));
        refresh();
    });
    clear(I18n::tr("uwr_idle"));
    refresh();
}

ReceptionPanel::~ReceptionPanel() = default;

bool ReceptionPanel::useFile() const { return m_source->currentIndex() == 1 && !m_arrPath.isEmpty(); }

ReceptionPanel::Settings ReceptionPanel::settings() const
{
    const UnderwaterOpts &u = m_p->underwater();
    Settings s;
    s.receiver.depth_m = u.rxDepth_m > 0.0 ? u.rxDepth_m : BellhopIO::sourceDepth(u);
    s.receiver.range_km = u.rxRange_km > 0.0 ? u.rxRange_km : u.rangeMax_km;
    if (!useFile()) s.receiver.depth_m = std::min(s.receiver.depth_m, BellhopIO::bottomDepth(u));
    s.center_Hz = useFile() ? m_arr.freqHz : u.sonarFreq_kHz * 1000.0;
    s.low_Hz = u.rxLow_kHz > 0.0 ? u.rxLow_kHz * 1000.0 : 0.75 * s.center_Hz;
    s.high_Hz = u.rxHigh_kHz > 0.0 ? u.rxHigh_kHz * 1000.0 : 1.25 * s.center_Hz;
    s.sampleRate_Hz = u.rxSampleRate;
    if (!(s.sampleRate_Hz > 0.0))
        for (s.sampleRate_Hz = 48000.0; s.sampleRate_Hz < 2.5 * s.high_Hz && s.sampleRate_Hz < 6.0e6;) s.sampleRate_Hz *= 2.0;
    if (useFile()) return s;
    // 自動: 振幅が周波数で変わるときは、1 オクターブに 4 つの刻み
    s.runs = u.rxRuns;
    if (s.runs <= 0)
        s.runs = BellhopSweep::amplitudeVaries(u) && s.high_Hz > s.low_Hz
                     ? qBound(3, int(std::ceil(4.0 * std::log2(s.high_Hz / s.low_Hz))) + 1, 33) : 1;
    return s;
}

QString ReceptionPanel::key() const
{
    UnderwaterOpts u = m_p->underwater();
    u.runMode = QStringLiteral("arrivals");
    const Settings s = settings();
    QString text = BellhopIO::envText(u, &s.receiver) + BellhopIO::btyText(u) + BellhopIO::sbpText(u);
    if (s.runs > 1) text += QStringLiteral("%1 %2 %3").arg(s.runs).arg(s.low_Hz).arg(s.high_Hz);
    return text;
}

void ReceptionPanel::refresh()
{
    m_updating = true;
    const UnderwaterOpts &u = m_p->underwater();
    m_depth->setValue(u.rxDepth_m);
    m_range->setValue(u.rxRange_km);
    m_low->setValue(u.rxLow_kHz);
    m_high->setValue(u.rxHigh_kHz);
    m_pulse->setCurrentIndex(u.rxPulse);
    m_ms->setValue(u.rxPulse_ms);
    const auto pick = [](QComboBox *c, int v) {
        int i = c->findData(v);
        if (i < 0) { c->addItem(QString::number(v), v); i = c->count() - 1; }
        c->setCurrentIndex(i);
    };
    pick(m_runCount, u.rxRuns);
    pick(m_rate, u.rxSampleRate);
    m_updating = false;
    projectChanged();
}

void ReceptionPanel::apply()
{
    if (m_updating) return;
    UnderwaterOpts &u = m_p->underwater();
    u.rxDepth_m = m_depth->value();
    u.rxRange_km = m_range->value();
    u.rxLow_kHz = m_low->value();
    u.rxHigh_kHz = m_high->value();
    u.rxPulse = m_pulse->currentIndex();
    u.rxPulse_ms = m_ms->value();
    u.rxRuns = m_runCount->currentData().toInt();
    u.rxSampleRate = m_rate->currentData().toInt();
    m_p->touch();                                  // changed() から projectChanged() へ来る
}

void ReceptionPanel::projectChanged()
{
    if (m_updating) return;
    if (useFile()) {
        readFile();
    } else if ((!m_runs.empty() || m_sweep->running()) && key() != m_key) {
        m_sweep->cancel();
        clear(I18n::tr("uwr_stale"));
    } else if (!m_runs.empty()) {
        compute();                                 // 帯域や送信波形だけの変更は、計算し直さなくてよい
    }
    updateState();
}

void ReceptionPanel::updateState()
{
    const UnderwaterOpts &u = m_p->underwater();
    const Settings s = settings();
    auto *model = qobject_cast<QStandardItemModel *>(m_source->model());
    model->item(1)->setEnabled(!m_arrPath.isEmpty());
    if (m_arrPath.isEmpty() && m_source->currentIndex() == 1) {
        const QSignalBlocker b(m_source);
        m_source->setCurrentIndex(0);
    }
    m_ms->setEnabled(u.rxPulse != 0);
    m_runCount->setEnabled(!useFile());
    QString text = I18n::tr("uwr_values").arg(s.receiver.depth_m, 0, 'g', 6).arg(s.receiver.range_km, 0, 'g', 6)
                       .arg(s.low_Hz / 1000.0, 0, 'g', 4).arg(s.high_Hz / 1000.0, 0, 'g', 4)
                       .arg(s.sampleRate_Hz / 1000.0, 0, 'g', 6).arg(s.runs);
    if (useFile() ? m_arrVaries : BellhopSweep::amplitudeVaries(u))
        text += QLatin1Char('\n') + I18n::tr(s.runs > 1 ? "uwr_varies" : "uwr_varies_one");
    m_auto->setText(text);
    m_run->setVisible(!useFile());
    m_run->setText(I18n::tr(m_sweep->running() ? "uwr_stop" : "uwr_run"));
    m_saveIr->setEnabled(hasResult());
    m_saveRx->setEnabled(!m_out.received.empty());
}

void ReceptionPanel::setArrivals(const QString &path)
{
    m_arrPath.clear();
    QString err;
    if (!path.isEmpty() && QFileInfo::exists(path)) {
        if (ArrReader::readHeader(path, m_arr, &err)) m_arrPath = path;
    }
    if (m_arrPath.isEmpty()) {
        if (m_fromFile || m_source->currentIndex() == 1) clear(err.isEmpty() ? I18n::tr("uwr_idle") : I18n::tr("uwr_failed").arg(err));
        updateState();
        return;
    }
    m_arrVaries = BellhopSweep::amplitudeVaries(m_p->underwater());
    m_sweep->cancel();
    {
        const QSignalBlocker b(m_source);
        m_source->setCurrentIndex(1);
    }
    readFile();
    updateState();
}

void ReceptionPanel::readFile()
{
    const Settings s = settings();
    const auto nearest = [](const QVector<double> &v, double x) {
        int best = 0;
        for (int i = 1; i < v.size(); ++i)
            if (std::fabs(v[i] - x) < std::fabs(v[best] - x)) best = i;
        return best;
    };
    const int iz = nearest(m_arr.rz, s.receiver.depth_m), ir = nearest(m_arr.rr, s.receiver.range_km * 1000.0);
    const QString key = QStringLiteral("%1 %2 %3 %4").arg(m_arrPath).arg(iz).arg(ir)
                            .arg(QFileInfo(m_arrPath).lastModified().toMSecsSinceEpoch());
    if (!m_fromFile || key != m_key || m_runs.empty()) {
        QVector<ArrArrival> arrivals;
        QString err;
        ArrHeader header;
        if (!ArrReader::readArrivals(m_arrPath, iz, ir, header, arrivals, &err)) return clear(I18n::tr("uwr_failed").arg(err));
        m_runs = { ArrReader::channelRun(header, arrivals) };
        m_fromFile = true;
        m_key = key;
        m_at = { header.rz.value(iz), header.rr.value(ir) / 1000.0 };
    }
    compute();
}

void ReceptionPanel::start()
{
    if (m_sweep->running()) {
        m_sweep->cancel();
        clear(I18n::tr("uwr_idle"));
        return updateState();
    }
    const Settings s = settings();
    if (!(s.high_Hz > s.low_Hz)) return clear(I18n::tr("uwr_bad_band"));
    if (BellhopSweep::program().isEmpty()) return clear(I18n::tr("uwr_nokernel"));
    clear(QString());
    QVector<double> freqs = BellhopSweep::frequencies(s.low_Hz, s.high_Hz, s.runs);
    if (s.runs == 1 && s.center_Hz >= s.low_Hz && s.center_Hz <= s.high_Hz) freqs = { s.center_Hz };
    m_key = key();
    m_at = s.receiver;
    m_status->setText(I18n::tr("uwr_running").arg(0).arg(freqs.size()));
    if (!m_sweep->start(m_p->underwater(), s.receiver, freqs)) clear(I18n::tr("uwr_failed").arg(m_sweep->error()));
    updateState();
}

void ReceptionPanel::clear(const QString &status)
{
    m_runs.clear();
    m_out = acoustics::ChannelOutput();
    m_summary = acoustics::ChannelSummary();
    m_table->setRowCount(0);
    m_table->hide();
    m_tableNote->hide();
    m_paths->hide();
    m_saved->hide();
    m_status->setText(status);
    showPlot();
    m_saveIr->setEnabled(false);
    m_saveRx->setEnabled(false);
}

void ReceptionPanel::compute()
{
    const std::vector<ChannelRun> runs = m_runs;
    const Settings s = settings();
    const UnderwaterOpts &u = m_p->underwater();
    const auto fail = [&](const char *key) {
        clear(I18n::tr(key));
        m_runs = runs;                             // 設定を直せば、そのまま作れる
    };
    if (!(s.high_Hz > s.low_Hz)) return fail("uwr_bad_band");
    if (s.sampleRate_Hz < 2.5 * s.high_Hz) return fail("uwr_bad_fs");
    // 指標は、中心の周波数にいちばん近い計算から出す
    const ChannelRun *mid = &runs.front();
    for (const ChannelRun &r : runs)
        if (std::fabs(std::log(r.freq_Hz / s.center_Hz)) < std::fabs(std::log(mid->freq_Hz / s.center_Hz))) mid = &r;
    const acoustics::ChannelSummary summary = acoustics::summarizeChannel(*mid);
    if (summary.paths.empty()) return fail("uwr_none");

    ChannelInput in;
    in.runs = runs;
    in.sampleRate_Hz = s.sampleRate_Hz;
    in.low_Hz = s.low_Hz;
    in.high_Hz = s.high_Hz;
    in.pulse = u.rxPulse == 1 ? ChannelPulse::Tone : u.rxPulse == 2 ? ChannelPulse::Chirp : ChannelPulse::Impulse;
    in.pulse_s = u.rxPulse_ms / 1000.0;
    in.tone_Hz = s.center_Hz >= s.low_Hz && s.center_Hz <= s.high_Hz ? s.center_Hz : std::sqrt(s.low_Hz * s.high_Hz);
    auto out = acoustics::synthesizeChannel(in);
    if (!out.success()) return fail("uwr_bad_long");
    m_out = out.value();
    m_summary = summary;
    m_fs = s.sampleRate_Hz;
    m_ring = summary.first_s - m_out.start_s - (in.pulse == ChannelPulse::Impulse ? 0.0 : in.pulse_s);

    bool absorbed = false;
    for (const ChannelPath &p : mid->paths) absorbed = absorbed || p.loss_np > 0.0;
    const double level = u.sonarSL_dB - summary.tlIncoherent_dB;
    m_status->setText(I18n::tr("uwr_done").arg(m_at.depth_m, 0, 'g', 6).arg(m_at.range_km, 0, 'g', 6)
                          .arg(summary.freq_Hz / 1000.0, 0, 'g', 5).arg(summary.paths.size()).arg(summary.first_s, 0, 'f', 4)
                          .arg(summary.tlCoherent_dB, 0, 'f', 1).arg(summary.tlIncoherent_dB, 0, 'f', 1)
                          .arg(u.sonarSL_dB, 0, 'f', 1).arg(level, 0, 'f', 1)
                      + QLatin1Char('\n')
                      + I18n::tr("uwr_spread").arg(summary.rmsSpread_s * 1000.0, 0, 'f', 2).arg(summary.meanExcess_s * 1000.0, 0, 'f', 2)
                      + QLatin1Char('\n') + I18n::tr(absorbed ? "uwr_absorb_on" : "uwr_absorb_off"));

    const auto delay = [&](const ChannelPath &p) { return (p.delay_s - summary.first_s) * 1000.0; };
    const auto loss = [](const ChannelPath &p) { return -20.0 * std::log10(p.amplitude); };
    std::vector<ChannelPath> best = summary.paths;
    std::sort(best.begin(), best.end(), [](const ChannelPath &a, const ChannelPath &b) { return a.amplitude > b.amplitude; });
    const double top = -loss(best.front());
    if (best.size() > std::size_t(kRows)) best.resize(std::size_t(kRows));
    std::sort(best.begin(), best.end(), [](const ChannelPath &a, const ChannelPath &b) { return a.delay_s < b.delay_s; });
    m_table->setRowCount(int(best.size()));
    for (int r = 0; r < int(best.size()); ++r) {
        const ChannelPath &p = best[std::size_t(r)];
        const QString cells[] = { QString::number(delay(p), 'f', 3), QString::number(loss(p), 'f', 1), QString::number(p.launch_deg, 'f', 2),
                                  QString::number(p.arrival_deg, 'f', 2), QString::number(p.surface), QString::number(p.bottom) };
        for (int c = 0; c < 6; ++c) {
            auto *it = new QTableWidgetItem(cells[c]);
            it->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_table->setItem(r, c, it);
        }
    }
    const int row = m_table->fontMetrics().height() + 6;
    m_table->verticalHeader()->setMinimumSectionSize(row);
    for (int r = 0; r < m_table->rowCount(); ++r) m_table->setRowHeight(r, row);
    m_table->setFixedHeight(m_table->horizontalHeader()->sizeHint().height() + 4 + row * m_table->rowCount());
    m_table->show();
    m_tableNote->show();
    MiniSeries stems;
    for (const ChannelPath &p : summary.paths)
        if (-loss(p) > top - 60.0) stems.pts << QPointF(delay(p), -loss(p));
    m_paths->setSeries({ stems });
    m_paths->setYRange(std::floor((top - 60.0) / 10.0) * 10.0, std::ceil(top / 10.0) * 10.0);
    m_paths->setLabels(I18n::tr("uwr_x"), I18n::tr("uwr_y_db"));
    m_paths->show();
    m_saved->hide();
    showPlot();
}

void ReceptionPanel::showPlot()
{
    auto *model = qobject_cast<QStandardItemModel *>(m_show->model());
    model->item(2)->setEnabled(!m_out.compressed.empty());
    if (m_out.compressed.empty() && m_show->currentIndex() == 2) {
        const QSignalBlocker b(m_show);
        m_show->setCurrentIndex(1);
    }
    m_plot->setVisible(hasResult());
    m_show->setEnabled(hasResult());
    if (!hasResult()) return;
    const int what = m_show->currentIndex();
    const std::vector<double> &v = what == 2 ? m_out.compressed : what == 1 ? m_out.envelope
                                   : m_out.received.empty() ? m_out.impulse : m_out.received;
    const double origin = m_out.start_s - m_summary.first_s;
    // 圧縮後の出力だけは、最初の到達より前にパルスの長さの尾がある
    const std::size_t skip = what == 2 ? 0 : std::size_t(std::max(0.0, (-origin - m_ring) * m_fs));
    const std::size_t count = v.size() - std::min(v.size(), skip), step = std::max<std::size_t>(1, count / kPoints);
    MiniSeries line;
    double top = -300.0;
    for (std::size_t i = skip; i < v.size(); i += step) {
        const auto from = v.begin() + std::ptrdiff_t(i), to = v.begin() + std::ptrdiff_t(std::min(v.size(), i + step));
        const double x = (origin + double(i) / m_fs) * 1000.0;
        const double hi = *std::max_element(from, to);
        if (what == 0) {
            line.pts << QPointF(x, *std::min_element(from, to)) << QPointF(x, hi);
        } else {
            const double db = 20.0 * std::log10(std::max(hi, 1e-15));
            line.pts << QPointF(x, db);
            top = std::max(top, db);
        }
    }
    if (what == 0) {
        m_plot->clearYRange();
    } else {
        const double hi = std::ceil(top / 10.0) * 10.0, lo = hi - 70.0;
        for (QPointF &p : line.pts) p.setY(std::max(p.y(), lo));
        m_plot->setYRange(lo, hi);
    }
    m_plot->setSeries({ line });
    m_plot->setLabels(I18n::tr("uwr_x"), I18n::tr(what != 0 ? "uwr_y_db" : m_out.received.empty() ? "uwr_y_ir" : "uwr_y_lin"));
}

void ReceptionPanel::exportDialog(bool received)
{
    const QString dir = m_p->filePath().isEmpty() ? QString() : QFileInfo(m_p->filePath()).path() + QLatin1Char('/');
    const QString name = QStringLiteral("%1_%2_z%3m_r%4km.wav").arg(BellhopIO::caseName(*m_p), received ? "rx" : "ir")
                             .arg(m_at.depth_m, 0, 'g', 6).arg(m_at.range_km, 0, 'g', 6);
    const QString path = QFileDialog::getSaveFileName(this, I18n::tr(received ? "uwr_save_rx" : "uwr_save_ir"), dir + name, "WAV (*.wav)");
    if (!path.isEmpty()) exportWav(path, received);
}

bool ReceptionPanel::exportWav(const QString &path, bool received)
{
    const std::vector<double> &v = received ? m_out.received : m_out.impulse;
    if (v.empty()) return false;
    // 最初の到達の前は、帯域を絞った尾の分だけ残す
    const double before = m_summary.first_s - m_out.start_s;
    const std::size_t skip = std::min(v.size() - 1, std::size_t(std::max(0.0, (before - m_ring) * m_fs)));
    acoustics::AudioBuffer buf;
    buf.sampleRateHz = m_fs;
    buf.channels.assign(1, std::vector<double>(v.begin() + std::ptrdiff_t(skip), v.end()));
    double peak = 0.0;
    for (double x : buf.channels[0]) peak = std::max(peak, std::fabs(x));
    if (peak > 0.0)
        for (double &x : buf.channels[0]) x /= peak;
    const auto res = acoustics::writeWavFile(path.toStdString(), buf, acoustics::WavSampleFormat::Float32);
    m_saved->show();
    if (!res.success()) {
        m_saved->setText(I18n::tr("uwr_save_ng").arg(QString::fromStdString(res.message())));
        return false;
    }
    QString text = I18n::tr(received ? "uwr_saved" : "uwr_saved_ir");
    text.replace(QLatin1String("%2"), QString::number(double(buf.channels[0].size()) / m_fs, 'f', 3));
    text.replace(QLatin1String("%3"), QString::number(m_fs, 'f', 0));
    text.replace(QLatin1String("%4"), QString::number(peak, 'g', 4));
    text.replace(QLatin1String("%5"), QString::number(before * 1000.0 - double(skip) * 1000.0 / m_fs, 'f', 2));
    text.replace(QLatin1String("%1"), QFileInfo(path).fileName());
    m_saved->setText(text);
    emit wavExported(path);
    return true;
}
