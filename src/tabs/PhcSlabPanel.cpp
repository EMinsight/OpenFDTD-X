// PhcSlabPanel.cpp
#include "PhcSlabPanel.h"
#include "../core/Project.h"
#include "../I18n.h"
#include "../optics/SlabMode.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

using namespace ofd;
namespace opt = ofd::optics;

static const bool s_keys = [] {
    I18n::reg("phs_title", "薄い板 (スラブ) の実効屈折率", "Effective index of a slab");
    I18n::reg("phs_core", "屈折率: 板", "Index: slab");
    I18n::reg("phs_top", "上", "above");
    I18n::reg("phs_bottom", "下", "below");
    I18n::reg("phs_thick", "厚み [nm]", "Thickness [nm]");
    I18n::reg("phs_lambda", "波長 [nm]", "Wavelength [nm]");
    I18n::reg("phs_h", "H 偏光 (板の TE モード)", "H polarisation (TE mode of the slab)");
    I18n::reg("phs_e", "E 偏光 (板の TM モード)", "E polarisation (TM mode of the slab)");
    I18n::reg("phs_apply_out", "円の外の屈折率に入れる", "Use as the index outside the circles");
    I18n::reg("phs_apply_in", "円の中の屈折率に入れる", "Use as the index inside the circles");
    I18n::reg("phs_e_order", "板の屈折率は、上下の材料より大きくしてください。", "The slab index must be larger than the indices above and below.");
    I18n::reg("phs_value", "実効屈折率: H 偏光 %1、E 偏光 %2", "Effective index: H polarisation %1, E polarisation %2");
    I18n::reg("phs_cut", "なし (板が薄く、光を閉じ込められない)", "none (too thin to guide light)");
    I18n::reg("phs_many", "%1 では板のモードが %2 個あります。基本モードの値を使います。ほかのモードの光はギャップで止まらないことがあります。",
              "The slab has %2 modes for %1. The fundamental is used; light in the other modes may not be stopped by the gap.");
    I18n::reg("phs_pol_h", "H 偏光", "H polarisation");
    I18n::reg("phs_pol_e", "E 偏光", "E polarisation");
    I18n::reg("phs_note", "下の計算は、選んだ偏光の結果だけを見てください。もう一方の偏光では実効屈折率が違います。実効屈折率は波長で変わるので、求めたギャップやモードの波長がここの波長から離れていたら、その波長で入れ直してください。孔や柱のある板を一様な板で置き換える近似なので、値は目安です。",
              "Read only the results of the chosen polarisation below; the other one has a different effective index. The effective index depends on the wavelength: "
              "if the gap or mode found is far from the wavelength here, enter that wavelength and apply again. The patterned slab is approximated by a uniform one, so the values are estimates.");
    return true;
}();

namespace {
double OpticalOpts::*const kField[] = { &OpticalOpts::phcSlabCore, &OpticalOpts::phcSlabTop, &OpticalOpts::phcSlabBottom,
                                        &OpticalOpts::phcSlabThick_nm, &OpticalOpts::phcSlabLambda_nm };
const char *const kLabel[] = { "phs_core", "phs_top", "phs_bottom", "phs_thick", "phs_lambda" };
opt::Slab slabOf(const OpticalOpts &o) { return { o.phcSlabCore, o.phcSlabTop, o.phcSlabBottom, o.phcSlabThick_nm }; }
}

PhcSlabPanel::PhcSlabPanel(Project *project, QWidget *parent) : QWidget(parent), m_p(project)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 6, 0, 0);
    v->addWidget(new QLabel(QStringLiteral("<b>%1</b>").arg(I18n::tr("phs_title")), this));
    auto *row = new QHBoxLayout;
    for (int i = 0; i < 5; ++i) {
        auto *e = new QLineEdit(this);
        e->setObjectName(QStringLiteral("phsEdit%1").arg(i));
        e->setMaximumWidth(64);
        row->addWidget(new QLabel(I18n::tr(kLabel[i]), this));
        row->addWidget(e);
        m_edit.push_back(e);
        connect(e, &QLineEdit::editingFinished, this, [this, e, i] {
            bool ok = false;
            const double x = e->text().toDouble(&ok);
            double &to = m_p->optical().*kField[i];
            if (ok && std::isfinite(x) && x > 0 && x != to) {
                to = x;
                m_p->touch();
            }
            e->setText(QString::number(to, 'g', 8));      // 使えない値は元へ戻す
        });
    }
    row->addStretch(1);
    v->addLayout(row);
    auto *b = new QHBoxLayout;
    m_pol = new QComboBox(this);
    m_pol->setObjectName("phsPol");
    m_pol->addItem(I18n::tr("phs_h"));
    m_pol->addItem(I18n::tr("phs_e"));
    connect(m_pol, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (m_p->optical().phcSlabPol == i) return;
        m_p->optical().phcSlabPol = i;
        m_p->touch();
    });
    b->addWidget(m_pol);
    m_apply = new QPushButton(this);
    m_apply->setObjectName("phsApply");
    connect(m_apply, &QPushButton::clicked, this, &PhcSlabPanel::apply);
    b->addWidget(m_apply);
    b->addStretch(1);
    v->addLayout(b);
    m_status = new QLabel(this);
    m_status->setObjectName("phsStatus");
    m_status->setWordWrap(true);
    m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    v->addWidget(m_status);
    connect(m_p, &Project::changed, this, &PhcSlabPanel::refresh);
    connect(m_p, &Project::loaded, this, &PhcSlabPanel::refresh);
    refresh();
}

double PhcSlabPanel::index() const
{
    const OpticalOpts &o = m_p->optical();
    return opt::slabIndex(slabOf(o), o.phcSlabLambda_nm, o.phcSlabPol == 0);
}

bool PhcSlabPanel::insideCircle() const
{
    return m_p->optical().phcNCircle > m_p->optical().phcNBack;
}

void PhcSlabPanel::apply()
{
    const double n = index();
    if (!(n > 0.0)) return;
    OpticalOpts &o = m_p->optical();
    // 画面に出している桁と同じ値を入れる
    (insideCircle() ? o.phcNCircle : o.phcNBack) = std::round(n * 1e4) / 1e4;
    m_p->touch();
}

void PhcSlabPanel::refresh()
{
    const OpticalOpts &o = m_p->optical();
    for (int i = 0; i < 5; ++i)
        if (!m_edit[i]->hasFocus()) m_edit[i]->setText(QString::number(o.*kField[i], 'g', 8));
    {
        const QSignalBlocker block(m_pol);
        m_pol->setCurrentIndex(o.phcSlabPol);
    }
    m_apply->setText(I18n::tr(insideCircle() ? "phs_apply_in" : "phs_apply_out"));
    m_apply->setEnabled(index() > 0.0);
    if (!(o.phcSlabCore > std::max(o.phcSlabTop, o.phcSlabBottom))) {
        m_status->setText(I18n::tr("phs_e_order"));
        return;
    }
    const opt::Slab s = slabOf(o);
    const auto show = [&](bool te) {
        const double n = opt::slabIndex(s, o.phcSlabLambda_nm, te);
        return n > 0.0 ? QString::number(n, 'f', 4) : I18n::tr("phs_cut");
    };
    QStringList lines{ I18n::tr("phs_value").arg(show(true), show(false)) };
    const int modes = opt::slabModeCount(s, o.phcSlabLambda_nm, o.phcSlabPol == 0);
    if (modes > 1) lines << I18n::tr("phs_many").arg(I18n::tr(o.phcSlabPol == 0 ? "phs_pol_h" : "phs_pol_e")).arg(modes);
    lines << I18n::tr("phs_note");
    m_status->setText(lines.join('\n'));
}
