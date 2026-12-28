// CabinResponsePanel.cpp — 車室の周波数応答。
#include "CabinResponsePanel.h"
#include "Worker.h"
#include "../I18n.h"
#include "../acoustics/core/CavityResponse.h"
#include "../widgets/MiniPlot.h"

#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <limits>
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
    I18n::reg("cfr_note",
              "▸ 0 dB は、同じ音源を何も無い空間に置いたときの 1 m の音圧です。音源の強さは入らないので、車内の騒音レベル "
              "(dB(A)) ではありません。\n"
              "▸ 吸音率と吸音面積の初期値は例です。残響室法で測った値に置き換えてください。間の周波数は直線でつなぎ、"
              "両端の外は端の値を使います。低い周波数の吸音率は測定でも不確かです。\n"
              "▸ 直方体の車室で、壁は動かないとみなします。シートは床の吸音に足すだけで、形は入りません。車体のパネルの振動、"
              "窓の開閉、トランクとのつながりは含みません。測定とは比べていません。",
              "▸ 0 dB is the pressure at 1 m from the same source in open space. The source strength is not included, so this is "
              "not the interior noise level in dB(A).\n"
              "▸ The initial absorption values are examples; replace them with values measured in a reverberation room. Values are "
              "interpolated linearly in between and held beyond the ends. Low-frequency absorption is uncertain even when "
              "measured.\n"
              "▸ The cabin is a rectangular box with walls that do not move. The seats only add absorption to the floor; their "
              "shape is not included. Vibrating body panels, open windows and coupling to the trunk are not included. Not compared "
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
    text("cfr_note");
}

double CabinResponsePanel::cell(int row, int column) const
{
    bool ok = false;
    const double x = m_trim->item(row, column)->text().toDouble(&ok);
    return ok && x >= 0.0 && (row == 3 || x <= 1.0) ? x : std::numeric_limits<double>::quiet_NaN();
}

void CabinResponsePanel::setRoom(const Room &room)
{
    m_room = room;
    update();
}

void CabinResponsePanel::update()
{
    const auto stop = [this](const char *why) {
        m_plot->setSeries({});
        m_peaks->setRowCount(0);
        m_summary->setText(I18n::tr(why));
    };
    double value[4][4];
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c)
            if (!std::isfinite(value[r][c] = cell(r, c + 1))) return stop("cfr_numbers");
    const double *L = m_room.size_m;
    double src[3], ear[3], apart = 0.0;
    if (!(L[0] > 0.0 && L[1] > 0.0 && L[2] > 0.0 && m_room.c_mps > 0.0 && m_room.fMax_Hz > 25.0)) return stop("cfr_bad");
    bool inside = true;
    for (int d = 0; d < 3; ++d) {
        src[d] = m_source[d]->value();
        ear[d] = m_ear[d]->value();
        inside = inside && src[d] <= L[d] && ear[d] <= L[d];
        apart = std::max(apart, std::fabs(src[d] - ear[d]));
    }
    if (!inside || apart < 0.15 - 1e-9) return stop("cfr_place");
    // 表の値を周波数でつなぐ
    const auto at = [&](int row, double f) {
        if (f <= kBands[0]) return value[row][0];
        for (int i = 1; i < 4; ++i)
            if (f <= kBands[i]) {
                const double t = std::log(f / kBands[i - 1]) / std::log(kBands[i] / kBands[i - 1]);
                return value[row][i - 1] + t * (value[row][i] - value[row][i - 1]);
            }
        return value[row][3];
    };
    const double bare = cv::admittance(m_bare->value()), top = std::min(m_room.fMax_Hz, 1000.0);
    const auto level = [&](double f, bool trim) {
        cv::Box box;
        for (int d = 0; d < 3; ++d) {
            box.size_m[d] = L[d];
            box.admittance[d][0] = box.admittance[d][1] = bare;
        }
        if (trim) {
            if (m_room.door) box.admittance[1][0] = box.admittance[1][1] = cv::admittance(at(2, f));
            if (m_room.carpet) box.admittance[2][0] = cv::admittance(at(1, f));
            if (m_room.roof) box.admittance[2][1] = cv::admittance(at(0, f));
            if (m_room.seat) box.admittance[2][0] = std::min(1.0, box.admittance[2][0] + cv::admittance(at(3, f) / (L[0] * L[1])));
        }
        const std::complex<double> p = cv::response(box, 2.0 * 3.14159265358979323846 * f / m_room.c_mps, src, ear);
        return 20.0 * std::log10(std::max(1e-6, std::abs(p)));
    };
    MiniSeries with, without;
    with.color = QColor("#2a78d6");
    with.label = I18n::tr("cfr_with");
    without.color = QColor("#8a8886");
    without.dashed = true;
    without.label = I18n::tr("cfr_without");
    const int n = 480;
    with.pts.reserve(n + 1);
    without.pts.reserve(n + 1);
    clearVectorState();            // 文字列や色の処理のあと、計算の直前で
    for (int i = 0; i <= n; ++i) {
        const double f = 20.0 + (top - 20.0) * i / n;
        with.pts.append({ f, level(f, true) });
        without.pts.append({ f, level(f, false) });
    }
    m_plot->setSeries({ without, with });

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
