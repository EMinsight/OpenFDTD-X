// PhcGuidePanel.cpp
#include "PhcGuidePanel.h"
#include "../core/PhcScene.h"
#include "../core/Project.h"
#include "../io/Touchstone.h"
#include "../kernel/Runner.h"
#include "../I18n.h"
#include "../optics/PhotonicBands.h"
#include "../widgets/FieldHeatmap.h"
#include "../widgets/MiniPlot.h"
#include "Worker.h"

#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPushButton>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QSlider>
#include <QTextStream>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <tuple>

using namespace ofd;
namespace opt = ofd::optics;

static const bool s_keys = [] {
    I18n::reg("phg_title", "線欠陥の導波路", "Line-defect waveguide");
    I18n::reg("phg_radius", "1 列だけ変える円の半径 r/a (0 = 抜く)", "Radius r/a of the changed row (0 = removed)");
    I18n::reg("phg_width", "両側の列の間隔 (1 = そのまま)", "Spacing of the rows on either side (1 = unchanged)");
    I18n::reg("phg_width_tip", "変えた列を挟む両側の列の間隔が、元の結晶の何倍かです。1 列抜いて 0.9 にすると、文献の W0.9 導波路です。両側の結晶をそのままの形で寄せるか離します。",
              "The distance between the rows on either side of the changed row, as a multiple of that in the crystal. A removed row with 0.9 is the W0.9 waveguide of the literature. Both sides move as they are.");
    I18n::reg("phg_e_width", "両側の列の間隔は %1 以上 3 以下にしてください (これより狭いと円が重なります)。", "The spacing of the rows must be between %1 and 3 (the circles overlap below that).");
    I18n::reg("phg_run", "導波路の分散を計算", "Compute the waveguide dispersion");
    I18n::reg("phg_save", "CSV に保存…", "Save as CSV…");
    I18n::reg("phg_running", "計算しています…", "Computing…");
    I18n::reg("phg_idle", "隣り合う円が並ぶ向きに円を 1 列抜くか、半径や両側の間隔を変えたときに、その列に沿って進む光の波長と群屈折率を求めます。格子と屈折率は上の設定を使います。数秒かかります。",
              "Finds the wavelength and group index of light guided along a row of neighbouring circles that is removed, resized or respaced. The lattice and indices are those above. It takes a few seconds.");
    I18n::reg("phg_e_input", "a・r/a・屈折率には正の値を入れてください。", "Enter positive values for a, r/a and the indices.");
    I18n::reg("phg_e_overlap", "円が重なっています。r/a は、変える列も含めて %1 以下にしてください。", "The circles overlap. r/a, including the changed row, must not exceed %1.");
    I18n::reg("phg_e_honey", "ハニカム格子の導波路は計算できません。三角格子か正方格子を選んでください。",
              "Waveguides in the honeycomb lattice are not available. Choose the triangular or square lattice.");
    I18n::reg("phg_e_same", "変える列の円の半径がほかの円と同じで、両側の列の間隔も 1 のままなので、導波路になりません。", "The changed row has the same radius as the others and the spacing is still 1, so there is no waveguide.");
    I18n::reg("phg_e_index", "円の中と外の屈折率が同じなので、バンドギャップはできません。", "The index is the same inside and outside the circles, so there can be no gap.");
    I18n::reg("phg_e_solve", "計算できませんでした。", "The calculation failed.");
    I18n::reg("phg_nogap", "この結晶には、幅 2 % を超えるギャップがどちらの偏光にもありません (下から 8 本のバンドの範囲)。この計算では導波路を扱えません。",
              "Neither polarisation has a gap wider than 2 % (within the lowest 8 bands), so this calculation cannot treat a waveguide.");
    I18n::reg("phg_epol", "E 偏光", "E polarisation");
    I18n::reg("phg_hpol", "H 偏光", "H polarisation");
    I18n::reg("phg_pol_nogap", "%1: 幅 2 % を超えるギャップなし", "%1: no gap wider than 2 %");
    I18n::reg("phg_pol", "%1 (最も低いギャップ λ = %2 〜 %3 nm)", "%1 (lowest gap λ = %2 to %3 nm)");
    I18n::reg("phg_none", "　導波路を進む光はありません", "  no guided light");
    I18n::reg("phg_even", "偶", "even");
    I18n::reg("phg_odd", "奇", "odd");
    I18n::reg("phg_mode", "　%1モード: λ = %2 〜 %3 nm (a/λ = %4 〜 %5)、%6", "  %1 mode: λ = %2 to %3 nm (a/λ = %4 to %5), %6");
    I18n::reg("phg_ng", "群屈折率の大きさは最小 %1", "smallest group index %1 in magnitude");
    I18n::reg("phg_ng_none", "群屈折率は求まりません", "no group index");
    I18n::reg("phg_note", "偶・奇は、導波路の中心線に対する %1 の対称性です。導波路は 9 列ごとに繰り返すセルで計算しています。7 列にしたときと平面波を増やしたときの波長の差は最大 %2 %です。",
              "Even and odd refer to the symmetry of %1 about the centre line. The waveguide is repeated every 9 rows; the wavelength changes by at most %2 % with 7 rows or with more plane waves.");
    I18n::reg("phg_plot_note", "結晶の中を進める波の範囲は波数ごとに違うので、上のギャップの外の波長でも、図の灰色の 2 本の線の間なら閉じ込められます。薄い板では、緑の破線より左上の光は上下へ漏れます (線の傾きは、実効屈折率の欄の上下の屈折率の大きいほうで決まります)。",
              "The range of waves the crystal carries depends on the wavenumber, so light outside the gap above is still guided between the two grey lines. In a slab, light above and to the left of the green dashed line leaks out vertically (its slope follows the larger of the indices above and below the slab entered for the effective index).");
    I18n::reg("phg_limit", "高さ方向に一様な結晶の値です。スラブの上下への漏れと、作製誤差による損失は含みません。",
              "These are values for a crystal that is uniform in height. Leakage out of a slab and loss from fabrication errors are not included.");
    I18n::reg("phg_x", "導波路に沿った波数 ka/2π", "wavenumber along the guide ka/2π");
    I18n::reg("phg_y", "周波数 a/λ", "frequency a/λ");
    I18n::reg("phg_edge", "結晶の中を進む波との境", "edge of the waves in the crystal");
    I18n::reg("phg_light", "板の上下の光の線 (n = %1)", "light line outside the slab (n = %1)");
    I18n::reg("phg_pick", "%1. %2モード", "%1. %2 mode");
    I18n::reg("phg_snapshot", "ある瞬間の値", "Value at one instant");
    I18n::reg("phg_amplitude", "振幅", "Amplitude");
    I18n::reg("phg_kslider", "波数", "Wavenumber");
    I18n::reg("phg_point", "ka/2π = %1、λ = %2 nm、%3。%4 の 2 乗の %5 % が、両側の列の中心線の間にあります。",
              "ka/2π = %1, λ = %2 nm, %3. %5 % of the square of %4 lies between the centre lines of the rows on either side.");
    I18n::reg("phg_ng_at", "群屈折率 %1", "group index %1");
    I18n::reg("phg_ng_stop", "群速度 0", "zero group velocity");
    I18n::reg("phg_map", "%1 の分布 (6a × 6a。導波路は横向き。線は円の縁)", "%1 (6a × 6a; the guide runs horizontally; the lines are the edges of the circles)");
    I18n::reg("phg_selected", "下の図の点", "point shown below");
    I18n::reg("phg_fdtd", "FDTD の結果を重ねる", "Overlay the FDTD result");
    I18n::reg("phg_fdtd_label", "FDTD", "FDTD");
    I18n::reg("phg_f_shape", "今の形状は、上の設定から作ったものではありません。下の「FDTD の形状を作る」で作って計算してから、もう一度押してください。",
              "The current objects were not built from the settings above. Build them with \"Build the FDTD model\" below, run the solver, then press this again.");
    I18n::reg("phg_f_none", "FDTD の計算結果がまだありません。計算を実行してから、もう一度押してください。", "There is no FDTD result yet. Run the solver, then press this again.");
    I18n::reg("phg_f_other", "計算結果 (%1) の観測点か周波数が、今の入力と合いません。計算し直してください。", "The observation points or frequencies of the result (%1) do not match the current input. Run the solver again.");
    I18n::reg("phg_f_empty", "計算結果から波数を読める周波数がありませんでした。導波路を長くするか、両側の列を増やしてください。",
              "No frequency of the result gives a clear wavenumber. Make the waveguide longer or add rows on each side.");
    I18n::reg("phg_f_done", "FDTD (%1 の計算): %2 個の周波数で波数を読みました。モードが無いか 2 つ以上重なる %3 個は除いています。",
              "FDTD (run at %1): the wavenumber was read at %2 frequencies. %3 were left out because no mode, or more than one, is present.");
    I18n::reg("phg_f_diff", "バンド計算との周波数の差は中央値 %1 %、最大 %2 % です (%3 個で比較)。", "The frequency differs from the band calculation by %1 % (median) and at most %2 % (%3 points compared).");
    I18n::reg("phg_f_old", "入力ファイルのほうが計算結果より新しいので、計算の後に入力を変えていないか確かめてください。", "The input file is newer than the result; check that the input was not changed after the run.");
    I18n::reg("phg_write", "書き込めません: %1", "Cannot write: %1");
    return true;
}();

namespace {
const int kPoints = 41, kGrid = 121;
const double kHalf = 3.0;
QString num(double v, int digits) { return QString::number(v, 'f', digits); }
}

struct PhcGuidePanel::Input {
    opt::PhotonicCrystal c;
    double row = 0.0, width = 1.0, a_nm = 0.0;
    auto key() const { return std::make_tuple(c.lattice, c.rOverA, c.epsCircle, c.epsBack, row, width); }
};

struct PhcGuidePanel::Result {
    Input in;
    QString error;
    opt::PhcWaveguide w;
    double change = 0.0;                 // 列を減らした計算・平面波を増やした計算との差の最大 (相対)
};

PhcGuidePanel::~PhcGuidePanel()
{
    if (m_thread) m_thread->wait();
}

PhcGuidePanel::PhcGuidePanel(Project *project, QWidget *parent) : QWidget(parent), m_p(project)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 6, 0, 0);
    v->addWidget(new QLabel(QStringLiteral("<b>%1</b>").arg(I18n::tr("phg_title")), this));
    auto *row = new QHBoxLayout;
    row->addWidget(new QLabel(I18n::tr("phg_radius"), this));
    m_radius = new QLineEdit(this);
    m_width = new QLineEdit(this);
    m_radius->setObjectName("phgRadius");
    m_width->setObjectName("phgWidth");
    m_width->setToolTip(I18n::tr("phg_width_tip"));
    for (QLineEdit *e : { m_radius, m_width }) {
        e->setMaximumWidth(64);
        connect(e, &QLineEdit::editingFinished, this, [this, e] {
            bool ok = false;
            const double x = e->text().toDouble(&ok);
            double &to = e == m_radius ? m_p->optical().phcLineR : m_p->optical().phcLineW;
            if (ok && std::isfinite(x) && (x > 0 || (x == 0 && e == m_radius)) && x != to) {
                to = x;
                m_p->touch();
            }
            e->setText(QString::number(to, 'g', 8));          // 使えない値は元へ戻す
        });
    }
    row->addWidget(m_radius);
    row->addWidget(new QLabel(I18n::tr("phg_width"), this));
    row->addWidget(m_width);
    row->addStretch(1);
    v->addLayout(row);
    row = new QHBoxLayout;
    m_run = new QPushButton(I18n::tr("phg_run"), this);
    m_run->setObjectName("phgRun");
    connect(m_run, &QPushButton::clicked, this, &PhcGuidePanel::compute);
    row->addWidget(m_run);
    m_save = new QPushButton(I18n::tr("phg_save"), this);
    m_save->setObjectName("phgSave");
    connect(m_save, &QPushButton::clicked, this, [this] {
        const QString f = QFileDialog::getSaveFileName(this, I18n::tr("phg_save"), QStringLiteral("phc_waveguide.csv"), QStringLiteral("CSV (*.csv)"));
        QString err;
        if (f.isEmpty() || exportCsv(f, &err)) return;
        m_note = I18n::tr("phg_write").arg(err);
        show_();
    });
    row->addWidget(m_save);
    row->addStretch(1);
    v->addLayout(row);
    m_status = new QLabel(this);
    m_status->setObjectName("phgStatus");
    m_status->setWordWrap(true);
    m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    v->addWidget(m_status);
    auto *pick = new QHBoxLayout;
    m_pol = new QComboBox(this);
    m_pol->setObjectName("phgPol");
    m_pol->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    connect(m_pol, &QComboBox::currentIndexChanged, this, &PhcGuidePanel::showModes);
    pick->addWidget(m_pol);
    m_fdtd = new QPushButton(I18n::tr("phg_fdtd"), this);
    m_fdtd->setObjectName("phgFdtd");
    connect(m_fdtd, &QPushButton::clicked, this, &PhcGuidePanel::overlayFdtd);
    pick->addWidget(m_fdtd);
    pick->addStretch(1);
    v->addLayout(pick);
    m_fdtdNote = new QLabel(this);
    m_fdtdNote->setObjectName("phgFdtdNote");
    m_fdtdNote->setWordWrap(true);
    m_fdtdNote->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_fdtdNote->hide();
    v->addWidget(m_fdtdNote);
    m_plot = new MiniPlot(this);
    m_plot->setMinimumHeight(300);
    v->addWidget(m_plot);
    m_fieldBox = new QWidget(this);
    auto *fv = new QVBoxLayout(m_fieldBox);
    fv->setContentsMargins(0, 0, 0, 0);
    auto *choose = new QHBoxLayout;
    m_mode = new QComboBox(m_fieldBox);
    m_mode->setObjectName("phgMode");
    m_mode->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    connect(m_mode, &QComboBox::currentIndexChanged, this, [this] {
        {   // 導波する点の真ん中から見せる
            const QSignalBlocker b(m_k);
            const int g = m_mode->currentData().toInt();
            int n = 0;
            if (m_result && m_mode->currentIndex() >= 0) for (bool on : m_result->w.guides[size_t(g)].guided) n += on;
            m_k->setRange(0, std::max(0, n - 1));
            m_k->setValue(n / 2);
        }
        showPlot();
    });
    choose->addWidget(m_mode);
    m_what = new QComboBox(m_fieldBox);
    m_what->setObjectName("phgWhat");
    m_what->addItem(I18n::tr("phg_snapshot"));
    m_what->addItem(I18n::tr("phg_amplitude"));
    connect(m_what, &QComboBox::currentIndexChanged, this, &PhcGuidePanel::showField);
    choose->addWidget(m_what);
    choose->addWidget(new QLabel(I18n::tr("phg_kslider"), m_fieldBox));
    m_k = new QSlider(Qt::Horizontal, m_fieldBox);
    m_k->setObjectName("phgK");
    m_k->setPageStep(5);
    connect(m_k, &QSlider::valueChanged, this, &PhcGuidePanel::showPlot);
    choose->addWidget(m_k, 1);
    fv->addLayout(choose);
    m_point = new QLabel(m_fieldBox);
    m_point->setObjectName("phgPoint");
    m_point->setWordWrap(true);
    m_point->setTextInteractionFlags(Qt::TextSelectableByMouse);
    fv->addWidget(m_point);
    m_map = new FieldHeatmap(m_fieldBox);
    m_map->setMinimumHeight(320);
    m_map->setSquare(true);
    fv->addWidget(m_map);
    v->addWidget(m_fieldBox);
    connect(m_p, &Project::changed, this, &PhcGuidePanel::refresh);
    connect(m_p, &Project::loaded, this, [this] { m_note.clear(); clearFdtd(); refresh(); });
    refresh();
}

PhcGuidePanel::Input PhcGuidePanel::input() const
{
    const OpticalOpts &o = m_p->optical();
    Input in;
    in.c.lattice = o.phcLattice;
    in.c.rOverA = o.phcRoverA;
    in.c.epsCircle = o.phcNCircle * o.phcNCircle;
    in.c.epsBack = o.phcNBack * o.phcNBack;
    in.row = o.phcLineR;
    in.width = o.phcLineW;
    in.a_nm = o.phcA_nm;
    return in;
}

void PhcGuidePanel::compute()
{
    if (m_thread) return;
    m_note.clear();
    clearFdtd();
    m_result.reset();
    m_shown = nullptr;
    auto r = std::make_unique<Result>();
    r->in = input();
    const opt::PhotonicCrystal &c = r->in.c;
    const double most = opt::phcTouchingRadius(c.lattice);
    if (!(r->in.a_nm > 0.0) || !(c.rOverA > 0.0) || !(c.epsCircle > 0.0) || !(c.epsBack > 0.0) || !(r->in.row >= 0.0)) r->error = I18n::tr("phg_e_input");
    else if (c.lattice == 2) r->error = I18n::tr("phg_e_honey");
    else if (!opt::isValidCrystal(c) || r->in.row > most * (1.0 + 1e-9)) r->error = I18n::tr("phg_e_overlap").arg(most);
    else if (c.epsCircle == c.epsBack) r->error = I18n::tr("phg_e_index");
    else if (r->in.width < std::min(1.0, opt::phcMinWidth(c, r->in.row)) || !(r->in.width <= 3.0))
        r->error = I18n::tr("phg_e_width").arg(num(std::ceil(std::min(1.0, opt::phcMinWidth(c, r->in.row)) * 1e3) / 1e3, 3));
    else if (r->in.row == c.rOverA && r->in.width == 1.0) r->error = I18n::tr("phg_e_same");
    if (!r->error.isEmpty()) {
        m_result = std::move(r);
        show_();
        return;
    }
    Result *out = r.release();
    m_thread = createWorker([out] {
        const int threads = std::max(1, std::min(4, QThread::idealThreadCount()));
        const Input &in = out->in;
        out->w = opt::phcWaveguide(in.c, in.row, 9, 4.0, kPoints, threads, in.width, true);
        if (out->w.guides.empty()) return;
        const opt::PhcWaveguide small = opt::phcWaveguide(in.c, in.row, 7, 4.0, kPoints, threads, in.width);
        const opt::PhcWaveguide fine = opt::phcWaveguide(in.c, in.row, 7, 6.0, kPoints, threads, in.width);
        // セルの大きさが違うとバンドの番号は変わるので、同じ偶奇で最も近いものと比べる
        const auto nearest = [](const opt::PhcWaveguide &w, const opt::PhcGuide &g, size_t k, double freq) {
            double best = freq * 1e3;
            for (const opt::PhcGuide &q : w.guides)
                if (q.e == g.e && q.odd == g.odd && std::fabs(q.freq[k] - freq) < std::fabs(best - freq)) best = q.freq[k];
            return best;
        };
        for (const opt::PhcGuide &g : out->w.guides)
            for (size_t k = 0; k < g.freq.size(); ++k) {
                if (!g.guided[k]) continue;
                const double s = nearest(small, g, k, g.freq[k]);
                if (s > 100.0 * g.freq[k]) continue;           // ギャップの端に近く、粗い計算では現れない
                out->change = std::max(out->change, std::fabs(s / g.freq[k] - 1.0));
                const double f = nearest(fine, g, k, s);
                if (f < 100.0 * s) out->change = std::max(out->change, std::fabs(f / s - 1.0));
            }
    });
    m_thread->setParent(this);
    connect(m_thread, &QThread::finished, this, [this, out] {
        m_thread->deleteLater();
        m_thread = nullptr;
        m_result.reset(out);
        if (!out->w.valid) out->error = I18n::tr("phg_e_solve");
        refresh();
    });
    m_run->setEnabled(false);
    m_save->setEnabled(false);
    m_status->setText(I18n::tr("phg_running"));
    m_pol->hide();
    m_fdtd->hide();
    m_plot->hide();
    m_fieldBox->hide();
    m_thread->start();
}

void PhcGuidePanel::refresh()
{
    const OpticalOpts &o = m_p->optical();
    if (!m_radius->hasFocus()) m_radius->setText(QString::number(o.phcLineR, 'g', 8));
    if (!m_width->hasFocus()) m_width->setText(QString::number(o.phcLineW, 'g', 8));
    if (m_thread) return;
    // a は nm への換算にだけ効くので、変わっても解き直さない
    if (m_result && (m_result->in.key() != input().key() || (!m_result->error.isEmpty() && m_result->in.a_nm != o.phcA_nm))) m_result.reset();
    show_();
}

void PhcGuidePanel::show_()
{
    m_run->setEnabled(true);
    const double a = m_p->optical().phcA_nm;
    const bool done = m_result && m_result->error.isEmpty() && a > 0.0;
    const bool gaps = done && (m_result->w.gap[0].below || m_result->w.gap[1].below);
    m_pol->setVisible(gaps);
    m_plot->setVisible(gaps);
    m_fdtd->setVisible(gaps);
    if (!gaps || a != m_fdtdA) clearFdtd();
    if (!gaps) m_fieldBox->hide();
    m_save->setEnabled(done && !m_result->w.guides.empty());
    QStringList lines;
    if (!m_note.isEmpty()) lines << m_note;
    if (!done) {
        lines << (!m_result ? I18n::tr("phg_idle") : !m_result->error.isEmpty() ? m_result->error : I18n::tr("phg_e_input"));
        m_status->setText(lines.join('\n'));
        return;
    }
    const opt::PhcWaveguide &w = m_result->w;
    if (!gaps) {
        lines << I18n::tr("phg_nogap") << I18n::tr("phg_limit");
        m_status->setText(lines.join('\n'));
        return;
    }
    for (int pol = 0; pol < 2; ++pol) {
        const QString name = I18n::tr(pol == 0 ? "phg_epol" : "phg_hpol");
        const opt::PhcGap &gap = w.gap[pol];
        if (!gap.below) { lines << I18n::tr("phg_pol_nogap").arg(name); continue; }
        lines << I18n::tr("phg_pol").arg(name, num(a / gap.hi, 1), num(a / gap.lo, 1));
        bool any = false;
        for (const opt::PhcGuide &g : w.guides) {
            if (g.e != (pol == 0)) continue;
            any = true;
            double lo = 1e300, hi = 0.0, ng = 1e300;
            for (size_t k = 0; k < g.freq.size(); ++k) {
                if (!g.guided[k]) continue;
                lo = std::min(lo, g.freq[k]);
                hi = std::max(hi, g.freq[k]);
                const double n = std::fabs(opt::phcGroupIndex(w, g, int(k)));
                if (n > 0.0) ng = std::min(ng, n);
            }
            lines << I18n::tr("phg_mode").arg(I18n::tr(g.odd ? "phg_odd" : "phg_even"), num(a / hi, 1), num(a / lo, 1), num(lo, 4), num(hi, 4),
                                                ng < 1e300 ? I18n::tr("phg_ng").arg(num(ng, 1)) : I18n::tr("phg_ng_none"));
        }
        if (!any) lines << I18n::tr("phg_none");
    }
    if (!w.guides.empty())
        lines << I18n::tr("phg_note").arg(w.gap[0].below && w.gap[1].below ? "Ez / Hz" : w.gap[0].below ? "Ez" : "Hz", num(100.0 * m_result->change, 2))
              << I18n::tr("phg_plot_note");
    lines << I18n::tr("phg_limit");
    m_status->setText(lines.join('\n'));
    {
        const QSignalBlocker b(m_pol);
        const QVariant keep = m_pol->currentData();
        m_pol->clear();
        for (int pol = 0; pol < 2; ++pol)
            if (w.gap[pol].below) m_pol->addItem(I18n::tr(pol == 0 ? "phg_epol" : "phg_hpol"), pol);
        m_pol->setCurrentIndex(std::max(0, m_pol->findData(keep)));
    }
    showModes();
}

void PhcGuidePanel::showModes()
{
    if (!m_result) return;
    const bool e = m_pol->currentData().toInt() == 0;
    const QVariant keep = m_mode->currentData();
    bool same = false;
    {
        const QSignalBlocker b(m_mode);
        m_mode->clear();
        for (size_t i = 0; i < m_result->w.guides.size(); ++i) {
            const opt::PhcGuide &g = m_result->w.guides[i];
            if (g.e == e) m_mode->addItem(I18n::tr("phg_pick").arg(m_mode->count() + 1).arg(I18n::tr(g.odd ? "phg_odd" : "phg_even")), int(i));
        }
        const int old = m_shown == m_result.get() ? m_mode->findData(keep) : -1;
        same = old >= 0;                                          // 見ていた点を保つ
        m_mode->setCurrentIndex(-1);
        if (same) m_mode->setCurrentIndex(old);
    }
    m_shown = m_result.get();
    m_fieldBox->setVisible(m_mode->count() > 0);
    if (same || m_mode->count() == 0) showPlot();
    else m_mode->setCurrentIndex(0);
}

void PhcGuidePanel::clearFdtd()
{
    m_fdtdPoints.clear();
    m_fdtdNote->clear();
    m_fdtdNote->hide();
}

void PhcGuidePanel::overlayFdtd()
{
    if (!m_result || !m_result->error.isEmpty()) return;
    clearFdtd();
    const OpticalOpts &o = m_p->optical();
    m_fdtdA = o.phcA_nm;
    const auto say = [this](const QString &text) {
        m_fdtdNote->setText(text);
        m_fdtdNote->show();
        showPlot();
    };
    if (!matchesPhcScene(*m_p, phcScene(o))) return say(I18n::tr("phg_f_shape"));
    const QFileInfo file(QDir(Runner::resolveWorkingDir(m_p, RunConfig{})).filePath(QStringLiteral("test.snp")));
    if (!file.exists()) return say(I18n::tr("phg_f_none"));
    TouchstoneData d;
    const GeneralOpts &q = m_p->general();
    const auto same = [](double x, double y) { return std::fabs(x - y) <= 1e-4 * std::fabs(y); };
    if (!Touchstone::read(file.filePath(), &d, nullptr, int(m_p->probes().size())) || d.ports != m_p->probes().size()
        || d.freqHz.size() != q.f1div + 1 || !same(d.freqHz.first(), q.f1min) || !same(d.freqHz.last(), q.f1max))
        return say(I18n::tr("phg_f_other").arg(file.fileName()));
    const PhcMeasured m = phcMeasure(d, m_p->probes(), o.phcA_nm * 1e-9);
    if (m.points.isEmpty()) return say(I18n::tr("phg_f_empty"));
    m_fdtdPoints = m.points;
    m_fdtdPol = o.phcSlabPol == 0 ? 1 : 0;
    // 同じ波数で最も近い偶モード (波源が励振するもの) と比べる
    std::vector<double> diff;
    const opt::PhcWaveguide &w = m_result->w;
    for (const QPointF &p : m.points) {
        const double x = p.x() / 0.5 * double(w.k.size() - 1);
        const size_t i = std::min(w.k.size() - 2, size_t(x));
        double best = -1.0;
        for (const opt::PhcGuide &g : w.guides) {
            if (g.odd || g.e != (m_fdtdPol == 0) || !g.guided[i] || !g.guided[i + 1]) continue;
            const double f = g.freq[i] + (x - double(i)) * (g.freq[i + 1] - g.freq[i]), e = std::fabs(p.y() / f - 1.0);
            if (best < 0.0 || e < best) best = e;
        }
        if (best >= 0.0) diff.push_back(best);
    }
    std::sort(diff.begin(), diff.end());
    QStringList lines{ I18n::tr("phg_f_done").arg(QLocale().toString(file.lastModified(), QLocale::ShortFormat)).arg(m.points.size()).arg(m.dropped) };
    if (!diff.empty()) lines << I18n::tr("phg_f_diff").arg(num(100.0 * diff[diff.size() / 2], 2), num(100.0 * diff.back(), 2)).arg(diff.size());
    if (o.phcFdtdSlab) lines << I18n::tr("phx_approx");
    if (QFileInfo(m_p->filePath()).lastModified() > file.lastModified()) lines << I18n::tr("phg_f_old");
    {   // 重ねた偏光のグラフを出す
        const int row = m_pol->findData(m_fdtdPol);
        if (row >= 0) m_pol->setCurrentIndex(row);
    }
    say(lines.join('\n'));
}

int PhcGuidePanel::at() const
{
    if (!m_result || m_mode->currentIndex() < 0) return -1;
    const std::vector<bool> &on = m_result->w.guides[size_t(m_mode->currentData().toInt())].guided;
    int left = m_k->value();
    for (size_t k = 0; k < on.size(); ++k)
        if (on[k] && left-- == 0) return int(k);
    return -1;
}

void PhcGuidePanel::showField()
{
    const int k = at();
    const double a = m_p->optical().phcA_nm;
    if (k < 0 || !(a > 0.0)) return;
    const opt::PhcWaveguide &w = m_result->w;
    const opt::PhcGuide &g = w.guides[size_t(m_mode->currentData().toInt())];
    const opt::PhcGuideField f = opt::phcGuideField(w, g, k, kGrid, kHalf);
    if (f.snapshot.empty()) return;
    const double ng = opt::phcGroupIndex(w, g, k);
    const QString name = g.e ? "Ez" : "Hz";
    m_point->setText(I18n::tr("phg_point").arg(num(w.k[size_t(k)], 4), num(a / g.freq[size_t(k)], 1),
                                               ng == 0.0 ? I18n::tr("phg_ng_stop") : I18n::tr("phg_ng_at").arg(num(ng, 1)), name, num(100.0 * f.inside, 0)));
    const bool amplitude = m_what->currentIndex() == 1;
    QVector<double> cells(kGrid * kGrid);
    for (int j = 0; j < kGrid; ++j)                              // 図の行は上から
        for (int i = 0; i < kGrid; ++i) {
            const size_t from = size_t(j) * kGrid + size_t(i);
            cells[(kGrid - 1 - j) * kGrid + i] = amplitude ? f.amplitude[from] : 0.5 * (1.0 + f.snapshot[from]);
        }
    m_map->setData(cells, kGrid, kGrid);
    m_map->setTitle(I18n::tr("phg_map").arg(amplitude ? QStringLiteral("|%1|").arg(name) : name));
    m_map->setLegend(amplitude ? QStringLiteral("|%1|").arg(name) : name, QString(), amplitude ? "1" : "+1", amplitude ? "0" : "-1");
    QVector<QLineF> edges;
    const Input &in = m_result->in;
    const double pitch = in.c.lattice == 1 ? 1.0 : std::sqrt(3.0) / 2.0;
    const int rows = 9;                                          // 計算したセル。隣の導波路は図の外か端にかかる
    for (int q = -2 * rows; q <= 2 * rows; ++q)
        for (int p = -14; p <= 14; ++p) {
            // q 番目の列。導波路 (rows 列ごと) を 1 つ越えるたびに、間隔の変化のぶんずれる
            const int cell = int(std::floor(double(q) / rows)), inner = q - cell * rows;
            const double y = pitch * (q + 2.0 * (in.width - 1.0) * cell + (inner ? in.width - 1.0 : 0.0));
            const double x = p + (in.c.lattice == 1 ? 0.0 : 0.5 * q), r = inner ? in.c.rOverA : in.row;
            if (!(r > 0.0) || std::fabs(x) > kHalf + 1.0 || std::fabs(y) > kHalf + 1.0) continue;
            const int n = 36;
            for (int s = 0; s < n; ++s) {
                const auto pt = [&](int t) {
                    const double z = 2.0 * std::acos(-1.0) * t / n;
                    return QPointF(0.5 + (x + r * std::cos(z)) / (2.0 * kHalf), 0.5 - (y + r * std::sin(z)) / (2.0 * kHalf));
                };
                const QLineF l(pt(s), pt(s + 1));
                const auto in01 = [](const QPointF &z) { return z.x() >= 0.0 && z.x() <= 1.0 && z.y() >= 0.0 && z.y() <= 1.0; };
                if (in01(l.p1()) && in01(l.p2())) edges.push_back(l);
            }
        }
    m_map->setLines(edges);
}

void PhcGuidePanel::showPlot()
{
    if (!m_result || m_pol->currentIndex() < 0) return;
    const opt::PhcWaveguide &w = m_result->w;
    const int pol = m_pol->currentData().toInt();
    if (!w.gap[pol].below) return;
    QVector<MiniSeries> series;
    const double bottom = 0.98 * *std::min_element(w.lo[pol].begin(), w.lo[pol].end());
    const double top = *std::max_element(w.hi[pol].begin(), w.hi[pol].end());
    for (const auto *edge : { &w.lo[pol], &w.hi[pol] }) {
        MiniSeries s;
        s.color = QColor("#9A9A9A");
        if (edge == &w.lo[pol]) s.label = I18n::tr("phg_edge");
        for (size_t k = 0; k < edge->size(); ++k) s.pts.push_back({ w.k[k], (*edge)[k] });
        series.push_back(s);
    }
    bool named[2] = { false, false };
    for (const opt::PhcGuide &g : w.guides) {
        if (g.e != (pol == 0)) continue;
        MiniSeries s;
        s.color = QColor(g.odd ? "#C42B1C" : "#0078D4");
        for (size_t k = 0; k <= g.freq.size(); ++k) {            // ギャップから出た所で線を切る
            if (k < g.freq.size() && g.guided[k]) { s.pts.push_back({ w.k[k], g.freq[k] }); continue; }
            if (s.pts.isEmpty()) continue;
            if (!named[g.odd]) s.label = I18n::tr(g.odd ? "phg_odd" : "phg_even");
            named[g.odd] = true;
            series.push_back(s);
            s.pts.clear();
            s.label.clear();
        }
    }
    // 周波数 a/λ = (ka/2π)/n
    const double clad = std::max(m_p->optical().phcSlabTop, m_p->optical().phcSlabBottom);
    if (clad > 0.0 && bottom * clad < 0.5) {
        MiniSeries s;
        s.color = QColor("#107C10");
        s.dashed = true;
        s.label = I18n::tr("phg_light").arg(QString::number(clad, 'g', 4));
        const double end = std::min(0.5, top * clad);
        s.pts = { { bottom * clad, bottom }, { end, end / clad } };
        series.push_back(s);
    }
    if (const int k = at(); k >= 0) {
        MiniSeries s;
        s.color = QColor("#000000");
        s.markers = true;
        s.label = I18n::tr("phg_selected");
        s.pts = { { w.k[size_t(k)], w.guides[size_t(m_mode->currentData().toInt())].freq[size_t(k)] } };
        series.push_back(s);
    }
    if (!m_fdtdPoints.isEmpty() && m_fdtdPol == pol) {
        MiniSeries s;
        s.color = QColor("#8764B8");
        s.markers = true;
        s.line = false;
        s.label = I18n::tr("phg_fdtd_label");
        s.pts = m_fdtdPoints;
        series.push_back(s);
    }
    m_plot->setLabels(I18n::tr("phg_x"), I18n::tr("phg_y"));
    m_plot->setYRange(bottom, top + 0.15 * (top - bottom));      // 上の余白は凡例のぶん
    m_plot->setSeries(series);
    showField();
}

bool PhcGuidePanel::exportCsv(const QString &path, QString *err) const
{
    const double a = m_p->optical().phcA_nm;
    if (!m_result || !m_result->error.isEmpty() || m_result->w.guides.empty() || !(a > 0.0)) return false;
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) { if (err) *err = f.errorString(); return false; }
    QTextStream t(&f);
    t << "polarization,parity,mode,k*a/2pi,a/lambda,lambda [nm],group index\n";
    const opt::PhcWaveguide &w = m_result->w;
    int mode = 0;
    for (const opt::PhcGuide &g : w.guides) {
        ++mode;
        for (size_t k = 0; k < g.freq.size(); ++k) {
            if (!g.guided[k]) continue;
            const double ng = opt::phcGroupIndex(w, g, int(k));
            t << (g.e ? "E" : "H") << ',' << (g.odd ? "odd" : "even") << ',' << mode << ',' << QString::number(w.k[k], 'g', 9) << ','
              << QString::number(g.freq[k], 'g', 9) << ',' << QString::number(a / g.freq[k], 'g', 9) << ',' << (ng == 0.0 ? QString() : QString::number(ng, 'g', 9)) << '\n';
        }
    }
    t.flush();
    if (!f.commit()) { if (err) *err = f.errorString(); return false; }
    return true;
}
