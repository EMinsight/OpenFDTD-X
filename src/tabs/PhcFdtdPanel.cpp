// PhcFdtdPanel.cpp
#include "PhcFdtdPanel.h"
#include "../core/PhcScene.h"
#include "../core/Project.h"
#include "../I18n.h"
#include "../optics/PhotonicBands.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

using namespace ofd;

static const bool s_keys = [] {
    I18n::reg("phx_title", "導波路を FDTD の形状にする", "Waveguide as an FDTD model");
    I18n::reg("phx_flat", "高さ方向に一様", "Uniform in height");
    I18n::reg("phx_slab", "厚みのある板", "Slab of finite thickness");
    I18n::reg("phx_h", "H 偏光", "H polarisation");
    I18n::reg("phx_e", "E 偏光", "E polarisation");
    I18n::reg("phx_length", "長さ [周期]", "Length [periods]");
    I18n::reg("phx_rows", "両側の列", "Rows on each side");
    I18n::reg("phx_cells", "a あたりのセル", "Cells per a");
    I18n::reg("phx_build", "FDTD の形状を作る", "Build the FDTD model");
    I18n::reg("phx_note_flat", "上の線欠陥の導波路を、形状・格子・波源・観測点・周波数ごと FDTD の入力にします。波源は中心線の上なので、中心線に対して偶のモードだけを励振します。",
              "Turns the waveguide above into an FDTD input: objects, mesh, source, observation points and frequencies. The source is on the centre line, so it excites only modes that are even about it.");
    I18n::reg("phx_note_slab", "板の屈折率・厚みと上下の材料は「薄い板の実効屈折率」の欄の値を使います (円の屈折率の大きいほうが板の材料になります)。",
              "The slab index, thickness and the materials above and below come from the effective-index section (the slab material replaces the larger of the two indices).");
    I18n::reg("phx_ask", "今の形状 %1 個、波源 %2 個、観測点 %3 個を消して、フォトニック結晶の導波路に置き換えます。格子・周波数・境界条件・反復回数も変わります。元には戻せません。続けますか?",
              "This replaces the current %1 objects, %2 sources and %3 observation points with the photonic-crystal waveguide. The mesh, frequencies, boundary conditions and iteration count change too. This cannot be undone. Continue?");
    I18n::reg("phx_done", "円 %1 個、%2 セル、%3 ステップの入力を作りました。周波数は最も低いギャップの λ = %4 〜 %5 nm です。",
              "Built an input with %1 circles, %2 cells and %3 steps. The frequencies cover the lowest gap, λ = %4 to %5 nm.");
    I18n::reg("phx_probes", "観測点 2・3・4 は中央で 1 周期ずつ離れています。S パラメータの S21・S31・S41 の位相が 1 周期ごとに進む量が、分散のグラフの ka/2π に当たります (360° で 1)。両端で光が反射するので、波長によって値が揺れます。S11 は一様な線路を仮定した値なので、ここでは使えません。",
              "Observation points 2, 3 and 4 are one period apart at the middle. The phase that S21, S31 and S41 advance per period corresponds to ka/2π in the dispersion graph (1 for 360°). Light reflects at both ends, so the values ripple with wavelength. S11 assumes a uniform line and cannot be used here.");
    I18n::reg("phx_stair", "円は階段状になるので、波長はバンド計算から 1 % ほどずれます。a あたりのセルを増やすと減ります。",
              "The circles are staircased, so wavelengths differ from the band calculation by about 1 %. More cells per a reduce this.");
    I18n::reg("phx_approx", "バンド計算は板を実効屈折率で置き換えた近似なので、厚みのある板の FDTD とは波長が数 % ずれます。周波数の範囲も、その近似で求めたギャップです。",
              "The band calculation replaces the slab with an effective index, so its wavelengths differ from this model by several percent. The frequency range is the gap found with that approximation.");
    I18n::reg("phx_heavy", "セル数が多いので、計算に長い時間がかかります。長さ・列・a あたりのセルを減らすと軽くなります。",
              "This many cells take a long time to solve. Reduce the length, rows or cells per a to make it lighter.");
    I18n::reg("phx_e_mode", "板が薄いか、板と円の屈折率の差が小さく、この偏光の光を閉じ込められません。", "The slab is too thin, or its index too close to that of the circles, to hold light of this polarisation.");
    I18n::reg("phx_e_gap", "この偏光には、幅 2 % を超えるギャップがありません。導波路にならないので作りません。", "There is no gap wider than 2 % for this polarisation, so it would not be a waveguide.");
    return true;
}();

PhcFdtdPanel::PhcFdtdPanel(Project *project, QWidget *parent) : QWidget(parent), m_p(project)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 6, 0, 0);
    v->addWidget(new QLabel(QStringLiteral("<b>%1</b>").arg(I18n::tr("phx_title")), this));
    auto *row = new QHBoxLayout;
    const auto combo = [&](const char *name, const char *first, const char *second) {
        auto *c = new QComboBox(this);
        c->setObjectName(QLatin1String(name));
        c->addItem(I18n::tr(first));
        c->addItem(I18n::tr(second));
        row->addWidget(c);
        return c;
    };
    m_kind = combo("phxKind", "phx_flat", "phx_slab");
    m_pol = combo("phxPol", "phx_h", "phx_e");
    connect(m_kind, &QComboBox::currentIndexChanged, this, [this](int i) { m_p->optical().phcFdtdSlab = i == 1; m_p->touch(); });
    connect(m_pol, &QComboBox::currentIndexChanged, this, [this](int i) { m_p->optical().phcSlabPol = i; m_p->touch(); });
    const auto spin = [&](const char *name, const char *label, int lo, int hi, int step, int OpticalOpts::*field) {
        auto *s = new QSpinBox(this);
        s->setObjectName(QLatin1String(name));
        s->setRange(lo, hi);
        s->setSingleStep(step);
        s->setKeyboardTracking(false);
        row->addWidget(new QLabel(I18n::tr(label), this));
        row->addWidget(s);
        connect(s, &QSpinBox::valueChanged, this, [this, s, step, field](int x) {
            const int to = x - x % step;                 // 長さは偶数だけ
            m_p->optical().*field = to;
            if (to != x) {
                const QSignalBlocker block(s);
                s->setValue(to);
            }
            m_p->touch();
        });
        return s;
    };
    m_length = spin("phxLength", "phx_length", 8, 200, 2, &OpticalOpts::phcFdtdLength);
    m_rows = spin("phxRows", "phx_rows", 1, 20, 1, &OpticalOpts::phcFdtdRows);
    m_cells = spin("phxCells", "phx_cells", 8, 80, 1, &OpticalOpts::phcFdtdCells);
    row->addStretch(1);
    v->addLayout(row);
    row = new QHBoxLayout;
    m_build = new QPushButton(I18n::tr("phx_build"), this);
    m_build->setObjectName("phxBuild");
    connect(m_build, &QPushButton::clicked, this, [this] { build(true); });
    row->addWidget(m_build);
    row->addStretch(1);
    v->addLayout(row);
    for (QLabel **l : { &m_note, &m_status }) {
        *l = new QLabel(this);
        (*l)->setWordWrap(true);
        (*l)->setTextInteractionFlags(Qt::TextSelectableByMouse);
        v->addWidget(*l);
    }
    m_status->setObjectName("phxStatus");
    m_status->hide();
    connect(m_p, &Project::changed, this, &PhcFdtdPanel::refresh);
    connect(m_p, &Project::loaded, this, [this] { m_status->hide(); refresh(); });
    refresh();
}

void PhcFdtdPanel::refresh()
{
    const OpticalOpts &o = m_p->optical();
    const QSignalBlocker b1(m_kind), b2(m_pol), b3(m_length), b4(m_rows), b5(m_cells);
    m_kind->setCurrentIndex(o.phcFdtdSlab ? 1 : 0);
    m_pol->setCurrentIndex(o.phcSlabPol);
    m_length->setValue(o.phcFdtdLength);
    m_rows->setValue(o.phcFdtdRows);
    m_cells->setValue(o.phcFdtdCells);
    m_note->setText(o.phcFdtdSlab ? I18n::tr("phx_note_flat") + '\n' + I18n::tr("phx_note_slab") : I18n::tr("phx_note_flat"));
}

void PhcFdtdPanel::build(bool ask)
{
    using Error = PhcScene::Error;
    if (m_commit) m_commit();
    const OpticalOpts &o = m_p->optical();
    const PhcScene s = phcScene(o);
    const auto say = [this](const QString &text) {
        m_status->setText(text);
        m_status->show();
    };
    if (s.error != Error::None) {
        const optics::PhotonicCrystal c{ o.phcLattice, o.phcRoverA, 1.0, 2.0 };
        switch (s.error) {                               // 文は導波路の分散の欄と同じ
        case Error::Honeycomb:  say(I18n::tr("phg_e_honey")); break;
        case Error::Overlap:    say(I18n::tr("phg_e_overlap").arg(optics::phcTouchingRadius(o.phcLattice))); break;
        case Error::SameIndex:  say(I18n::tr("phg_e_index")); break;
        case Error::Width:
            say(I18n::tr("phg_e_width").arg(std::ceil(std::min(1.0, optics::phcMinWidth(c, o.phcLineR)) * 1e3) / 1e3, 0, 'f', 3));
            break;
        case Error::Same:       say(I18n::tr("phg_e_same")); break;
        case Error::NoSlabMode: say(I18n::tr("phx_e_mode")); break;
        case Error::NoGap:      say(I18n::tr("phx_e_gap")); break;
        default:                say(I18n::tr("phg_e_input")); break;
        }
        return;
    }
    if (ask && (!m_p->geometries().isEmpty() || !m_p->feeds().isEmpty() || !m_p->probes().isEmpty())
        && QMessageBox::question(this, I18n::tr("phx_title"),
                                 I18n::tr("phx_ask").arg(m_p->geometries().size()).arg(m_p->feeds().size()).arg(m_p->probes().size()),
                                 QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes)
        return;
    applyPhcScene(*m_p, s);
    emit m_p->loaded();                                  // 形状・格子・波源のタブに読み直させる
    emit m_p->changed();
    const auto nm = [](double f) { return QString::number(2.99792458e17 / f, 'f', 1); };
    QStringList lines{ I18n::tr("phx_done").arg(s.circles).arg(QLocale().toString(s.cells())).arg(s.steps).arg(nm(s.fHi), nm(s.fLo)),
                       I18n::tr("phx_probes"), I18n::tr(o.phcFdtdSlab ? "phx_approx" : "phx_stair") };
    if (s.cells() > 2000000) lines << I18n::tr("phx_heavy");
    say(lines.join('\n'));
}
