// PhcDefectPanel.cpp
#include "PhcDefectPanel.h"
#include "../core/Project.h"
#include "../I18n.h"
#include "../optics/PhotonicBands.h"
#include "../widgets/FieldHeatmap.h"
#include "Worker.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <tuple>

using namespace ofd;
namespace opt = ofd::optics;

static const bool s_keys = [] {
    I18n::reg("phd_title", "欠陥モード", "Defect modes");
    I18n::reg("phd_radius", "1 つだけ変える円の半径 r/a (0 = 抜く)", "Radius r/a of the one changed circle (0 = removed)");
    I18n::reg("phd_run", "欠陥モードを計算", "Compute the defect modes");
    I18n::reg("phd_running", "計算しています…", "Computing…");
    I18n::reg("phd_idle", "円を 1 つ変えたときに、バンドギャップの中に閉じ込められる光の周波数を求めます。格子と屈折率は上の設定を使います。数秒かかります。",
              "Finds the frequencies of light trapped in the band gap when one circle is changed. The lattice and indices are those above. It takes a few seconds.");
    I18n::reg("phd_e_input", "a・r/a・屈折率には正の値を入れてください。", "Enter positive values for a, r/a and the indices.");
    I18n::reg("phd_e_overlap", "円が重なっています。r/a は、変える円も含めて %1 以下にしてください。", "The circles overlap. r/a, including the changed circle, must not exceed %1.");
    I18n::reg("phd_e_honey", "ハニカム格子の欠陥モードは計算できません。三角格子か正方格子を選んでください。",
              "Defect modes of the honeycomb lattice are not available. Choose the triangular or square lattice.");
    I18n::reg("phd_e_same", "変える円の半径が、ほかの円と同じです。", "The changed circle has the same radius as the others.");
    I18n::reg("phd_e_index", "円の中と外の屈折率が同じなので、バンドギャップはできません。", "The index is the same inside and outside the circles, so there can be no gap.");
    I18n::reg("phd_e_solve", "計算できませんでした。", "The calculation failed.");
    I18n::reg("phd_nogap", "この結晶には、幅 2 % を超えるギャップがどちらの偏光にもありません (下から 8 本のバンドの範囲)。光は閉じ込められません。",
              "Neither polarisation has a gap wider than 2 % (within the lowest 8 bands), so light is not trapped.");
    I18n::reg("phd_epol", "E 偏光", "E polarisation");
    I18n::reg("phd_hpol", "H 偏光", "H polarisation");
    I18n::reg("phd_gap", "%1 (最も低いギャップ a/λ = %2 〜 %3、λ = %4 〜 %5 nm)", "%1 (lowest gap a/λ = %2 to %3, λ = %4 to %5 nm)");
    I18n::reg("phd_pol_nogap", "%1: 幅 2 % を超えるギャップなし", "%1: no gap wider than 2 %");
    I18n::reg("phd_none", "　ギャップの中にモードはありません", "  no mode inside the gap");
    I18n::reg("phd_mode", "　λ = %1 nm (a/λ = %2)%3、中心から 1.5a の中に %4 %、計算の誤差の目安 %5 %",
              "  λ = %1 nm (a/λ = %2)%3, %4 % within 1.5a of the centre, estimated error %5 %");
    I18n::reg("phd_pair", "、同じ周波数のモードが 2 つ", ", two modes at this frequency");
    I18n::reg("phd_unknown", "不明", "unknown");
    I18n::reg("phd_note", "7×7 個の単位セルを周期的に並べた計算です。誤差の目安は、5×5 個にしたときと、平面波を増やしたときの差の大きいほうです。",
              "Computed for 7×7 unit cells repeated periodically. The estimated error is the larger change on going to 5×5 cells or to more plane waves.");
    I18n::reg("phd_limit", "高さ方向に一様な結晶の値です。スラブの上下への漏れと Q 値は求まりません。",
              "These are values for a crystal that is uniform in height. Leakage out of a slab and the Q factor are not included.");
    I18n::reg("phd_pick", "%1. %2  λ = %3 nm", "%1. %2  λ = %3 nm");
    I18n::reg("phd_map", "%1 の分布 (6a × 6a。線は円の縁)", "%1 (6a × 6a; the lines are the edges of the circles)");
    return true;
}();

namespace {
const int kGrid = 121;
const double kHalf = 3.0;
QString num(double v, int digits) { return QString::number(v, 'f', digits); }
}

struct PhcDefectPanel::Input {
    opt::PhotonicCrystal c;
    double defect = 0.0, a_nm = 0.0;
    auto key() const { return std::make_tuple(c.lattice, c.rOverA, c.epsCircle, c.epsBack, defect); }
};

struct PhcDefectPanel::Result {
    Input in;
    QString error;
    opt::PhcDefect d;
    std::vector<double> change;          // モードごとの誤差の目安 (相対。負 = 粗い計算に対応するモードが無い)
};

PhcDefectPanel::~PhcDefectPanel()
{
    if (m_thread) m_thread->wait();
}

PhcDefectPanel::PhcDefectPanel(Project *project, QWidget *parent) : QWidget(parent), m_p(project)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 6, 0, 0);
    v->addWidget(new QLabel(QStringLiteral("<b>%1</b>").arg(I18n::tr("phd_title")), this));
    auto *row = new QHBoxLayout;
    row->addWidget(new QLabel(I18n::tr("phd_radius"), this));
    m_radius = new QLineEdit(this);
    m_radius->setObjectName("phdRadius");
    m_radius->setMaximumWidth(64);
    connect(m_radius, &QLineEdit::editingFinished, this, [this] {
        bool ok = false;
        const double x = m_radius->text().toDouble(&ok);
        double &to = m_p->optical().phcDefectR;
        if (ok && std::isfinite(x) && x >= 0 && x != to) {
            to = x;
            m_p->touch();
        }
        m_radius->setText(QString::number(to, 'g', 8));       // 使えない値は元へ戻す
    });
    row->addWidget(m_radius);
    m_run = new QPushButton(I18n::tr("phd_run"), this);
    m_run->setObjectName("phdRun");
    connect(m_run, &QPushButton::clicked, this, &PhcDefectPanel::compute);
    row->addWidget(m_run);
    row->addStretch(1);
    v->addLayout(row);
    m_status = new QLabel(this);
    m_status->setObjectName("phdStatus");
    m_status->setWordWrap(true);
    m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    v->addWidget(m_status);
    auto *pick = new QHBoxLayout;
    m_pick = new QComboBox(this);
    m_pick->setObjectName("phdPick");
    m_pick->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    connect(m_pick, &QComboBox::currentIndexChanged, this, &PhcDefectPanel::showField);
    pick->addWidget(m_pick);
    pick->addStretch(1);
    v->addLayout(pick);
    m_map = new FieldHeatmap(this);
    m_map->setMinimumHeight(320);
    m_map->setSquare(true);
    v->addWidget(m_map);
    connect(m_p, &Project::changed, this, &PhcDefectPanel::refresh);
    connect(m_p, &Project::loaded, this, &PhcDefectPanel::refresh);
    refresh();
}

PhcDefectPanel::Input PhcDefectPanel::input() const
{
    const OpticalOpts &o = m_p->optical();
    Input in;
    in.c.lattice = o.phcLattice;
    in.c.rOverA = o.phcRoverA;
    in.c.epsCircle = o.phcNCircle * o.phcNCircle;
    in.c.epsBack = o.phcNBack * o.phcNBack;
    in.defect = o.phcDefectR;
    in.a_nm = o.phcA_nm;
    return in;
}

void PhcDefectPanel::compute()
{
    if (m_thread) return;
    m_result.reset();
    auto r = std::make_unique<Result>();
    r->in = input();
    const opt::PhotonicCrystal &c = r->in.c;
    const double most = opt::phcTouchingRadius(c.lattice);
    if (!(r->in.a_nm > 0.0) || !(c.rOverA > 0.0) || !(c.epsCircle > 0.0) || !(c.epsBack > 0.0) || !(r->in.defect >= 0.0)) r->error = I18n::tr("phd_e_input");
    else if (c.lattice == 2) r->error = I18n::tr("phd_e_honey");
    else if (!opt::isValidCrystal(c) || r->in.defect > most * (1.0 + 1e-9)) r->error = I18n::tr("phd_e_overlap").arg(most);
    else if (c.epsCircle == c.epsBack) r->error = I18n::tr("phd_e_index");
    else if (r->in.defect == c.rOverA) r->error = I18n::tr("phd_e_same");
    if (!r->error.isEmpty()) {
        m_result = std::move(r);
        show_();
        return;
    }
    Result *out = r.release();
    m_thread = createWorker([out] {
        const int threads = std::max(1, std::min(4, QThread::idealThreadCount()));
        const Input &in = out->in;
        out->d = opt::phcDefectModes(in.c, in.defect, 7, 4.0, threads, kGrid, kHalf);
        if (out->d.modes.empty()) return;
        const opt::PhcDefect small = opt::phcDefectModes(in.c, in.defect, 5, 4.0, threads);
        const opt::PhcDefect fine = opt::phcDefectModes(in.c, in.defect, 5, 6.0, threads);
        const auto nearest = [](const opt::PhcDefect &d, const opt::PhcMode &m, double freq) {
            double best = -1.0;
            for (const opt::PhcMode &q : d.modes)
                if (q.e == m.e && q.oddX == m.oddX && q.oddY == m.oddY && (best < 0.0 || std::fabs(q.freq - freq) < std::fabs(best - freq))) best = q.freq;
            return best;
        };
        for (const opt::PhcMode &m : out->d.modes) {
            const double s = nearest(small, m, m.freq), f = s < 0.0 ? -1.0 : nearest(fine, m, s);
            out->change.push_back(f < 0.0 ? -1.0 : std::max(std::fabs(s / m.freq - 1.0), std::fabs(f / s - 1.0)));
        }
    });
    m_thread->setParent(this);
    connect(m_thread, &QThread::finished, this, [this, out] {
        m_thread->deleteLater();
        m_thread = nullptr;
        m_result.reset(out);
        if (!out->d.valid) out->error = I18n::tr("phd_e_solve");
        refresh();
    });
    m_run->setEnabled(false);
    m_status->setText(I18n::tr("phd_running"));
    m_pick->hide();
    m_map->hide();
    m_thread->start();
}

void PhcDefectPanel::refresh()
{
    const OpticalOpts &o = m_p->optical();
    if (!m_radius->hasFocus()) m_radius->setText(QString::number(o.phcDefectR, 'g', 8));
    if (m_thread) return;
    // a は nm への換算にだけ効くので、変わっても解き直さない
    if (m_result && (m_result->in.key() != input().key() || (!m_result->error.isEmpty() && m_result->in.a_nm != o.phcA_nm))) m_result.reset();
    show_();
}

void PhcDefectPanel::show_()
{
    m_run->setEnabled(true);
    const double a = m_p->optical().phcA_nm;
    const bool done = m_result && m_result->error.isEmpty() && a > 0.0;
    const bool modes = done && !m_result->d.modes.empty();
    m_pick->setVisible(modes);
    m_map->setVisible(modes);
    if (!done) {
        m_status->setText(!m_result ? I18n::tr("phd_idle") : !m_result->error.isEmpty() ? m_result->error : I18n::tr("phd_e_input"));
        return;
    }
    const opt::PhcDefect &d = m_result->d;
    if (!d.gapE.below && !d.gapH.below) {
        m_status->setText(I18n::tr("phd_nogap") + '\n' + I18n::tr("phd_limit"));
        return;
    }
    QStringList lines;
    for (bool e : { true, false }) {
        const opt::PhcGap &g = e ? d.gapE : d.gapH;
        const QString name = I18n::tr(e ? "phd_epol" : "phd_hpol");
        if (!g.below) { lines << I18n::tr("phd_pol_nogap").arg(name); continue; }
        lines << I18n::tr("phd_gap").arg(name, num(g.lo, 4), num(g.hi, 4), num(a / g.hi, 1), num(a / g.lo, 1));
        bool any = false;
        for (size_t i = 0; i < d.modes.size(); ++i) {
            const opt::PhcMode &m = d.modes[i];
            if (m.e != e) continue;
            // 格子の対称性で周波数が等しい 2 つは 1 行にまとめる
            const auto same = [&](size_t k) { return k < d.modes.size() && d.modes[k].e == e && std::fabs(d.modes[k].freq / m.freq - 1.0) < 1e-4; };
            if (any && i > 0 && same(i - 1)) continue;
            any = true;
            const double err = m_result->change[i];
            lines << I18n::tr("phd_mode").arg(num(a / m.freq, 1), num(m.freq, 4), same(i + 1) ? I18n::tr("phd_pair") : QString(), num(100.0 * m.inside, 0),
                                                err < 0.0 ? I18n::tr("phd_unknown") : num(100.0 * err, 2));
        }
        if (!any) lines << I18n::tr("phd_none");
    }
    if (modes) lines << I18n::tr("phd_note");
    lines << I18n::tr("phd_limit");
    m_status->setText(lines.join('\n'));
    {
        const QSignalBlocker b(m_pick);
        const int keep = m_pick->currentIndex();
        m_pick->clear();
        for (const opt::PhcMode &m : d.modes) m_pick->addItem(I18n::tr("phd_pick").arg(m_pick->count() + 1).arg(I18n::tr(m.e ? "phd_epol" : "phd_hpol"), num(a / m.freq, 1)));
        if (modes) m_pick->setCurrentIndex(keep >= 0 && keep < m_pick->count() ? keep : 0);
    }
    showField();
}

void PhcDefectPanel::showField()
{
    const int at = m_pick->currentIndex();
    if (!m_result || at < 0 || size_t(at) >= m_result->d.modes.size()) return;
    const opt::PhcMode &m = m_result->d.modes[size_t(at)];
    QVector<double> cells(kGrid * kGrid);
    for (int j = 0; j < kGrid; ++j)                              // 図の行は上から
        for (int i = 0; i < kGrid; ++i) cells[(kGrid - 1 - j) * kGrid + i] = 0.5 * (1.0 + m.field[size_t(j) * kGrid + i]);
    m_map->setData(cells, kGrid, kGrid);
    m_map->setTitle(I18n::tr("phd_map").arg(m.e ? "Ez" : "Hz"));
    m_map->setLegend(m.e ? "Ez" : "Hz", QString(), "+1", "-1");
    QVector<QLineF> edges;
    const Input &in = m_result->in;
    for (int q = -5; q <= 5; ++q)
        for (int p = -8; p <= 8; ++p) {
            const double x = in.c.lattice == 1 ? p : p + 0.5 * q, y = in.c.lattice == 1 ? q : q * std::sqrt(3.0) / 2.0;
            const double r = p == 0 && q == 0 ? in.defect : in.c.rOverA;
            const int n = 36;
            for (int k = 0; k < n; ++k) {
                const auto pt = [&](int s) {
                    const double t = 2.0 * std::acos(-1.0) * s / n;
                    return QPointF(0.5 + (x + r * std::cos(t)) / (2.0 * kHalf), 0.5 - (y + r * std::sin(t)) / (2.0 * kHalf));
                };
                const QLineF l(pt(k), pt(k + 1));
                const auto in01 = [](const QPointF &z) { return z.x() >= 0.0 && z.x() <= 1.0 && z.y() >= 0.0 && z.y() <= 1.0; };
                if (r > 0.0 && in01(l.p1()) && in01(l.p2())) edges.push_back(l);
            }
        }
    m_map->setLines(edges);
}
