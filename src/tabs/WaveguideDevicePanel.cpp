// WaveguideDevicePanel.cpp
#include "WaveguideDevicePanel.h"
#include "../core/Project.h"
#include "../I18n.h"
#include "../optics/MaterialDispersion.h"
#include "../optics/WaveguideDevice.h"
#include "../widgets/MiniPlot.h"
#include "TabHelpers.h"
#include "Worker.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <tuple>

using namespace ofd;
namespace opt = ofd::optics;

static const bool s_keys = [] {
    I18n::reg("wgd_section", "断面 (幅 × 高さ [nm])", "Cross-section (width × height [nm])");
    I18n::reg("wgd_core", "コア", "Core");
    I18n::reg("wgd_clad", "クラッド", "Cladding");
    I18n::reg("wgd_run", "断面から計算", "Compute from the cross-section");
    I18n::reg("wgd_running", "計算しています…", "Computing…");
    I18n::reg("wgd_idle", "波長 %1 nm (波長範囲の中央) で断面の固有モードを解きます。数秒かかります。",
              "Solves the modes of the cross-section at %1 nm (the middle of the wavelength range). It takes a few seconds.");
    I18n::reg("wgd_e_input", "幅・高さ・波長には正の値を入れてください。", "Enter positive values for the width, height and wavelength.");
    I18n::reg("wgd_e_material", "波長 %1 nm は、コアかクラッドの材料データの範囲外です。",
              "%1 nm is outside the data range of the core or cladding material.");
    I18n::reg("wgd_e_mode", "この断面は、波長 %1 nm で TE の基本モードを導きません。",
              "This cross-section does not guide the fundamental TE mode at %1 nm.");
    I18n::reg("wgd_e_couple", "隙間 %1 nm の結合率を求められませんでした。", "The coupling for a gap of %1 nm could not be found.");
    I18n::reg("wgd_e_device", "半径・隙間・アーム長差には正の値を入れてください。", "Enter positive values for the radius, gap and arm-length difference.");
    I18n::reg("wgd_e_none", "調べるモードにチェックを付けてください。", "Check the modes to look for.");
    I18n::reg("wgd_mode", "%1: neff %2、コアに入る割合 %3%、実効断面積 %4 µm²", "%1: neff %2, %3% in the core, effective area %4 µm²");
    I18n::reg("wgd_mode_no", "%1: この断面では導かれません", "%1: not guided by this cross-section");
    I18n::reg("wgd_group", "%1 の群屈折率 %2、温度係数 dneff/dT = %3 /K", "%1 group index %2, temperature coefficient dneff/dT = %3 /K");
    I18n::reg("wgd_loss", "損失 %1 dB/cm では、強さが半分になる長さは %2 cm", "At %1 dB/cm the power halves over %2 cm");
    I18n::reg("wgd_guide", "導波路 (TE 基本モード): neff %1、群屈折率 %2", "Waveguide (fundamental TE): neff %1, group index %2");
    I18n::reg("wgd_kappa", "隙間 %1 nm の結合率 κ² = %2 (%3)", "Coupling of the %1 nm gap: κ² = %2 (%3)");
    I18n::reg("wgd_two", "ドロップ側も同じ隙間", "the drop side has the same gap");
    I18n::reg("wgd_one", "スルーだけの 1 結合器", "one coupler, through port only");
    I18n::reg("wgd_ring", "FSR %1 nm、共振の幅 %2 nm、フィネス %3、Q値 %4", "FSR %1 nm, resonance width %2 nm, finesse %3, Q %4");
    I18n::reg("wgd_ring_broad", "FSR %1 nm。結合が強く、共振の半値幅が決まりません。",
              "FSR %1 nm. The coupling is so strong that the resonance has no half width.");
    I18n::reg("wgd_shift", "温度で共振は %1 nm/K 動きます", "Temperature moves the response by %1 nm/K");
    I18n::reg("wgd_mzi", "FSR %1 nm (アーム長差 %2 µm)", "FSR %1 nm (arm-length difference %2 µm)");
    I18n::reg("wgd_thermo", "熱光学: 位相 π に要る 温度差 × ヒーターの長さ = %1 K·mm (長さ 100 µm なら %2 K)",
              "Thermo-optic: a phase of π needs temperature × heater length = %1 K·mm (%2 K for 100 µm)");
    I18n::reg("wgd_electro", "電気光学: 位相 π に要る Δneff × 長さ = %1 µm。キャリアによる屈折率の変化は「連成解析」タブのプラズマ効果で計算します。",
              "Electro-optic: a phase of π needs Δneff × length = %1 µm. The index change by carriers is computed under the plasma effect on the Multiphysics tab.");
    I18n::reg("wgd_note", "半ベクトル近似の直線導波路の値です。曲がりによる損失と結合器の損失は入っていません。",
              "Values of a straight guide in the semi-vector approximation. Bending loss and coupler loss are not included.");
    I18n::reg("wgd_through", "スルー", "Through");
    I18n::reg("wgd_drop", "ドロップ", "Drop");
    I18n::reg("wgd_out1", "出力 1", "Output 1");
    I18n::reg("wgd_out2", "出力 2", "Output 2");
    I18n::reg("wgd_x", "波長 [nm]", "wavelength [nm]");
    I18n::reg("wgd_y", "透過 [dB]", "transmission [dB]");
    return true;
}();

struct WaveguideDevicePanel::Input {
    Kind kind = Modes;
    opt::StripGuide guide;
    double loss = 0.0, radius_um = 0.0, gap_nm = 0.0, deltaL_um = 0.0;
    bool want[4] = { false, false, false, false };    // TE0 TE1 TM0 TM1
    bool drop = false;
    // 結果が変わる入力だけの比較 (表示の選び方は入れない)
    auto key() const
    {
        return std::make_tuple(int(kind), guide.width_um, guide.height_um, guide.coreId, guide.cladId, guide.lambda_um,
                               kind == Modes ? 0.0 : loss, kind == Ring ? radius_um : 0.0, kind == Ring ? gap_nm : 0.0,
                               kind == Mzi ? deltaL_um : 0.0, kind == Ring && drop);
    }
};

struct WaveguideDevicePanel::Result {
    Input in;
    QString error;                       // 訳した文
    std::vector<opt::GuideMode> te, tm;
    opt::GuideIndex teIndex, tmIndex;
    double kappa = 0.0;
    opt::RingValues ring;
    std::vector<opt::SweepPoint> sweep;
};

WaveguideDevicePanel::Result WaveguideDevicePanel::solve(const Input &in)
{
    Result r;
    r.in = in;
    if (in.kind == Modes) {
        r.te = opt::guideModes(in.guide, true, 2);
        r.tm = opt::guideModes(in.guide, false, 2);
        if (!r.te.empty()) r.teIndex = opt::guideIndex(in.guide, true);
        if (!r.tm.empty()) r.tmIndex = opt::guideIndex(in.guide, false);
        return r;
    }
    const double nm = in.guide.lambda_um * 1000.0;
    r.teIndex = opt::guideIndex(in.guide, true);
    if (!r.teIndex.valid) {
        r.error = I18n::tr("wgd_e_mode").arg(nm);
        return r;
    }
    opt::Waveguide wg;
    wg.neff = r.teIndex.neff;
    wg.ng = r.teIndex.ng;
    wg.lambda0_nm = nm;
    wg.loss_dBcm = in.loss;
    if (in.kind == Mzi) {
        opt::MachZehnder m;
        m.wg = wg;
        m.length1_um = 0.0;
        m.length2_um = in.deltaL_um;
        const double fsr = opt::analyticFsr_nm(nm, wg.ng, in.deltaL_um);
        const double half = std::min(1.5 * fsr, 0.03 * nm);
        r.sweep = opt::sweepMzi(m, nm - half, nm + half, 1201);
        return r;
    }
    const opt::CouplingFit c = opt::parallelCoupling(in.guide, true, in.gap_nm / 1000.0);
    if (!c.valid) {
        r.error = I18n::tr("wgd_e_couple").arg(in.gap_nm);
        return r;
    }
    opt::RingResonator ring;
    ring.wg = wg;
    ring.radius_um = in.radius_um;
    ring.kappa1 = r.kappa = opt::ringKappa(c, in.radius_um);
    ring.kappa2 = in.drop ? r.kappa : 0.0;
    r.ring = opt::ringValues(ring);
    const double fsr = opt::analyticFsr_nm(nm, wg.ng, ring.circumference_um());
    // 共振の幅に 8 点以上。Q が高いときは点を増やす
    const double half = std::min(1.2 * fsr, 0.03 * nm);
    const double points = r.ring.valid ? 16.0 * half / r.ring.fwhm_nm : 0.0;
    r.sweep = opt::sweepRing(ring, nm - half, nm + half, int(std::min(40000.0, std::max(1201.0, points))));
    return r;
}

WaveguideDevicePanel::~WaveguideDevicePanel()
{
    if (m_thread) m_thread->wait();
}

WaveguideDevicePanel::WaveguideDevicePanel(Project *project, Kind kind, QWidget *parent)
    : QWidget(parent), m_p(project), m_kind(kind)
{
    setObjectName(kind == Modes ? "wgdModes" : kind == Ring ? "wgdRing" : "wgdMzi");
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    auto *row = new QHBoxLayout;
    row->addWidget(new QLabel(I18n::tr("wgd_section"), this));
    m_w = new QLineEdit(this);
    m_h = new QLineEdit(this);
    m_w->setObjectName("wgdWidth");
    m_h->setObjectName("wgdHeight");
    for (QLineEdit *e : { m_w, m_h }) {
        e->setMaximumWidth(64);
        if (e == m_h) row->addWidget(new QLabel(QString::fromUtf8("×"), this));
        row->addWidget(e);
        connect(e, &QLineEdit::editingFinished, this, [this, e] {
            if (m_updating) return;
            bool ok = false;
            const double x = e->text().toDouble(&ok);
            double &to = e == m_w ? m_p->optical().wgWidth_nm : m_p->optical().wgHeight_nm;
            if (ok && x > 0 && x != to) {
                to = x;
                m_p->touch();
            }
            refresh();
        });
    }
    m_core = new QComboBox(this);
    m_clad = new QComboBox(this);
    for (QComboBox *c : { m_core, m_clad }) {
        for (const opt::MaterialInfo &m : opt::materials()) c->addItem(QString::fromUtf8(m.id));
        row->addWidget(new QLabel(I18n::tr(c == m_core ? "wgd_core" : "wgd_clad"), this));
        row->addWidget(c);
        connect(c, QOverload<int>::of(&QComboBox::activated), this, [this, c] {
            (c == m_core ? m_p->optical().wgCore : m_p->optical().wgClad) = c->currentText();
            m_p->touch();
        });
    }
    m_core->setObjectName("wgdCore");
    m_clad->setObjectName("wgdClad");
    row->addStretch(1);
    v->addLayout(row);
    m_run = new QPushButton(I18n::tr("wgd_run"), this);
    m_run->setObjectName("wgdRun");
    connect(m_run, &QPushButton::clicked, this, &WaveguideDevicePanel::compute);
    auto *b = new QHBoxLayout;
    b->addWidget(m_run);
    b->addStretch(1);
    v->addLayout(b);
    m_status = new QLabel(this);
    m_status->setObjectName("wgdStatus");
    m_status->setWordWrap(true);
    m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    v->addWidget(m_status);
    m_plot = new MiniPlot(this);
    m_plot->setMinimumHeight(180);
    m_plot->setLabels(I18n::tr("wgd_x"), I18n::tr("wgd_y"));
    m_plot->hide();
    v->addWidget(m_plot);
    connect(m_p, &Project::changed, this, &WaveguideDevicePanel::refresh);
    connect(m_p, &Project::loaded, this, &WaveguideDevicePanel::refresh);
    refresh();
}

WaveguideDevicePanel::Input WaveguideDevicePanel::input() const
{
    const OpticalOpts &o = m_p->optical();
    Input in;
    in.kind = m_kind;
    in.guide.width_um = o.wgWidth_nm / 1000.0;
    in.guide.height_um = o.wgHeight_nm / 1000.0;
    in.guide.coreId = o.wgCore.toStdString();
    in.guide.cladId = o.wgClad.toStdString();
    in.guide.lambda_um = 0.5 * (o.lambdaMin + o.lambdaMax) / 1000.0;
    // 薄いコアでも高さに 8 セル。幅と高さの大きいほうが 1.2 µm を越えるときは粗くする
    in.guide.grid_um = std::min(0.02 * std::max(1.0, std::max(in.guide.width_um, in.guide.height_um) / 1.2),
                                std::min(in.guide.width_um, in.guide.height_um) / 8.0);
    in.loss = o.wgLoss_dBcm;
    in.radius_um = o.ringRadius_um;
    in.gap_nm = o.ringGap_nm;
    in.deltaL_um = o.mziDeltaL_um;
    in.want[0] = o.wgTE0; in.want[1] = o.wgTE1;
    in.want[2] = o.wgTM0; in.want[3] = o.wgTM1;
    in.drop = o.ringDropPort;
    return in;
}

void WaveguideDevicePanel::compute()
{
    if (m_thread) return;
    m_result.reset();
    const Input in = input();
    auto r = std::make_unique<Result>();
    r->in = in;
    double n = 0.0;
    if (!(in.guide.width_um > 0) || !(in.guide.height_um > 0) || !(in.guide.lambda_um > 0))
        r->error = I18n::tr("wgd_e_input");
    else if ((m_kind == Ring && (!(in.radius_um > 0) || !(in.gap_nm > 0))) || (m_kind == Mzi && !(in.deltaL_um > 0)))
        r->error = I18n::tr("wgd_e_device");
    else if (!opt::refractiveIndex(in.guide.coreId.c_str(), in.guide.lambda_um, n)
             || !opt::refractiveIndex(in.guide.cladId.c_str(), in.guide.lambda_um, n))
        r->error = I18n::tr("wgd_e_material").arg(in.guide.lambda_um * 1000.0);
    if (!r->error.isEmpty()) {
        m_result = std::move(r);
        show_();
        return;
    }
    Result *out = r.release();
    m_thread = createWorker([in, out] { *out = solve(in); });
    m_thread->setParent(this);
    connect(m_thread, &QThread::finished, this, [this, out] {
        m_thread->deleteLater();
        m_thread = nullptr;
        m_result.reset(out);
        refresh();
    });
    m_run->setEnabled(false);
    m_status->setText(I18n::tr("wgd_running"));
    m_plot->hide();
    m_thread->start();
}

void WaveguideDevicePanel::refresh()
{
    const OpticalOpts &o = m_p->optical();
    m_updating = true;
    if (!m_w->hasFocus()) m_w->setText(QString::number(o.wgWidth_nm, 'g', 8));
    if (!m_h->hasFocus()) m_h->setText(QString::number(o.wgHeight_nm, 'g', 8));
    m_core->setCurrentText(o.wgCore);
    m_clad->setCurrentText(o.wgClad);
    m_updating = false;
    if (m_thread) return;
    if (m_result && m_result->in.key() != input().key()) m_result.reset();   // 条件が変わった
    show_();
}

void WaveguideDevicePanel::show_()
{
    m_run->setEnabled(true);
    m_plot->hide();
    if (!m_result) {
        m_status->setText(I18n::tr("wgd_idle").arg(input().guide.lambda_um * 1000.0));
        return;
    }
    const Result &r = *m_result;
    if (!r.error.isEmpty()) {
        m_status->setText(r.error);
        return;
    }
    const Input now = input();
    const auto num = [](double x, int digits) { return QString::number(x, 'g', digits); };
    QStringList lines;
    if (m_kind == Modes) {
        const char *name[4] = { "TE0", "TE1", "TM0", "TM1" };
        for (int k = 0; k < 4; ++k) {
            if (!now.want[k]) continue;
            const std::vector<opt::GuideMode> &list = k < 2 ? r.te : r.tm;
            const size_t order = size_t(k % 2);
            if (order >= list.size()) {
                lines << I18n::tr("wgd_mode_no").arg(name[k]);
                continue;
            }
            lines << I18n::tr("wgd_mode").arg(name[k], QString::number(list[order].neff, 'f', 4),
                                               QString::number(100 * list[order].gamma, 'f', 0), num(list[order].aeff_um2, 3));
            const opt::GuideIndex &g = k < 2 ? r.teIndex : r.tmIndex;
            if (order == 0 && g.valid)
                lines << I18n::tr("wgd_group").arg(name[k], QString::number(g.ng, 'f', 3), num(g.dneffdT_perK, 3));
        }
        if (lines.isEmpty()) lines << I18n::tr("wgd_e_none");
        else if (now.loss > 0) lines << I18n::tr("wgd_loss").arg(num(now.loss, 4), num(3.0103 / now.loss, 3));
        m_status->setText((lines << I18n::tr("wgd_note")).join('\n'));
        return;
    }
    const double nm = r.in.guide.lambda_um * 1000.0, ng = r.teIndex.ng;
    lines << I18n::tr("wgd_guide").arg(QString::number(r.teIndex.neff, 'f', 4), QString::number(ng, 'f', 3));
    const OpticalOpts &o = m_p->optical();
    const double shift = nm * r.teIndex.dneffdT_perK / ng;
    MiniSeries a, b;
    b.color = QColor("#C42B1C");
    if (m_kind == Ring) {
        const double fsr = opt::analyticFsr_nm(nm, ng, 2 * 3.14159265358979323846 * r.in.radius_um);
        lines << I18n::tr("wgd_kappa").arg(num(r.in.gap_nm, 5), num(r.kappa * r.kappa, 3), I18n::tr(r.in.drop ? "wgd_two" : "wgd_one"));
        lines << (r.ring.valid ? I18n::tr("wgd_ring").arg(num(fsr, 4), num(r.ring.fwhm_nm, 3), num(r.ring.finesse, 3),
                                                           QString::number(r.ring.qFactor, 'f', 0))
                               : I18n::tr("wgd_ring_broad").arg(num(fsr, 4)));
        lines << I18n::tr("wgd_shift").arg(num(shift, 3));
        a.label = I18n::tr("wgd_through");
        b.label = I18n::tr("wgd_drop");
    } else {
        lines << I18n::tr("wgd_mzi").arg(num(opt::analyticFsr_nm(nm, ng, r.in.deltaL_um), 4), num(r.in.deltaL_um, 5));
        if (o.mziThermo) {
            const double kelvinMm = 0.5 * r.in.guide.lambda_um / r.teIndex.dneffdT_perK / 1000.0;
            lines << I18n::tr("wgd_thermo").arg(num(kelvinMm, 3), num(kelvinMm / 0.1, 3));
        }
        if (o.mziElectro) lines << I18n::tr("wgd_electro").arg(num(0.5 * r.in.guide.lambda_um, 3));
        a.label = I18n::tr("wgd_out1");
        b.label = I18n::tr("wgd_out2");
    }
    for (const opt::SweepPoint &p : r.sweep) {
        a.pts << QPointF(p.lambda_nm, std::max(-60.0, p.through_dB));
        b.pts << QPointF(p.lambda_nm, std::max(-60.0, p.drop_dB));
    }
    QVector<MiniSeries> s;
    if (m_kind == Mzi || o.ringThruPort) s << a;
    if (m_kind == Mzi || r.in.drop) s << b;
    m_plot->setSeries(s);
    m_plot->setVisible(!s.isEmpty() && !r.sweep.empty());
    m_status->setText((lines << I18n::tr("wgd_note")).join('\n'));
}
