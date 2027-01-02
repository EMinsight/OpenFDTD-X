// CabinResponsePanel.cpp — 車室の周波数応答。
#include "CabinResponsePanel.h"
#include "SavedInputs.h"
#include "Worker.h"
#include "../I18n.h"
#include "../acoustics/core/CavityResponse.h"
#include "../acoustics/core/ConvolutionEngine.h"
#include "../acoustics/core/Resampler.h"
#include "../acoustics/io/WavWriter.h"
#include "../acoustics/qt/QtAcousticAdapter.h"
#include "../widgets/MiniPlot.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <vector>

using namespace ofd;
namespace cv = ofd::acoustics::cavity;

namespace {
const bool s_i18n = [] {
    using ofd::I18n;
    I18n::reg("cfr_hint",
              "音源から耳までの伝わりやすさを、周波数ごとに計算します。寸法・室温・上限の周波数は上の「車室音響モード」、"
              "内装の有無は「吸音内装」のチェックを使います。",
              "Computes how strongly sound travels from the source to the ear at each frequency. The size, temperature and upper "
              "frequency come from “Cabin acoustic modes” above, and the trim from the “Interior absorption” check boxes.");
    I18n::reg("cfr_source", "音源の位置 (前 / 左 / 床から) [m]", "Source position (from front / left / floor) [m]");
    I18n::reg("cfr_ear", "耳の位置 (前 / 左 / 床から) [m]", "Ear position (from front / left / floor) [m]");
    I18n::reg("cfr_bare", "内装が無い面の吸音率", "Absorption coefficient without trim");
    I18n::reg("cfr_face", "面", "Surface");
    I18n::reg("cfr_roof", "天井 (ルーフライナー)", "Ceiling (roof liner)");
    I18n::reg("cfr_floor", "床 (カーペット)", "Floor (carpet)");
    I18n::reg("cfr_door", "左右 (ドアトリム)", "Sides (door trim)");
    I18n::reg("cfr_seat", "シート (吸音面積 [m²])", "Seats (absorption area [m²])");
    I18n::reg("cfr_with", "吸音内装あり", "With trim");
    I18n::reg("cfr_without", "内装なし", "Without trim");
    I18n::reg("cfr_x", "周波数 [Hz]", "Frequency [Hz]");
    I18n::reg("cfr_y", "音圧 [dB]", "Pressure [dB]");
    I18n::reg("cfr_peak_f", "山の周波数 [Hz]", "Peak [Hz]");
    I18n::reg("cfr_peak_level", "音圧 [dB]", "Pressure [dB]");
    I18n::reg("cfr_peak_gain", "内装による低下 [dB]", "Reduction by the trim [dB]");
    I18n::reg("cfr_top", "いちばん大きいのは %1 Hz で %2 dB です。", "The largest value is %2 dB at %1 Hz.");
    I18n::reg("cfr_boom", "こもり音の帯域 (40〜80 Hz) では、%1 Hz に %2 dB の山があります。",
              "In the booming range (40-80 Hz) there is a peak of %2 dB at %1 Hz.");
    I18n::reg("cfr_no_boom", "こもり音の帯域 (40〜80 Hz) に山はありません。", "There is no peak in the booming range (40-80 Hz).");
    I18n::reg("cfr_bad", "寸法・室温・上限の周波数を正しく入れると計算します。",
              "Enter a valid size, temperature and upper frequency to compute.");
    I18n::reg("cfr_place", "音源と耳は車室の中に置き、どれか 1 方向で 0.15 m 以上離してください。",
              "Place the source and the ear inside the cabin, at least 0.15 m apart in one direction.");
    I18n::reg("cfr_numbers", "表の吸音率は 0〜1、吸音面積は 0 以上の数で入れてください。",
              "Enter absorption coefficients from 0 to 1 and absorption areas of 0 or more.");
    I18n::reg("cfr_p_on", "天井パネルの振動も入れる (300 Hz まで)", "Include the vibrating ceiling panel (up to 300 Hz)");
    I18n::reg("cfr_p_row", "材質 / 前後 [m] / 左右 [m] / 厚さ [mm] / 損失係数", "Material / length [m] / width [m] / thickness [mm] / loss factor");
    I18n::reg("cfr_p_steel", "鋼", "Steel");
    I18n::reg("cfr_p_alu", "アルミ", "Aluminium");
    I18n::reg("cfr_p_still", "吸音内装あり (板は動かない)", "With trim (panel fixed)");
    I18n::reg("cfr_p_first",
              "天井の板だけの最低の固有周波数は %1 Hz です (骨で区切られた平らな板 1 枚を、車室の中央に四辺で支えたとき。曲面の板はこれより硬くなります)。",
              "The ceiling panel alone has its lowest mode at %1 Hz (one flat panel between stiffeners, supported on four edges at the centre; "
              "a curved panel is stiffer).");
    I18n::reg("cfr_p_big", "天井の板を車室より小さくしてください。", "Make the ceiling panel smaller than the cabin.");
    I18n::reg("cfr_p_many", "板が大きすぎるか薄すぎて、固有振動の数が多くなり計算できません。骨で区切られた 1 枚分の大きさにするか、上限の周波数を下げてください。",
              "The panel is too large or thin (too many modes). Enter the part between stiffeners, or lower the upper frequency.");
    I18n::reg("cfr_a_btn", "車内での聞こえ方を WAV に書き出す…", "Save how it sounds in the cabin (WAV)…");
    I18n::reg("cfr_a_hint",
              "音源の位置で鳴る音 (WAV) を選ぶと、耳の位置での音を「内装なし」「内装あり」の順に 1 つの WAV に書き出します。"
              "20〜1000 Hz の音だけが残るので、こもった音になります。天井パネルの振動は入りません。",
              "Choose the sound made at the source position (WAV). The sound at the ear is saved to one WAV, first without and then "
              "with the trim. Only 20-1000 Hz remains, so it sounds muffled. The ceiling panel vibration is not included.");
    I18n::reg("cfr_a_in", "音源の WAV", "Source WAV");
    I18n::reg("cfr_a_out", "書き出す WAV", "Output WAV");
    I18n::reg("cfr_a_wav", "WAV (*.wav)", "WAV (*.wav)");
    I18n::reg("cfr_a_busy", "計算しています…", "Computing…");
    I18n::reg("cfr_a_done",
              "%1 に書き出しました。はじめが内装なし、%2 秒からが内装ありです。内装による大きさの変化は %3 dB です。"
              "2 つの大きさの比は正しく、全体の大きさは音割れしないようにそろえてあります。",
              "Saved to %1. The first part is without the trim; the part from %2 s is with it. The trim changes the level by %3 dB. "
              "The ratio between the two is kept; the overall level is scaled to avoid clipping.");
    I18n::reg("cfr_a_read", "音源の WAV を読めません。", "The source WAV cannot be read.");
    I18n::reg("cfr_a_long", "音源は 10 分までにしてください。", "Use a source of 10 minutes or less.");
    I18n::reg("cfr_a_rings", "響きが 5 秒で鳴り終わらないので計算できません。「内装が無い面の吸音率」を上げてください。",
              "The sound does not decay within 5 s. Raise the absorption coefficient without trim.");
    I18n::reg("cfr_a_silent", "音源に 20〜1000 Hz の音がありません。", "The source has no sound between 20 and 1000 Hz.");
    I18n::reg("cfr_a_write", "WAV を書き出せません。", "The WAV cannot be written.");
    I18n::reg("cfr_a_failed", "計算できませんでした。", "The computation failed.");
    I18n::reg("cfr_note",
              "▸ 0 dB は、同じ音源を何も無い空間に置いたときの 1 m の音圧です。音源の強さは入らないので、車内の騒音レベル "
              "(dB(A)) ではありません。\n"
              "▸ 吸音率と吸音面積の初期値は例です。残響室法で測った値に置き換えてください。間の周波数は直線でつなぎ、"
              "両端の外は端の値を使います。低い周波数の吸音率は測定でも不確かです。\n"
              "▸ 直方体の車室で、天井の板のほかの壁は動かないとみなします。シートは床の吸音に足すだけで、形は入りません。天井以外のパネルの振動、"
              "窓の開閉、トランクとのつながりは含みません。測定とは比べていません。",
              "▸ 0 dB is the pressure at 1 m from the same source in open space. The source strength is not included, so this is "
              "not the interior noise level in dB(A).\n"
              "▸ The initial absorption values are examples; replace them with values measured in a reverberation room. Values are "
              "interpolated linearly in between and held beyond the ends. Low-frequency absorption is uncertain even when "
              "measured.\n"
              "▸ The cabin is a rectangular box whose walls do not move, apart from the ceiling panel. The seats only add absorption to the floor; their "
              "shape is not included. Other vibrating panels, open windows and coupling to the trunk are not included. Not compared "
              "with measurements.");
    return true;
}();

const double kBands[4] = { 63.0, 125.0, 250.0, 500.0 };

QDoubleSpinBox *spin(QWidget *parent, double lo, double hi, double value, double step)
{
    auto *s = new QDoubleSpinBox(parent);
    s->setRange(lo, hi);
    s->setDecimals(2);
    s->setSingleStep(step);
    s->setValue(value);
    return s;
}
} // namespace

CabinResponsePanel::CabinResponsePanel(QWidget *parent) : QWidget(parent)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    const auto text = [this, v](const char *key) {
        auto *l = new QLabel(key ? I18n::tr(key) : QString(), this);
        l->setWordWrap(true);
        v->addWidget(l);
        return l;
    };
    text("cfr_hint");
    auto *form = new QFormLayout;
    const double src[3] = { 0.10, 0.70, 0.20 }, ear[3] = { 1.20, 1.05, 0.95 };
    const auto place = [&](QDoubleSpinBox **to, const double *at, const char *label, const char *name) {
        auto *row = new QHBoxLayout;
        for (int d = 0; d < 3; ++d) {
            to[d] = spin(this, 0.0, 100.0, at[d], 0.05);
            to[d]->setObjectName(QString::fromLatin1(name) + QString::number(d));
            row->addWidget(to[d]);
            connect(to[d], &QDoubleSpinBox::valueChanged, this, &CabinResponsePanel::update);
        }
        row->addStretch(1);
        form->addRow(I18n::tr(label), row);
    };
    place(m_source, src, "cfr_source", "cfr_source");
    place(m_ear, ear, "cfr_ear", "cfr_ear");
    m_bare = spin(this, 0.0, 0.95, 0.02, 0.01);
    m_bare->setObjectName("cfr_bare");
    connect(m_bare, &QDoubleSpinBox::valueChanged, this, &CabinResponsePanel::update);
    form->addRow(I18n::tr("cfr_bare"), m_bare);
    m_panel = new QCheckBox(I18n::tr("cfr_p_on"), this);
    m_panel->setObjectName("cfr_panel");
    form->addRow(m_panel);
    auto *metal = new QHBoxLayout;
    m_metal = new QComboBox(this);
    m_metal->setObjectName("cfr_p_metal");
    m_metal->addItems({ I18n::tr("cfr_p_steel"), I18n::tr("cfr_p_alu") });
    metal->addWidget(m_metal);
    m_panelSize[0] = spin(this, 0.05, 100.0, 1.20, 0.05);
    m_panelSize[1] = spin(this, 0.05, 100.0, 0.45, 0.05);
    m_thick = spin(this, 0.3, 50.0, 0.80, 0.1);
    m_loss = spin(this, 0.0, 1.0, 0.02, 0.01);
    QDoubleSpinBox *const four[4] = { m_panelSize[0], m_panelSize[1], m_thick, m_loss };
    static const char *const kName[4] = { "cfr_p_x", "cfr_p_y", "cfr_p_t", "cfr_p_loss" };
    for (int i = 0; i < 4; ++i) {
        four[i]->setObjectName(kName[i]);
        metal->addWidget(four[i]);
        connect(four[i], &QDoubleSpinBox::valueChanged, this, &CabinResponsePanel::update);
        four[i]->setEnabled(false);
        connect(m_panel, &QCheckBox::toggled, four[i], &QWidget::setEnabled);
    }
    m_metal->setEnabled(false);
    connect(m_panel, &QCheckBox::toggled, m_metal, &QWidget::setEnabled);
    connect(m_metal, &QComboBox::currentIndexChanged, this, &CabinResponsePanel::update);
    connect(m_panel, &QCheckBox::toggled, this, &CabinResponsePanel::update);
    metal->addStretch(1);
    form->addRow(I18n::tr("cfr_p_row"), metal);
    v->addLayout(form);

    m_trim = new QTableWidget(4, 5, this);
    m_trim->setObjectName("cfr_trim");
    m_trim->setHorizontalHeaderLabels({ I18n::tr("cfr_face"), "63 Hz", "125 Hz", "250 Hz", "500 Hz" });
    m_trim->verticalHeader()->setVisible(false);
    m_trim->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_trim->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_trim->setMinimumHeight(150);
    static const struct { const char *name; const char *value[4]; } kRows[4] = {
        { "cfr_roof", { "0.05", "0.10", "0.25", "0.50" } },
        { "cfr_floor", { "0.03", "0.08", "0.25", "0.45" } },
        { "cfr_door", { "0.05", "0.10", "0.20", "0.30" } },
        { "cfr_seat", { "0.20", "0.40", "0.80", "1.20" } },
    };
    for (int r = 0; r < 4; ++r) {
        auto *name = new QTableWidgetItem(I18n::tr(kRows[r].name));
        name->setFlags(Qt::ItemIsEnabled);
        m_trim->setItem(r, 0, name);
        for (int c = 0; c < 4; ++c) {
            auto *it = new QTableWidgetItem(QString::fromLatin1(kRows[r].value[c]));
            it->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_trim->setItem(r, c + 1, it);
        }
    }
    connect(m_trim, &QTableWidget::itemChanged, this, &CabinResponsePanel::update);
    v->addWidget(m_trim);

    m_plot = new MiniPlot(this);
    m_plot->setObjectName("cfr_plot");
    m_plot->setMinimumHeight(220);
    m_plot->setLabels(I18n::tr("cfr_x"), I18n::tr("cfr_y"));
    v->addWidget(m_plot);
    m_summary = text(nullptr);
    m_summary->setObjectName("cfr_summary");
    m_peaks = new QTableWidget(0, 3, this);
    m_peaks->setObjectName("cfr_peaks");
    m_peaks->setHorizontalHeaderLabels({ I18n::tr("cfr_peak_f"), I18n::tr("cfr_peak_level"), I18n::tr("cfr_peak_gain") });
    m_peaks->verticalHeader()->setVisible(false);
    m_peaks->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_peaks->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_peaks->setMinimumHeight(170);
    v->addWidget(m_peaks);
    auto *row = new QHBoxLayout;
    m_audioBtn = new QPushButton(I18n::tr("cfr_a_btn"), this);
    m_audioBtn->setObjectName("cfr_a_btn");
    row->addWidget(m_audioBtn);
    row->addStretch(1);
    v->addLayout(row);
    connect(m_audioBtn, &QPushButton::clicked, this, &CabinResponsePanel::renderDialog);
    m_audioStatus = text("cfr_a_hint");
    m_audioStatus->setObjectName("cfr_a_status");
    text("cfr_note");
}

double CabinResponsePanel::cell(int row, int column) const
{
    bool ok = false;
    const double x = m_trim->item(row, column)->text().toDouble(&ok);
    return ok && x >= 0.0 && (row == 3 || x <= 1.0) ? x : std::numeric_limits<double>::quiet_NaN();
}

void CabinResponsePanel::addInputs(SavedInputs &s)
{
    static const char *const kAxis[3] = { "x", "y", "z" };
    for (int d = 0; d < 3; ++d) {
        s.add(QString("response.source_%1_m").arg(kAxis[d]), m_source[d]);
        s.add(QString("response.ear_%1_m").arg(kAxis[d]), m_ear[d]);
    }
    s.add("response.bare_absorption", m_bare);
    s.add("response.panel", m_panel);
    s.add("response.panel_metal", m_metal, { "steel", "aluminium" });
    s.add("response.panel_x_m", m_panelSize[0]);
    s.add("response.panel_y_m", m_panelSize[1]);
    s.add("response.panel_mm", m_thick);
    s.add("response.panel_loss", m_loss);
    for (int i = 0; i < 4; ++i)
        s.addColumn(QString("response.absorption_%1Hz").arg(kBands[i]), m_trim, i + 1);
}

void CabinResponsePanel::setRoom(const Room &room)
{
    m_room = room;
    update();
}

std::complex<double> CabinSetup::response(double f, bool trim) const
{
    // 表の値を周波数でつなぐ
    const auto at = [this, f](int row) {
        if (f <= kBands[0]) return value[row][0];
        for (int i = 1; i < 4; ++i)
            if (f <= kBands[i]) {
                const double t = std::log(f / kBands[i - 1]) / std::log(kBands[i] / kBands[i - 1]);
                return value[row][i - 1] + t * (value[row][i] - value[row][i - 1]);
            }
        return value[row][3];
    };
    cv::Box box;
    for (int d = 0; d < 3; ++d) {
        box.size_m[d] = room.size_m[d];
        box.admittance[d][0] = box.admittance[d][1] = cv::admittance(bare);
    }
    if (trim) {
        if (room.door) box.admittance[1][0] = box.admittance[1][1] = cv::admittance(at(2));
        if (room.carpet) box.admittance[2][0] = cv::admittance(at(1));
        if (room.roof) box.admittance[2][1] = cv::admittance(at(0));
        if (room.seat)
            box.admittance[2][0] = std::min(1.0, box.admittance[2][0] + cv::admittance(at(3) / (room.size_m[0] * room.size_m[1])));
    }
    if (panelOn) return cv::responseWithPanel(box, panel, f, room.c_mps, 1.2, source, ear, panelModes_Hz);
    return cv::response(box, 2.0 * 3.14159265358979323846 * f / room.c_mps, source, ear);
}

CabinAudio ofd::renderCabin(const CabinSetup &s, const acoustics::AudioBuffer &input)
{
    CabinAudio out;
    const double fs = 48000.0;
    const std::size_t length = std::size_t(1) << 18, lead = 12000;        // 5.5 秒、前鳴り 0.25 秒
    out.problem = CabinAudio::Input;
    if (input.sampleCount() == 0) return out;
    acoustics::AudioBuffer dry;
    dry.sampleRateHz = input.sampleRateHz;
    dry.channels.push_back(QtAcousticAdapter::selectChannel(input, 2));
    const auto same = acoustics::resampleBuffer(dry, fs);
    if (!same.success()) return out;
    std::vector<double> part[2];
    double peak = 0.0;
    for (int trim = 0; trim < 2; ++trim) {
        clearVectorState();
        const std::vector<double> h = cv::impulse([&s, trim](double f) { return s.response(f, trim != 0); }, fs, length, 20.0, 1000.0, lead);
        out.problem = CabinAudio::Failed;
        if (h.empty()) return out;
        // 鳴り終わる前に巻き戻ると、響きの尾が頭に重なる
        double all = 0.0, tail = 0.0;
        for (std::size_t i = 0; i < length; ++i) {
            all += h[i] * h[i];
            if (i >= length - length / 10) tail += h[i] * h[i];
        }
        out.problem = CabinAudio::Rings;
        if (tail > 1e-5 * all) return out;
        acoustics::AudioBuffer rir;
        rir.sampleRateHz = fs;
        rir.channels.push_back(h);
        const auto wet = acoustics::ConvolutionEngine().convolve(same.value(), rir);
        out.problem = CabinAudio::Failed;
        if (!wet.success()) return out;
        const std::vector<double> &y = wet.value().audio.channels[0];
        // 前鳴りを捨て、入力の終わりから 1 秒まで残す
        const std::size_t end = std::min(y.size(), lead + same.value().sampleCount() + std::size_t(fs));
        part[trim].assign(y.begin() + std::ptrdiff_t(lead), y.begin() + std::ptrdiff_t(end));
        double sum = 0.0;
        for (double v : part[trim]) {
            peak = std::max(peak, std::fabs(v));
            sum += v * v;
        }
        out.rms[trim] = std::sqrt(sum / double(part[trim].size()));
    }
    out.problem = CabinAudio::Silent;
    if (!(peak > 0.0) || !std::isfinite(peak)) return out;
    // 大きさの比を保つため、同じ倍率を掛ける
    const double gain = std::pow(10.0, -1.0 / 20.0) / peak;
    out.second_s = double(part[0].size()) / fs + 1.0;
    part[0].insert(part[0].end(), std::size_t(fs), 0.0);
    part[0].insert(part[0].end(), part[1].begin(), part[1].end());
    for (double &v : part[0]) v *= gain;
    out.audio.sampleRateHz = fs;
    out.audio.channels.push_back(part[0]);
    out.problem = CabinAudio::None;
    return out;
}

const char *CabinResponsePanel::setup(CabinSetup &s) const
{
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c)
            if (!std::isfinite(s.value[r][c] = cell(r, c + 1))) return "cfr_numbers";
    s.room = m_room;
    s.bare = m_bare->value();
    const double *L = m_room.size_m;
    if (!(L[0] > 0.0 && L[1] > 0.0 && L[2] > 0.0 && m_room.c_mps > 0.0 && m_room.fMax_Hz > 25.0)) return "cfr_bad";
    double apart = 0.0;
    bool inside = true;
    for (int d = 0; d < 3; ++d) {
        s.source[d] = m_source[d]->value();
        s.ear[d] = m_ear[d]->value();
        inside = inside && s.source[d] <= L[d] && s.ear[d] <= L[d];
        apart = std::max(apart, std::fabs(s.source[d] - s.ear[d]));
    }
    return inside && apart >= 0.15 - 1e-9 ? nullptr : "cfr_place";
}

void CabinResponsePanel::renderDialog()
{
    CabinSetup s;
    if (const char *why = setup(s)) {
        m_audioStatus->setText(I18n::tr(why));
        return;
    }
    const QString in = QFileDialog::getOpenFileName(this, I18n::tr("cfr_a_in"), QString(), I18n::tr("cfr_a_wav"));
    if (in.isEmpty()) return;
    const QString out = QFileDialog::getSaveFileName(this, I18n::tr("cfr_a_out"), QStringLiteral("cabin.wav"), I18n::tr("cfr_a_wav"));
    if (!out.isEmpty()) render(in, out);
}

void CabinResponsePanel::render(const QString &in, const QString &out)
{
    CabinSetup s;
    if (m_audioBusy) return;
    if (const char *why = setup(s)) {
        m_audioStatus->setText(I18n::tr(why));
        return;
    }
    struct Job { CabinAudio audio; const char *error = nullptr; };
    auto job = std::make_shared<Job>();
    m_audioBusy = true;
    m_audioBtn->setEnabled(false);
    m_audioStatus->setText(I18n::tr("cfr_a_busy"));
    QThread *th = createWorker([s, in, out, job] {
        job->error = "cfr_a_failed";
        try {
            const auto wav = QtAcousticAdapter::readWav(in);
            if (!wav.success()) { job->error = "cfr_a_read"; return; }
            if (wav.value().durationSeconds() > 600.0) { job->error = "cfr_a_long"; return; }
            job->audio = renderCabin(s, wav.value());
            switch (job->audio.problem) {
            case CabinAudio::None: break;
            case CabinAudio::Input: job->error = "cfr_a_read"; return;
            case CabinAudio::Rings: job->error = "cfr_a_rings"; return;
            case CabinAudio::Silent: job->error = "cfr_a_silent"; return;
            case CabinAudio::Failed: return;
            }
            job->error = QtAcousticAdapter::writeWav(out, job->audio.audio,
                                                 acoustics::WavSampleFormat::Pcm24).success() ? nullptr : "cfr_a_write";
        } catch (...) {}
    });
    connect(th, &QThread::finished, th, &QObject::deleteLater);
    connect(th, &QThread::finished, this, [this, job, out] {
        m_audioBusy = false;
        m_audioBtn->setEnabled(true);
        m_audioStatus->setText(job->error ? I18n::tr(job->error)
                                          : I18n::tr("cfr_a_done").arg(QFileInfo(out).fileName(), QString::number(job->audio.second_s, 'f', 1),
                                                QString::number(20.0 * std::log10(job->audio.rms[1] / job->audio.rms[0]), 'f', 1)));
    });
    th->start();
}

void CabinResponsePanel::update()
{
    if (m_hold) return;
    const auto stop = [this](const char *why) {
        m_plot->setSeries({});
        m_peaks->setRowCount(0);
        m_summary->setText(I18n::tr(why));
    };
    CabinSetup s;
    if (const char *why = setup(s)) return stop(why);
    double top = std::min(m_room.fMax_Hz, 1000.0), first = 0.0;
    if (m_panel->isChecked()) {
        const bool steel = m_metal->currentIndex() == 0;
        const double young = steel ? 206e9 : 70e9, density = steel ? 7850.0 : 2700.0, poisson = steel ? 0.30 : 0.33, t = 1e-3 * m_thick->value();
        for (int d = 0; d < 2; ++d) {
            s.panel.size_m[d] = m_panelSize[d]->value();
            s.panel.from_m[d] = 0.5 * (m_room.size_m[d] - s.panel.size_m[d]);
            if (s.panel.from_m[d] < 0.0) return stop("cfr_p_big");
        }
        s.panel.mass_kg_m2 = density * t;
        s.panel.stiffness_Nm = young * t * t * t / (12.0 * (1.0 - poisson * poisson));
        s.panel.loss = m_loss->value();
        top = std::min(top, 300.0);
        first = cv::panelMode(s.panel, 1, 1);
        s.panelModes_Hz = std::max(2.0 * top, 3.0 * first);
        if (cv::panelModeCount(s.panel, s.panelModes_Hz) > 200) return stop("cfr_p_many");
        s.panelOn = true;
    }
    const auto level = [&s](double f, bool trim) { return 20.0 * std::log10(std::max(1e-6, std::abs(s.response(f, trim)))); };
    MiniSeries with, without;
    with.color = QColor("#2a78d6");
    with.label = I18n::tr("cfr_with");
    without.color = QColor("#8a8886");
    without.dashed = true;
    without.label = I18n::tr("cfr_without");
    const int n = 480;
    MiniSeries fixed;                  // 板は動かないとした、内装あり
    fixed.color = QColor("#d9822b");
    fixed.dashed = true;
    fixed.label = I18n::tr("cfr_p_still");
    CabinSetup still = s;
    still.panelOn = false;
    // 板を入れると 1 点に数 ms かかるので、手分けして求める (値は点ごとに独立なので、分け方で変わらない)
    std::vector<double> a(std::size_t(n) + 1), b(a.size()), c(a.size());
    const auto fill = [&](int first, int step) {
        clearVectorState();            // 文字列や色の処理のあと、計算の直前で
        for (int i = first; i <= n; i += step) {
            const double f = 20.0 + (top - 20.0) * i / n;
            a[std::size_t(i)] = level(f, true);
            b[std::size_t(i)] = level(f, false);
            if (s.panelOn) c[std::size_t(i)] = 20.0 * std::log10(std::max(1e-6, std::abs(still.response(f, true))));
        }
    };
    const int hands = s.panelOn ? std::max(1, std::min(16, QThread::idealThreadCount())) : 1;
    std::vector<std::unique_ptr<QThread>> crew;
    for (int h = 1; h < hands; ++h) {
        crew.emplace_back(createWorker([&fill, h, hands] { fill(h, hands); }));
        crew.back()->start();
    }
    fill(0, hands);
    for (auto &th : crew) th->wait();
    for (int i = 0; i <= n; ++i) {
        const double f = 20.0 + (top - 20.0) * i / n;
        with.pts.append({ f, a[std::size_t(i)] });
        without.pts.append({ f, b[std::size_t(i)] });
        if (s.panelOn) fixed.pts.append({ f, c[std::size_t(i)] });
    }
    if (s.panelOn) m_plot->setSeries({ without, fixed, with });
    else m_plot->setSeries({ without, with });

    struct Peak { double f, dB; };
    std::vector<Peak> peaks;
    Peak best = { 0.0, -1e9 }, boom = best;
    for (int i = 0; i <= n; ++i) {
        const QPointF p = with.pts[i];
        if (p.y() > best.dB) best = { p.x(), p.y() };
        if (!i || i == n || p.y() <= with.pts[i - 1].y() || p.y() < with.pts[i + 1].y()) continue;
        peaks.push_back({ p.x(), p.y() });
        if (p.x() >= 40.0 && p.x() <= 80.0 && p.y() > boom.dB) boom = { p.x(), p.y() };
    }
    QStringList said{ I18n::tr("cfr_top").arg(best.f, 0, 'f', 0).arg(best.dB, 0, 'f', 1) };
    said << (boom.f > 0.0 ? I18n::tr("cfr_boom").arg(boom.f, 0, 'f', 0).arg(boom.dB, 0, 'f', 1) : I18n::tr("cfr_no_boom"));
    if (s.panelOn) said << I18n::tr("cfr_p_first").arg(first, 0, 'f', 1);
    m_summary->setText(said.join(QLatin1Char(' ')));
    std::sort(peaks.begin(), peaks.end(), [](const Peak &a, const Peak &b) { return a.dB > b.dB; });
    if (peaks.size() > 5) peaks.resize(5);
    m_peaks->setRowCount(int(peaks.size()));
    for (int r = 0; r < int(peaks.size()); ++r) {
        const double cells[3] = { peaks[std::size_t(r)].f, peaks[std::size_t(r)].dB,
                                  level(peaks[std::size_t(r)].f, false) - peaks[std::size_t(r)].dB };
        for (int c = 0; c < 3; ++c) {
            auto *it = new QTableWidgetItem(QString::number(cells[c], 'f', 1));
            it->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_peaks->setItem(r, c, it);
        }
    }
}
