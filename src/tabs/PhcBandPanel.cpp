// PhcBandPanel.cpp
#include "PhcBandPanel.h"
#include "../core/Project.h"
#include "../I18n.h"
#include "../optics/PhotonicBands.h"
#include "../widgets/MiniPlot.h"
#include "Worker.h"

#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QTextStream>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <tuple>

using namespace ofd;
namespace opt = ofd::optics;

static const bool s_keys = [] {
    I18n::reg("phb_title", "バンド構造", "Band structure");
    I18n::reg("phb_circle", "屈折率: 円の中", "Index: inside the circles");
    I18n::reg("phb_back", "円の外", "outside");
    I18n::reg("phb_layer", "RCWA の対象層から取る", "Take from the RCWA target layer");
    I18n::reg("phb_run", "バンド構造を計算", "Compute the band structure");
    I18n::reg("phb_save", "CSV に保存…", "Save as CSV…");
    I18n::reg("phb_running", "計算しています…", "Computing…");
    I18n::reg("phb_idle", "平面波展開で、面内を進む光のバンドとギャップを求めます。1 秒ほどかかります。",
              "Finds the bands and gaps of light travelling in the plane by plane-wave expansion. It takes about a second.");
    I18n::reg("phb_e_input", "a・r/a・屈折率には正の値を入れてください。", "Enter positive values for a, r/a and the indices.");
    I18n::reg("phb_e_overlap", "円が重なっています。この格子では r/a を %1 以下にしてください。",
              "The circles overlap. For this lattice r/a must not exceed %1.");
    I18n::reg("phb_e_same", "円の中と外の屈折率が同じなので、バンドギャップはできません。",
              "The index is the same inside and outside the circles, so there can be no gap.");
    I18n::reg("phb_e_layer", "対象層は、RCWA の層の表の 2 から %1 までにしてください。", "The target layer must be 2 to %1 of the RCWA layer table.");
    I18n::reg("phb_e_nolayer", "RCWA の層の表に 3 層以上ありません。屈折率は直接入れてください。",
              "The RCWA layer table has fewer than 3 layers. Enter the indices directly.");
    I18n::reg("phb_e_lossy", "層 %1 には損失・負の誘電率・分散のどれかがあり、この計算では使えません。屈折率は直接入れてください。",
              "Layer %1 is lossy, dispersive or has a negative permittivity, which this calculation cannot use. Enter the indices directly.");
    I18n::reg("phb_e_solve", "計算できませんでした。", "The calculation failed.");
    I18n::reg("phb_epol", "E 偏光 (電場が円柱の軸の向き。文献の TM)", "E polarisation (E along the rods; TM in the literature)");
    I18n::reg("phb_hpol", "H 偏光 (磁場が円柱の軸の向き。文献の TE)", "H polarisation (H along the rods; TE in the literature)");
    I18n::reg("phb_e_short", "E 偏光", "E pol.");
    I18n::reg("phb_h_short", "H 偏光", "H pol.");
    I18n::reg("phb_gap", "　バンド %1 と %2 の間: a/λ = %3 〜 %4 (λ = %5 〜 %6 nm)、幅は中心の %7 %",
              "  between bands %1 and %2: a/λ = %3 to %4 (λ = %5 to %6 nm), %7 % of the centre");
    I18n::reg("phb_none", "　ギャップなし (下から %1 本のバンドの範囲)", "  no gap (within the lowest %1 bands)");
    I18n::reg("phb_common", "両方の偏光に共通: a/λ = %1 〜 %2 (λ = %3 〜 %4 nm)", "Common to both: a/λ = %1 to %2 (λ = %3 to %4 nm)");
    I18n::reg("phb_nocommon", "両方の偏光に共通のギャップはありません。", "No gap is common to both polarisations.");
    I18n::reg("phb_error", "平面波 %1 個。%2 個の計算との差は最大 %3 %。幅 0.5 % 以下のギャップは数えません。",
              "%1 plane waves; the largest change from %2 is %3 %. Gaps narrower than 0.5 % are not counted.");
    I18n::reg("phb_limit",
        "高さ方向に一様な結晶の値です。薄い板 (スラブ) に作るときは、材料の屈折率ではなくスラブの実効屈折率 (上の欄で求まります) を入れると目安になります。板の上下への漏れは入っていません。",
        "These are values for a crystal that is uniform in height. For a slab, entering its effective index (found above) instead of the material index gives an "
        "estimate. Leakage above and below the slab is not included.");
    I18n::reg("phb_x", "波数 k の経路: %1", "path of the wavevector k: %1");
    I18n::reg("phb_y", "周波数 a/λ", "frequency a/λ");
    I18n::reg("phb_write", "書き込めません: %1", "Cannot write: %1");
    return true;
}();

namespace {
const int kBands = 8;
const double kCutoff = 8.0, kCoarse = 6.0, kMinRatio = 0.005;
QString num(double v, int digits) { return QString::number(v, 'f', digits); }
}

struct PhcBandPanel::Input {
    opt::PhotonicCrystal c;
    double a_nm = 0.0;
    auto key() const { return std::make_tuple(c.lattice, c.rOverA, c.epsCircle, c.epsBack); }
};

struct PhcBandPanel::Result {
    Input in;
    QString error;
    opt::PhcPath path;
    opt::PhcBandSet bands;
    double change = 0.0;                 // 平面波を減らした計算との差の最大 (相対)
};

PhcBandPanel::~PhcBandPanel()
{
    if (m_thread) m_thread->wait();
}

PhcBandPanel::PhcBandPanel(Project *project, QWidget *parent) : QWidget(parent), m_p(project)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 6, 0, 0);
    v->addWidget(new QLabel(QStringLiteral("<b>%1</b>").arg(I18n::tr("phb_title")), this));
    auto *row = new QHBoxLayout;
    m_circle = new QLineEdit(this);
    m_back = new QLineEdit(this);
    m_circle->setObjectName("phbCircle");
    m_back->setObjectName("phbBack");
    for (QLineEdit *e : { m_circle, m_back }) {
        e->setMaximumWidth(64);
        row->addWidget(new QLabel(I18n::tr(e == m_circle ? "phb_circle" : "phb_back"), this));
        row->addWidget(e);
        connect(e, &QLineEdit::editingFinished, this, [this, e] {
            bool ok = false;
            const double x = e->text().toDouble(&ok);
            double &to = e == m_circle ? m_p->optical().phcNCircle : m_p->optical().phcNBack;
            if (ok && std::isfinite(x) && x > 0 && x != to) {
                to = x;
                m_note.clear();
                m_p->touch();
            }
            e->setText(QString::number(to, 'g', 8));      // 使えない値は元へ戻す
        });
    }
    auto *take = new QPushButton(I18n::tr("phb_layer"), this);
    take->setObjectName("phbLayer");
    connect(take, &QPushButton::clicked, this, &PhcBandPanel::takeLayer);
    row->addWidget(take);
    row->addStretch(1);
    v->addLayout(row);
    auto *b = new QHBoxLayout;
    m_run = new QPushButton(I18n::tr("phb_run"), this);
    m_run->setObjectName("phbRun");
    connect(m_run, &QPushButton::clicked, this, &PhcBandPanel::compute);
    m_save = new QPushButton(I18n::tr("phb_save"), this);
    m_save->setObjectName("phbSave");
    connect(m_save, &QPushButton::clicked, this, [this] {
        const QString f = QFileDialog::getSaveFileName(this, I18n::tr("phb_save"), QStringLiteral("phc_bands.csv"), QStringLiteral("CSV (*.csv)"));
        QString err;
        if (f.isEmpty() || exportCsv(f, &err)) return;
        m_note = I18n::tr("phb_write").arg(err);
        show_();
    });
    b->addWidget(m_run);
    b->addWidget(m_save);
    b->addStretch(1);
    v->addLayout(b);
    m_status = new QLabel(this);
    m_status->setObjectName("phbStatus");
    m_status->setWordWrap(true);
    m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    v->addWidget(m_status);
    m_plot = new MiniPlot(this);
    m_plot->setMinimumHeight(300);
    v->addWidget(m_plot);
    connect(m_p, &Project::changed, this, &PhcBandPanel::refresh);
    connect(m_p, &Project::loaded, this, [this] { m_note.clear(); refresh(); });
    refresh();
}

PhcBandPanel::Input PhcBandPanel::input() const
{
    const OpticalOpts &o = m_p->optical();
    Input in;
    in.c.lattice = o.phcLattice;
    in.c.rOverA = o.phcRoverA;
    in.c.epsCircle = o.phcNCircle * o.phcNCircle;
    in.c.epsBack = o.phcNBack * o.phcNBack;
    in.a_nm = o.phcA_nm;
    return in;
}

void PhcBandPanel::takeLayer()
{
    const int layer = m_layer ? m_layer() : 2;
    OpticalOpts &o = m_p->optical();
    const int n = int(o.rcwaLayerList.size());
    m_note.clear();
    if (n < 3) m_note = I18n::tr("phb_e_nolayer");
    else if (layer < 2 || layer > n - 1) m_note = I18n::tr("phb_e_layer").arg(n - 1);
    else {
        const RcwaLayer &l = o.rcwaLayerList.at(layer - 1);
        const bool pole = std::any_of(o.rcwaPoles.begin(), o.rcwaPoles.end(), [layer](const RcwaPole &p) { return p.layer == layer; });
        if (pole || l.eps1i != 0.0 || l.eps2i != 0.0 || !(l.eps1 > 0.0) || !(l.eps2 > 0.0))
            m_note = I18n::tr("phb_e_lossy").arg(layer);
        else {
            o.phcNCircle = std::sqrt(l.eps1);
            o.phcNBack = std::sqrt(l.eps2);
            m_p->touch();
        }
    }
    refresh();
}

void PhcBandPanel::compute()
{
    if (m_thread) return;
    m_note.clear();
    m_result.reset();
    auto r = std::make_unique<Result>();
    r->in = input();
    const opt::PhotonicCrystal &c = r->in.c;
    const double most = opt::phcTouchingRadius(c.lattice);
    if (!(r->in.a_nm > 0.0) || !(c.rOverA > 0.0) || !(c.epsCircle > 0.0) || !(c.epsBack > 0.0)) r->error = I18n::tr("phb_e_input");
    else if (!opt::isValidCrystal(c)) r->error = I18n::tr("phb_e_overlap").arg(num(std::floor(most * 1e4) / 1e4, 4));
    else if (c.epsCircle == c.epsBack) r->error = I18n::tr("phb_e_same");
    if (!r->error.isEmpty()) {
        m_result = std::move(r);
        show_();
        return;
    }
    Result *out = r.release();
    m_thread = createWorker([out] {
        const int threads = std::max(1, std::min(4, QThread::idealThreadCount()));
        out->path = opt::phcPath(out->in.c.lattice, 20);
        out->bands = opt::phcBands(out->in.c, out->path, kBands, kCutoff, threads);
        const opt::PhcBandSet coarse = opt::phcBands(out->in.c, out->path, kBands, kCoarse, threads);
        for (auto set : { &opt::PhcBandSet::e, &opt::PhcBandSet::h })
            for (size_t k = 0; k < (out->bands.*set).size() && k < (coarse.*set).size(); ++k)
                for (int b = 0; b < kBands; ++b) {
                    const double fine = (out->bands.*set)[k][size_t(b)];
                    if (fine > 1e-6) out->change = std::max(out->change, std::fabs((coarse.*set)[k][size_t(b)] / fine - 1.0));
                }
    });
    m_thread->setParent(this);
    connect(m_thread, &QThread::finished, this, [this, out] {
        m_thread->deleteLater();
        m_thread = nullptr;
        m_result.reset(out);
        if (out->bands.e.empty()) out->error = I18n::tr("phb_e_solve");
        refresh();
    });
    m_run->setEnabled(false);
    m_save->setEnabled(false);
    m_status->setText(I18n::tr("phb_running"));
    m_plot->hide();
    m_thread->start();
}

void PhcBandPanel::refresh()
{
    const OpticalOpts &o = m_p->optical();
    if (!m_circle->hasFocus()) m_circle->setText(QString::number(o.phcNCircle, 'g', 8));
    if (!m_back->hasFocus()) m_back->setText(QString::number(o.phcNBack, 'g', 8));
    if (m_thread) return;
    // a は nm への換算にだけ効くので、変わっても解き直さない
    if (m_result && (m_result->in.key() != input().key() || (!m_result->error.isEmpty() && m_result->in.a_nm != o.phcA_nm))) m_result.reset();
    show_();
}

void PhcBandPanel::show_()
{
    m_run->setEnabled(true);
    const bool done = m_result && m_result->error.isEmpty() && m_p->optical().phcA_nm > 0.0;
    m_save->setEnabled(done);
    m_plot->setVisible(done);
    QStringList lines;
    if (!m_note.isEmpty()) lines << m_note;
    if (!done) {
        lines << (!m_result ? I18n::tr("phb_idle") : !m_result->error.isEmpty() ? m_result->error : I18n::tr("phb_e_input"));
        m_status->setText(lines.join('\n'));
        return;
    }
    const Result &r = *m_result;
    const double a = m_p->optical().phcA_nm;
    const std::vector<opt::PhcGap> e = opt::phcGaps(r.bands.e, kMinRatio), h = opt::phcGaps(r.bands.h, kMinRatio);
    for (const std::vector<opt::PhcGap> *g : { &e, &h }) {
        lines << I18n::tr(g == &e ? "phb_epol" : "phb_hpol");
        for (const opt::PhcGap &q : *g)
            lines << I18n::tr("phb_gap").arg(q.below).arg(q.below + 1).arg(num(q.lo, 4), num(q.hi, 4), num(a / q.hi, 1), num(a / q.lo, 1), num(100.0 * q.ratio(), 1));
        if (g->empty()) lines << I18n::tr("phb_none").arg(kBands);
    }
    const std::vector<opt::PhcGap> both = opt::phcCommonGaps(e, h, kMinRatio);
    for (const opt::PhcGap &q : both) lines << I18n::tr("phb_common").arg(num(q.lo, 4), num(q.hi, 4), num(a / q.hi, 1), num(a / q.lo, 1));
    if (both.empty()) lines << I18n::tr("phb_nocommon");
    lines << I18n::tr("phb_error").arg(opt::phcPlaneWaves(r.in.c.lattice, kCutoff)).arg(opt::phcPlaneWaves(r.in.c.lattice, kCoarse)).arg(num(100.0 * r.change, 2))
          << I18n::tr("phb_limit");
    m_status->setText(lines.join('\n'));

    QVector<MiniSeries> series;
    double top = 0.0;
    for (const auto *set : { &r.bands.e, &r.bands.h })
        for (int b = 0; b < kBands; ++b) {
            MiniSeries s;
            const bool eSet = set == &r.bands.e;
            s.color = QColor(eSet ? "#0078D4" : "#C42B1C");
            s.dashed = !eSet;
            if (b == 0) s.label = I18n::tr(eSet ? "phb_e_short" : "phb_h_short");
            for (size_t k = 0; k < set->size(); ++k) {
                s.pts.push_back({ r.path.x[k], (*set)[k][size_t(b)] });
                top = std::max(top, (*set)[k][size_t(b)]);
            }
            series.push_back(s);
        }
    QStringList corners;
    for (size_t c = 0; c < r.path.corner.size(); ++c) {
        const double x = r.path.x[size_t(r.path.corner[c])];
        corners << QStringLiteral("%1 (%2)").arg(QString::fromUtf8(r.path.name[c]), num(x, 2));
        MiniSeries s;
        s.color = QColor("#9A9A9A");
        s.pts = { { x, 0.0 }, { x, top } };
        series.push_back(s);
    }
    m_plot->setLabels(I18n::tr("phb_x").arg(corners.join(QStringLiteral(" → "))), I18n::tr("phb_y"));
    m_plot->setYRange(0.0, 1.08 * top);          // 上の余白は凡例のぶん
    m_plot->setSeries(series);
}

bool PhcBandPanel::exportCsv(const QString &path, QString *err) const
{
    if (!m_result || !m_result->error.isEmpty()) return false;
    const Result &r = *m_result;
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) { if (err) *err = f.errorString(); return false; }
    QTextStream t(&f);
    t << "kx*a,ky*a,polarization";
    for (int b = 1; b <= kBands; ++b) t << ",band" << b << " [a/lambda]";
    t << "\n";
    for (const auto *set : { &r.bands.e, &r.bands.h })
        for (size_t k = 0; k < set->size(); ++k) {
            t << QString::number(r.path.kx[k], 'g', 9) << ',' << QString::number(r.path.ky[k], 'g', 9) << ',' << (set == &r.bands.e ? "E" : "H");
            for (double v : (*set)[k]) t << ',' << QString::number(v, 'g', 9);
            t << "\n";
        }
    t.flush();
    if (!f.commit()) { if (err) *err = f.errorString(); return false; }
    return true;
}
