// ImpactRatingPanel.cpp
#include "ImpactRatingPanel.h"
#include "../I18n.h"
#include "../acoustics/core/SoundInsulation.h"
#include "../widgets/MiniPlot.h"

#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <limits>

namespace ofd {
namespace ins = acoustics::insulation;

namespace {
const bool s_reg = [] {
    I18n::reg("imr_hint",
              "タッピングマシンで測った 1/3 オクターブ帯域の床衝撃音レベルを入れると、Ln,w と CI (ISO 717-2)、"
              "IIC (ASTM E989) を求めます。100〜3150 Hz の 16 帯域が要ります。50〜80 Hz も入れると CI,50-2500 も出ます。",
              "Enter the one-third-octave impact levels measured with a tapping machine to get Ln,w and CI (ISO 717-2) "
              "and IIC (ASTM E989). All 16 bands from 100 to 3150 Hz are needed; with 50 to 80 Hz, CI,50-2500 is given too.");
    I18n::reg("imr_load", "測定値の表を読む (.csv)", "Load measured levels (.csv)");
    I18n::reg("imr_clear", "消す", "Clear");
    I18n::reg("imr_use", "この Ln,w を素床の値に使う", "Use this Ln,w as the bare floor");
    I18n::reg("imr_use_tip",
              "仕上げの無い床で測ったときに使います。上の「素床 (仕上げ無し) の Ln,w」に入れ、床仕上げの低減量を引きます。",
              "For a floor measured without a covering. It goes into the bare-floor field above, and the covering is subtracted.");
    I18n::reg("imr_filter", "測定値の表 (*.csv *.txt *.tsv);;すべて (*)", "Measured levels (*.csv *.txt *.tsv);;All files (*)");
    I18n::reg("imr_row", "レベル [dB]", "Level [dB]");
    I18n::reg("imr_freq", "周波数 [Hz]", "Frequency [Hz]");
    I18n::reg("imr_measured", "測定値", "Measured");
    I18n::reg("imr_ref", "あてはめた基準曲線 (ISO 717-2)", "Fitted reference curve (ISO 717-2)");
    I18n::reg("imr_res", "Ln,w = %1 dB　CI = %2 dB　IIC = %3", "Ln,w = %1 dB   CI = %2 dB   IIC = %3");
    I18n::reg("imr_res50", "　CI,50-2500 = %1 dB", "   CI,50-2500 = %1 dB");
    I18n::reg("imr_dev",
              "基準曲線を上回る分の合計: %1 dB (32 dB まで)。Ln,w は小さいほど、IIC は大きいほど静かな床です。",
              "Sum of the excess over the reference curve: %1 dB (32 dB allowed). "
              "A lower Ln,w or a higher IIC means a quieter floor.");
    I18n::reg("imr_cap", " IIC は 1 帯域の超過を 8 dB までに抑える規定で決まり、110 − Ln,w より小さくなりました。",
              " IIC is set by the 8 dB limit on a single band, so it is lower than 110 − Ln,w.");
    I18n::reg("imr_missing", "未計算 — 値の無い帯域: %1 Hz", "Not computed — bands without a value: %1 Hz");
    I18n::reg("imr_empty", "未計算 — 測定値を入れてください。", "Not computed — enter the measured levels.");
    I18n::reg("imr_fail", "%1 から帯域の値を読めませんでした。1 行に「周波数 [Hz], レベル [dB]」を書いてください。",
              "No band levels found in %1. Write \"frequency [Hz], level [dB]\" on each line.");
    return true;
}();

QString hz(double f) { return QString::number(f, 'g', 5); }
} // namespace

ImpactRatingPanel::ImpactRatingPanel(QWidget *parent) : QWidget(parent)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    auto *hint = new QLabel(I18n::tr("imr_hint"), this);
    hint->setWordWrap(true);
    v->addWidget(hint);

    auto *tools = new QHBoxLayout;
    auto *load = new QPushButton(I18n::tr("imr_load"), this);
    auto *clear = new QPushButton(I18n::tr("imr_clear"), this);
    m_use = new QPushButton(I18n::tr("imr_use"), this);
    m_use->setObjectName(QStringLiteral("imrUse"));
    m_use->setToolTip(I18n::tr("imr_use_tip"));
    tools->addWidget(load);
    tools->addWidget(clear);
    tools->addStretch(1);
    tools->addWidget(m_use);
    v->addLayout(tools);

    // 50〜3150 Hz (それより上はどの単一数値にも使わない)
    const int bands = ins::kIsoFirst + ins::kIsoCount;
    m_table = new QTableWidget(1, bands, this);
    m_table->setObjectName(QStringLiteral("imrLevels"));
    QStringList head;
    for (int b = 0; b < bands; ++b) {
        head << hz(ins::kThirdOctaveHz[b]);
        m_table->setItem(0, b, new QTableWidgetItem);
    }
    m_table->setHorizontalHeaderLabels(head);
    m_table->setVerticalHeaderLabels({ I18n::tr("imr_row") });
    m_table->horizontalHeader()->setMinimumSectionSize(30);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_table->setFixedHeight(m_table->horizontalHeader()->sizeHint().height() + m_table->rowHeight(0) + 4);
    v->addWidget(m_table);

    m_result = new QLabel(this);
    m_result->setObjectName(QStringLiteral("imrResult"));
    m_result->setWordWrap(true);
    m_result->setStyleSheet(QStringLiteral("font-weight:600;"));
    v->addWidget(m_result);
    m_note = new QLabel(this);
    m_note->setObjectName(QStringLiteral("imrNote"));
    m_note->setWordWrap(true);
    v->addWidget(m_note);
    m_plot = new MiniPlot(this);
    m_plot->setLabels(I18n::tr("imr_freq"), I18n::tr("imr_row"));
    m_plot->setXTickPow10(true);
    m_plot->setMinimumHeight(200);
    v->addWidget(m_plot);

    connect(m_table, &QTableWidget::itemChanged, this, [this] {
        recompute();
        emit edited();
    });
    connect(clear, &QPushButton::clicked, this, [this] {
        QStringList none;
        for (int b = 0; b < m_table->columnCount(); ++b) none << QString();
        setLevels(none);
    });
    connect(load, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, I18n::tr("imr_load"), QString(), I18n::tr("imr_filter"));
        if (!path.isEmpty()) loadFile(path);
    });
    connect(m_use, &QPushButton::clicked, this, [this] { emit useAsBare(m_lnw); });
    recompute();
}

bool ImpactRatingPanel::loadFile(const QString &path)
{
    QFile f(path);
    QStringList cells;
    for (int b = 0; b < m_table->columnCount(); ++b) cells << QString();
    int found = 0;
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        static const QRegularExpression sep(QStringLiteral("[,;\\s]+"));
        for (const QString &line : QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'))) {
            const QStringList c = line.trimmed().split(sep, Qt::SkipEmptyParts);
            bool okF = false, okL = false;
            const double hzv = c.value(0).toDouble(&okF), level = c.value(1).toDouble(&okL);
            if (!okF || !okL || !std::isfinite(level)) continue;   // 見出しなど
            for (int b = 0; b < cells.size(); ++b)
                if (std::fabs(hzv / ins::kThirdOctaveHz[b] - 1.0) < 0.03) {
                    if (cells[b].isEmpty()) ++found;
                    cells[b] = QString::number(level, 'g', 6);
                }
        }
    }
    if (!found) {
        m_note->setText(I18n::tr("imr_fail").arg(QFileInfo(path).fileName()));
        return false;
    }
    return setLevels(cells);
}

QStringList ImpactRatingPanel::levels() const
{
    QStringList cells;
    for (int b = 0; b < m_table->columnCount(); ++b) cells << m_table->item(0, b)->text();
    return cells;
}

bool ImpactRatingPanel::setLevels(const QStringList &cells)
{
    if (cells.size() != m_table->columnCount()) return false;
    {
        const QSignalBlocker hold(m_table);
        for (int b = 0; b < cells.size(); ++b) m_table->item(0, b)->setText(cells[b]);
    }
    recompute();
    emit edited();
    return true;
}

void ImpactRatingPanel::recompute()
{
    double level[ins::kNumBands];
    for (double &x : level) x = std::numeric_limits<double>::quiet_NaN();
    MiniSeries seen, ref;
    QStringList missing;
    bool low = true;
    for (int b = 0; b < m_table->columnCount(); ++b) {
        bool ok = false;
        const double x = m_table->item(0, b)->text().trimmed().toDouble(&ok);
        if (ok && std::isfinite(x)) {
            level[b] = x;
            seen.pts.push_back({ std::log10(ins::kThirdOctaveHz[b]), x });
        } else if (b < ins::kIsoFirst) {
            low = false;
        } else {
            missing << hz(ins::kThirdOctaveHz[b]);
        }
    }
    seen.markers = true;
    seen.label = I18n::tr("imr_measured");

    const ins::RatingResult r = missing.isEmpty() ? ins::weightedImpact(level) : ins::RatingResult();
    m_use->setEnabled(r.valid);
    if (!r.valid) {
        m_result->setText(seen.pts.isEmpty() ? I18n::tr("imr_empty")
                                             : I18n::tr("imr_missing").arg(missing.join(QStringLiteral(", "))));
        m_note->clear();
        m_plot->clearYRange();
        m_plot->setSeries({ seen });
        return;
    }
    m_lnw = r.value;
    const ins::RatingResult iic = ins::impactInsulationClass(level);
    bool ok = false;
    const int ci = ins::impactAdaptation(level, false, r.value, &ok);
    QString text = I18n::tr("imr_res").arg(r.value).arg(ci).arg(iic.value);
    if (low) text += I18n::tr("imr_res50").arg(ins::impactAdaptation(level, true, r.value, &ok));
    m_result->setText(text);
    QString note = I18n::tr("imr_dev").arg(r.sumDeficiency, 0, 'f', 1);
    if (iic.value < 110 - r.value) note += I18n::tr("imr_cap");
    m_note->setText(note);
    for (int i = 0; i < ins::kIsoCount; ++i)
        ref.pts.push_back({ std::log10(ins::kThirdOctaveHz[ins::kIsoFirst + i]), ins::impactReference(i) + r.shift });
    ref.color = QColor("#C2410C");
    ref.dashed = true;
    ref.label = I18n::tr("imr_ref");
    double lo = 1e300, hi = -1e300;
    for (const MiniSeries *q : { &seen, &ref })
        for (const QPointF &pt : q->pts) { lo = std::min(lo, pt.y()); hi = std::max(hi, pt.y()); }
    m_plot->setYRange(std::floor(lo) - 2.0, std::ceil(hi) + 6.0);   // 上は凡例の分
    m_plot->setSeries({ seen, ref });
}

} // namespace ofd
