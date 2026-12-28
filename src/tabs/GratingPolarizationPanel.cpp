// GratingPolarizationPanel.cpp
#include "GratingPolarizationPanel.h"

#include "../I18n.h"
#include "../core/Project.h"
#include "../kernel/Runner.h"
#include "../widgets/MiniPlot.h"

#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTextStream>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace {

using ofd::I18n;

const bool s_i18n = [] {
    I18n::reg("gpol_title", "偏光角 ψ で入射したときの次数ごとの偏光", "Polarisation of each order for the angle ψ");
    I18n::reg("gpol_hint",
        "計算が終わった結果から出します。orcwa は TE と TM を両方解くので、ψ を変えても計算し直す必要はありません。",
        "Taken from a finished run. orcwa solves both TE and TM, so changing ψ needs no new run.");
    I18n::reg("gpol_read", "計算結果を読む", "Read the results");
    I18n::reg("gpol_save", "全波長を CSV に保存…", "Save all wavelengths as CSV…");
    I18n::reg("gpol_refl", "反射側", "Reflected side");
    I18n::reg("gpol_trans", "透過側", "Transmitted side");
    I18n::reg("gpol_none", "rcwa_amplitudes.csv がありません (%1)。このプロジェクトを RCWA で計算してから読んでください。古い orcwa はこのファイルを出しません。",
              "There is no rcwa_amplitudes.csv in %1. Run this project with RCWA first. An older orcwa does not write this file.");
    I18n::reg("gpol_noorders", "同じフォルダーに rcwa_orders.csv が無いので、設定との照合ができません。",
              "There is no rcwa_orders.csv next to it, so the settings cannot be checked against the results.");
    I18n::reg("gpol_mismatch",
        "今の周期・入射角・層の設定では、計算結果の効率を再現できません (%1 で %2 の差)。計算の後で設定が変わっています。計算し直してください。",
        "The present period, angles and layers do not reproduce the efficiencies of the results (off by %2 at %1). The settings have "
        "changed since the run. Run it again.");
    I18n::reg("gpol_ok", "%1 の結果です。今の設定と効率が一致することを確かめました。", "Results of %1. Their efficiencies agree with the present settings.");
    I18n::reg("gpol_c_order", "次数 (m, n)", "Order (m, n)");
    I18n::reg("gpol_c_angle", "法線からの角度", "Angle from the normal");
    I18n::reg("gpol_c_azimuth", "方位", "Azimuth");
    I18n::reg("gpol_c_eff", "効率", "Efficiency");
    I18n::reg("gpol_c_axis", "偏光の向き (p から)", "Direction (from p)");
    I18n::reg("gpol_c_ell", "楕円率角", "Ellipticity angle");
    I18n::reg("gpol_c_kind", "偏光", "Polarisation");
    I18n::reg("gpol_linear", "直線", "Linear");
    I18n::reg("gpol_circ", "円 (%1)", "Circular (%1)");
    I18n::reg("gpol_ellip", "楕円 (%1)", "Elliptic (%1)");
    I18n::reg("gpol_ccw", "左回り", "counter-clockwise");
    I18n::reg("gpol_cw", "右回り", "clockwise");
    I18n::reg("gpol_legend",
        "向きは、その次数の進む向きに対する p の方向から s の方向へ測った角度です。回る向きは、光が来る側を向いて見たものです。",
        "The direction is measured from p towards s of each order. The sense of rotation is seen looking towards the source.");
    I18n::reg("gpol_cross", "0 次のうち、入射と直交する偏光に変わった割合: %1 %。", "Share of the zeroth order turned into the crossed polarisation: %1 %.");
    I18n::reg("gpol_ellipso", "0 次の反射のエリプソメトリー: Ψ = %1°、Δ = %2°。", "Ellipsometry of the zeroth reflected order: Ψ = %1°, Δ = %2°.");
    I18n::reg("gpol_mix", "⚠ TE と TM が混ざる構造です (混ざりの割合 %1 %)。Ψ と Δ だけでは反射を表せません。",
              "⚠ The structure mixes TE and TM (%1 %). Ψ and Δ alone do not describe the reflection.");
    I18n::reg("gpol_x", "波長 [nm]", "Wavelength [nm]");
    I18n::reg("gpol_y", "角度 [°]", "Angle [°]");
    I18n::reg("gpol_write", "書き込めません: %1", "Cannot write: %1");
    return true;
}();

const double kC = 299792458.0;
QString num(double v, int digits) { const QString s = QString::number(v, 'f', digits); return s.toDouble() == 0.0 ? QString::number(0.0, 'f', digits) : s; }
double nm(double freqHz) { return kC / freqHz * 1e9; }

// 最初 (last = false) か最後の半無限層の屈折率
double outerIndex(const ofd::OpticalOpts &o, bool last, double freqHz)
{
    const int layer = last ? int(o.rcwaLayerList.size()) : 1;
    if (o.rcwaLayerList.isEmpty()) return 1.0;
    const ofd::RcwaLayer &l = o.rcwaLayerList.at(layer - 1);
    std::vector<ofd::grating::Pole> poles;
    for (const ofd::RcwaPole &q : o.rcwaPoles)
        if (q.layer == layer && q.side == 1) poles.push_back({ q.einf, q.ae_rad_s, q.be_rad_s, q.ce_rad_s });
    const std::complex<double> e = poles.empty() ? std::complex<double>(l.eps1, l.eps1i) : ofd::grating::dispersiveEpsilon(poles, freqHz);
    return std::sqrt(e).real();
}

ofd::grating::Response response(const ofd::rcwa::AmplitudePoint &te, const ofd::rcwa::AmplitudePoint &tm, bool reflected)
{
    ofd::grating::Response r;
    r.m = te.m;
    r.n = te.n;
    for (int k = 0; k < 3; ++k) {
        r.te[k] = reflected ? te.r[k] : te.t[k];
        r.tm[k] = reflected ? tm.r[k] : tm.t[k];
    }
    return r;
}

// 1 つの周波数の、TE と TM がそろった次数
std::vector<std::pair<const ofd::rcwa::AmplitudePoint *, const ofd::rcwa::AmplitudePoint *>>
pairs(const ofd::rcwa::Amplitudes &a, double freqHz)
{
    std::vector<std::pair<const ofd::rcwa::AmplitudePoint *, const ofd::rcwa::AmplitudePoint *>> out;
    for (const ofd::rcwa::AmplitudePoint &p : a.points) {
        if (!p.te || p.freqHz != freqHz) continue;
        for (const ofd::rcwa::AmplitudePoint &q : a.points)
            if (!q.te && q.freqHz == freqHz && q.m == p.m && q.n == p.n) { out.push_back({ &p, &q }); break; }
    }
    return out;
}

QString kind(const ofd::grating::State &s)
{
    const double e = std::fabs(s.ellipticity_deg);
    if (e < 0.05) return I18n::tr("gpol_linear");
    return I18n::tr(e > 44.0 ? "gpol_circ" : "gpol_ellip").arg(I18n::tr(s.ellipticity_deg > 0.0 ? "gpol_ccw" : "gpol_cw"));
}

} // namespace

namespace ofd {

grating::Setup GratingPolarizationPanel::setup(const OpticalOpts &o, double freqHz)
{
    grating::Setup g;
    g.theta_deg = o.rcwaTheta_deg;
    g.phi_deg = o.rcwaPhi_deg;
    g.periodX_m = o.rcwaPeriodX * 1e-9;
    g.periodY_m = rcwaNeeds2D(o) ? o.rcwaPeriodY * 1e-9 : 0.0;
    g.lambda_m = kC / freqHz;
    g.nIn = outerIndex(o, false, freqHz);
    g.nOut = outerIndex(o, true, freqHz);
    return g;
}

GratingPolarizationPanel::GratingPolarizationPanel(Project *project, QWidget *parent)
    : QWidget(parent), m_p(project)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 6, 0, 0);
    const auto text = [this, v](const QString &s) {
        auto *l = new QLabel(s, this);
        l->setWordWrap(true);
        v->addWidget(l);
        return l;
    };
    text(QStringLiteral("<b>%1</b>").arg(I18n::tr("gpol_title")));
    text(I18n::tr("gpol_hint"));
    auto *row = new QHBoxLayout();
    m_read = new QPushButton(I18n::tr("gpol_read"), this);
    m_read->setObjectName(QStringLiteral("gpolRead"));
    row->addWidget(m_read);
    row->addStretch(1);
    v->addLayout(row);
    m_status = text(QString());
    m_status->setObjectName(QStringLiteral("gpolStatus"));

    m_out = new QWidget(this);
    v->addWidget(m_out);
    auto *w = new QVBoxLayout(m_out);
    w->setContentsMargins(0, 0, 0, 0);
    auto *pick = new QHBoxLayout();
    m_freq = new QComboBox(m_out);
    m_freq->setObjectName(QStringLiteral("gpolFreq"));
    m_side = new QComboBox(m_out);
    m_side->setObjectName(QStringLiteral("gpolSide"));
    m_side->addItems({ I18n::tr("gpol_refl"), I18n::tr("gpol_trans") });
    m_save = new QPushButton(I18n::tr("gpol_save"), m_out);
    pick->addWidget(m_freq);
    pick->addWidget(m_side);
    pick->addWidget(m_save);
    pick->addStretch(1);
    w->addLayout(pick);
    m_table = new QTableWidget(0, 7, m_out);
    m_table->setObjectName(QStringLiteral("gpolTable"));
    m_table->setHorizontalHeaderLabels({ I18n::tr("gpol_c_order"), I18n::tr("gpol_c_angle"), I18n::tr("gpol_c_azimuth"), I18n::tr("gpol_c_eff"),
                                         I18n::tr("gpol_c_axis"), I18n::tr("gpol_c_ell"), I18n::tr("gpol_c_kind") });
    m_table->verticalHeader()->setVisible(false);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setMinimumHeight(170);
    w->addWidget(m_table);
    m_zero = new QLabel(m_out);
    m_zero->setObjectName(QStringLiteral("gpolZero"));
    m_zero->setWordWrap(true);
    w->addWidget(m_zero);
    m_plot = new MiniPlot(m_out);
    m_plot->setLabels(I18n::tr("gpol_x"), I18n::tr("gpol_y"));
    m_plot->setMinimumHeight(180);
    w->addWidget(m_plot);
    auto *legend = new QLabel(I18n::tr("gpol_legend"), m_out);
    legend->setWordWrap(true);
    w->addWidget(legend);
    m_out->setVisible(false);
    m_status->setVisible(false);

    connect(m_read, &QPushButton::clicked, this, &GratingPolarizationPanel::load);
    connect(m_freq, &QComboBox::currentIndexChanged, this, &GratingPolarizationPanel::rebuild);
    connect(m_side, &QComboBox::currentIndexChanged, this, &GratingPolarizationPanel::rebuild);
    connect(m_save, &QPushButton::clicked, this, [this] {
        const QString f = QFileDialog::getSaveFileName(this, I18n::tr("gpol_save"), QStringLiteral("rcwa_polarization.csv"), QStringLiteral("CSV (*.csv)"));
        QString err;
        if (!f.isEmpty() && !exportCsv(f, &err)) m_status->setText(I18n::tr("gpol_write").arg(err));
    });
    connect(m_p, &Project::changed, this, &GratingPolarizationPanel::refresh);
    connect(m_p, &Project::loaded, this, [this] { clear(QString(), false); });
}

void GratingPolarizationPanel::clear(const QString &why, bool bad)
{
    m_amps = rcwa::Amplitudes();
    m_orders = rcwa::Orders();
    m_file.clear();
    m_out->setVisible(false);
    m_status->setText(why);
    m_status->setStyleSheet(bad ? QStringLiteral("color:#c0392b;") : QString());
    m_status->setVisible(!why.isEmpty());
}

void GratingPolarizationPanel::setAngle(double psi_deg)
{
    if (psi_deg == m_psi) return;
    m_psi = psi_deg;
    if (m_out->isVisibleTo(this)) rebuild();
}

void GratingPolarizationPanel::load() { loadFrom(Runner::resolveWorkingDir(m_p, RunConfig())); }

bool GratingPolarizationPanel::loadFrom(const QString &dir)
{
    const QString file = QDir(dir).filePath(QStringLiteral("rcwa_amplitudes.csv"));
    const rcwa::Amplitudes amps = rcwa::readAmplitudes(file);
    if (!amps.valid()) { clear(I18n::tr("gpol_none").arg(QDir::toNativeSeparators(dir)), true); return false; }
    const rcwa::Orders orders = rcwa::readOrders(QDir(dir).filePath(QStringLiteral("rcwa_orders.csv")));
    if (!orders.valid()) { clear(I18n::tr("gpol_noorders"), true); return false; }
    m_amps = amps;
    m_orders = orders;
    m_file = file;
    m_loaded = QFileInfo(file).lastModified().toString(QStringLiteral("yyyy-MM-dd HH:mm"));
    {
        const QSignalBlocker b(m_freq);
        m_freq->clear();
        double last = 0.0;
        for (const rcwa::AmplitudePoint &p : m_amps.points) {
            if (p.freqHz == last) continue;
            last = p.freqHz;
            if (m_freq->findData(last) < 0) m_freq->addItem(QStringLiteral("λ = %1 nm").arg(nm(last), 0, 'f', 1), last);
        }
    }
    refresh();
    return m_out->isVisibleTo(this);
}

double GratingPolarizationPanel::worstMismatch(QString *where) const
{
    double worst = 0.0;
    for (int i = 0; i < m_freq->count(); ++i) {
        const double f = m_freq->itemData(i).toDouble();
        const grating::Setup g = setup(m_p->optical(), f);
        const auto each = pairs(m_amps, f);
        for (const rcwa::OrderPoint &o : m_orders.points) {
            if (o.freqHz != f) continue;
            double r = 0.0, t = 0.0;
            for (const auto &q : each) {
                if (q.first->m != o.m || q.first->n != o.n) continue;
                r = grating::state(g, response(*q.first, *q.second, true), true, o.te ? 90.0 : 0.0).efficiency;
                t = grating::state(g, response(*q.first, *q.second, false), false, o.te ? 90.0 : 0.0).efficiency;
            }
            const double d = std::max(std::fabs(r - o.r), std::fabs(t - o.t));
            if (!(d <= worst)) { worst = d; *where = m_freq->itemText(i); }
        }
    }
    return worst;
}

void GratingPolarizationPanel::refresh()
{
    if (m_file.isEmpty()) return;
    QString where;
    const double off = worstMismatch(&where);
    // CSV は 9 桁。設定が同じなら丸めの分しか違わない
    const bool same = off <= 1e-6;
    m_out->setVisible(same);
    m_status->setVisible(true);
    m_status->setStyleSheet(same ? QString() : QStringLiteral("color:#c0392b;"));
    m_status->setText(same ? I18n::tr("gpol_ok").arg(m_loaded) : I18n::tr("gpol_mismatch").arg(where, QString::number(off, 'g', 2)));
    if (same) rebuild();
}

void GratingPolarizationPanel::rebuild()
{
    if (m_freq->count() == 0) return;
    const double f = m_freq->currentData().toDouble();
    const grating::Setup g = setup(m_p->optical(), f);
    const bool reflected = m_side->currentIndex() == 0;
    m_table->setRowCount(0);
    QStringList zero;
    for (const auto &q : pairs(m_amps, f)) {
        const grating::Response a = response(*q.first, *q.second, reflected);
        const grating::State s = grating::state(g, a, reflected, m_psi);
        if (!s.propagates) continue;
        const int r = m_table->rowCount();
        m_table->insertRow(r);
        const bool dark = s.efficiency < 1e-12;           // 光が無い次数の偏光は数値の雑音
        const QString none = QStringLiteral("—");
        const QString cols[7] = { QStringLiteral("(%1, %2)").arg(a.m).arg(a.n), num(s.angle_deg, 2) + QChar(0xB0), num(s.azimuth_deg, 2) + QChar(0xB0),
                                  QString::number(s.efficiency, 'g', 5), dark ? none : num(s.axis_deg, 2) + QChar(0xB0),
                                  dark ? none : num(s.ellipticity_deg, 2) + QChar(0xB0), dark ? none : kind(s) };
        for (int c = 0; c < 7; ++c) {
            auto *it = new QTableWidgetItem(cols[c]);
            if (c > 0 && c < 6) it->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_table->setItem(r, c, it);
        }
        if (a.m != 0 || a.n != 0) continue;
        if (!dark) zero << I18n::tr("gpol_cross").arg(num(100.0 * grating::crossPolarized(s, reflected, m_psi), 3));
        const grating::Ellipsometry e = grating::ellipsometry(g, a);
        if (reflected && e.valid) {
            zero << I18n::tr("gpol_ellipso").arg(num(e.psi_deg, 3), num(e.delta_deg, 2));
            if (e.mixing > 1e-6) zero << I18n::tr("gpol_mix").arg(num(100.0 * e.mixing, 3));
        }
    }
    m_table->resizeColumnsToContents();
    m_zero->setText(zero.join(QLatin1Char('\n')));

    // Ψ・Δ の波長依存 (反射側で、点が 2 つ以上あるとき)
    MiniSeries psi, delta;
    psi.label = QString::fromUtf8("Ψ");
    delta.label = QString::fromUtf8("Δ");
    delta.color = QColor("#D83B01");
    if (reflected && m_freq->count() > 1) {
        for (int i = 0; i < m_freq->count(); ++i) {
            const double h = m_freq->itemData(i).toDouble();
            for (const auto &q : pairs(m_amps, h)) {
                if (q.first->m != 0 || q.first->n != 0) continue;
                const grating::Ellipsometry e = grating::ellipsometry(setup(m_p->optical(), h), response(*q.first, *q.second, true));
                if (!e.valid) continue;
                psi.pts.push_back(QPointF(nm(h), e.psi_deg));
                delta.pts.push_back(QPointF(nm(h), e.delta_deg));
            }
        }
        const auto less = [](const QPointF &a, const QPointF &b) { return a.x() < b.x(); };
        std::sort(psi.pts.begin(), psi.pts.end(), less);
        std::sort(delta.pts.begin(), delta.pts.end(), less);
    }
    m_plot->setSeries({ psi, delta });
    m_plot->setVisible(psi.pts.size() > 1);
}

bool GratingPolarizationPanel::exportCsv(const QString &path, QString *err) const
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) { if (err) *err = f.errorString(); return false; }
    QTextStream out(&f);
    out << "# psi_deg=" << QString::number(m_psi, 'g', 10) << " theta_deg=" << QString::number(m_p->optical().rcwaTheta_deg, 'g', 10)
        << " phi_deg=" << QString::number(m_p->optical().rcwaPhi_deg, 'g', 10) << "\n"
        << "wavelength_nm,side,m,n,angle_deg,azimuth_deg,efficiency,axis_deg,ellipticity_deg,s_re,s_im,p_re,p_im\n";
    for (int i = 0; i < m_freq->count(); ++i) {
        const double h = m_freq->itemData(i).toDouble();
        const grating::Setup g = setup(m_p->optical(), h);
        for (const bool reflected : { true, false })
            for (const auto &q : pairs(m_amps, h)) {
                const grating::State s = grating::state(g, response(*q.first, *q.second, reflected), reflected, m_psi);
                if (!s.propagates) continue;
                out << QString::number(nm(h), 'g', 10) << (reflected ? ",R," : ",T,") << q.first->m << ',' << q.first->n;
                for (double v : { s.angle_deg, s.azimuth_deg, s.efficiency, s.axis_deg, s.ellipticity_deg, s.s.real(), s.s.imag(), s.p.real(), s.p.imag() })
                    out << ',' << QString::number(v, 'g', 9);
                out << '\n';
            }
    }
    out.flush();
    if (f.commit()) return true;
    if (err) *err = f.errorString();
    return false;
}

} // namespace ofd
