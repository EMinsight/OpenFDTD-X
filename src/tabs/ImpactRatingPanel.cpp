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
    I18n::reg("imr_hint_after",
              "床仕上げの低減量 ΔL や天井の低減量 ΔLd を帯域ごとに入れると、施工した後の Ln,w・CI・IIC も求めます "
              "(EN 12354-2 の直接の経路: 測定値 − ΔL − ΔLd)。製品の試験成績書の値を入れてください。"
              "この場合の測定値は、仕上げも天井も無い床のものです。",
              "Enter the reduction of a floor covering (ΔL) or a ceiling (ΔLd) in each band to get Ln,w, CI and IIC after it is "
              "fitted (direct path of EN 12354-2: measured − ΔL − ΔLd). Use the values of the product's test report. "
              "The measured levels must then be those of the floor without covering or ceiling.");
    I18n::reg("imr_load", "表を読む (.csv)", "Load a table (.csv)");
    I18n::reg("imr_load_tip", "表で選んでいる行に読み込みます。", "Loads into the selected row of the table.");
    I18n::reg("imr_clear", "消す", "Clear");
    I18n::reg("imr_use", "この Ln,w を素床の値に使う", "Use this Ln,w as the bare floor");
    I18n::reg("imr_use_tip",
              "仕上げの無い床で測ったときに使います。上の「素床 (仕上げ無し) の Ln,w」に入れ、床仕上げの低減量を引きます。",
              "For a floor measured without a covering. It goes into the bare-floor field above, and the covering is subtracted.");
    I18n::reg("imr_filter", "測定値の表 (*.csv *.txt *.tsv);;すべて (*)", "Measured levels (*.csv *.txt *.tsv);;All files (*)");
    I18n::reg("imr_row", "レベル [dB]", "Level [dB]");
    I18n::reg("imr_row_cover", "床仕上げ ΔL [dB]", "Covering ΔL [dB]");
    I18n::reg("imr_row_ceil", "天井 ΔLd [dB]", "Ceiling ΔLd [dB]");
    I18n::reg("imr_after", "施工した後: ", "After fitting: ");
    I18n::reg("imr_after_line", "施工した後 (計算)", "After fitting (computed)");
    I18n::reg("imr_after_gain", " (Ln,w は %1 dB 下がります)", " (Ln,w falls by %1 dB)");
    I18n::reg("imr_after_worse", " (Ln,w は %1 dB 上がります)", " (Ln,w rises by %1 dB)");
    I18n::reg("imr_after_missing", "施工した後は未計算 — 低減量の無い帯域: %1 Hz",
              "Not computed after fitting — bands without a reduction: %1 Hz");
    I18n::reg("imr_after_flank", "\n壁を伝わる側路の分は入っていません。現場ではこれより大きくなることがあります。",
              "\nFlanking through the walls is not included; the level on site can be higher.");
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

// Ln,w・CI・IIC を 1 行にする
QString summary(const double *level, bool low, const ins::RatingResult &r)
{
    bool ok = false;
    const int ci = ins::impactAdaptation(level, false, r.value, &ok);
    QString text = I18n::tr("imr_res").arg(r.value).arg(ci).arg(ins::impactInsulationClass(level).value);
    if (low) text += I18n::tr("imr_res50").arg(ins::impactAdaptation(level, true, r.value, &ok));
    return text;
}
} // namespace

ImpactRatingPanel::ImpactRatingPanel(QWidget *parent) : QWidget(parent)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    auto *hint = new QLabel(I18n::tr("imr_hint"), this);
    hint->setWordWrap(true);
    v->addWidget(hint);
    auto *hint2 = new QLabel(I18n::tr("imr_hint_after"), this);
    hint2->setWordWrap(true);
    v->addWidget(hint2);

    auto *tools = new QHBoxLayout;
    auto *load = new QPushButton(I18n::tr("imr_load"), this);
    load->setToolTip(I18n::tr("imr_load_tip"));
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
    m_table = new QTableWidget(RowCount, bands, this);
    m_table->setObjectName(QStringLiteral("imrLevels"));
    QStringList head;
    for (int b = 0; b < bands; ++b) {
        head << hz(ins::kThirdOctaveHz[b]);
        for (int r = 0; r < RowCount; ++r) m_table->setItem(r, b, new QTableWidgetItem);
    }
    m_table->setHorizontalHeaderLabels(head);
    m_table->setVerticalHeaderLabels({ I18n::tr("imr_row"), I18n::tr("imr_row_cover"), I18n::tr("imr_row_ceil") });
    m_table->setCurrentCell(Measured, 0);
    m_table->horizontalHeader()->setMinimumSectionSize(30);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_table->setFixedHeight(m_table->horizontalHeader()->sizeHint().height() + RowCount * m_table->rowHeight(0) + 4);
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
    m_after = new QLabel(this);
    m_after->setObjectName(QStringLiteral("imrAfter"));
    m_after->setWordWrap(true);
    m_after->setStyleSheet(QStringLiteral("font-weight:600;"));
    v->addWidget(m_after);
    m_plot = new MiniPlot(this);
    m_plot->setLabels(I18n::tr("imr_freq"), I18n::tr("imr_row"));
    m_plot->setXTickPow10(true);
    m_plot->setMinimumHeight(200);
    v->addWidget(m_plot);

    connect(m_table, &QTableWidget::itemChanged, this, [this](QTableWidgetItem *item) {
        recompute();
        emit edited(item->row());
    });
    connect(clear, &QPushButton::clicked, this, [this] {
        QStringList none;
        for (int b = 0; b < m_table->columnCount(); ++b) none << QString();
        for (int r = 0; r < RowCount; ++r) setLevels(none, Row(r));
    });
    connect(load, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, I18n::tr("imr_load"), QString(), I18n::tr("imr_filter"));
        if (!path.isEmpty()) loadFile(path, Row(std::max(0, m_table->currentRow())));
    });
    connect(m_use, &QPushButton::clicked, this, [this] { emit useAsBare(m_lnw); });
    recompute();
}

bool ImpactRatingPanel::loadFile(const QString &path, Row row)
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
    return setLevels(cells, row);
}

QStringList ImpactRatingPanel::levels(Row row) const
{
    QStringList cells;
    for (int b = 0; b < m_table->columnCount(); ++b) cells << m_table->item(row, b)->text();
    return cells;
}

bool ImpactRatingPanel::setLevels(const QStringList &cells, Row row)
{
    if (cells.size() != m_table->columnCount()) return false;
    {
        const QSignalBlocker hold(m_table);
        for (int b = 0; b < cells.size(); ++b) m_table->item(row, b)->setText(cells[b]);
    }
    recompute();
    emit edited(row);
    return true;
}

QStringList ImpactRatingPanel::read(Row row, double *out, bool *used) const
{
    QStringList missing;
    *used = false;
    for (int b = 0; b < ins::kNumBands; ++b) out[b] = std::numeric_limits<double>::quiet_NaN();
    for (int b = 0; b < m_table->columnCount(); ++b) {
        const QString text = m_table->item(row, b)->text().trimmed();
        bool ok = false;
        const double x = text.toDouble(&ok);
        if (!text.isEmpty()) *used = true;
        if (ok && std::isfinite(x)) out[b] = x;
        else if (b >= ins::kIsoFirst) missing << hz(ins::kThirdOctaveHz[b]);
    }
    return missing;
}

void ImpactRatingPanel::recompute()
{
    const auto curve = [this](const double *level) {
        MiniSeries s;
        for (int b = 0; b < m_table->columnCount(); ++b)
            if (std::isfinite(level[b])) s.pts.push_back({ std::log10(ins::kThirdOctaveHz[b]), level[b] });
        return s;
    };
    const auto hasLow = [](const double *level) {
        return std::all_of(level, level + ins::kIsoFirst, [](double x) { return std::isfinite(x); });
    };
    double level[ins::kNumBands];
    bool any = false;
    const QStringList missing = read(Measured, level, &any);
    MiniSeries seen = curve(level), ref;
    seen.markers = true;
    seen.label = I18n::tr("imr_measured");

    const ins::RatingResult r = missing.isEmpty() ? ins::weightedImpact(level) : ins::RatingResult();
    m_use->setEnabled(r.valid);
    m_after->clear();
    if (!r.valid) {
        m_result->setText(seen.pts.isEmpty() ? I18n::tr("imr_empty")
                                             : I18n::tr("imr_missing").arg(missing.join(QStringLiteral(", "))));
        m_note->clear();
        m_plot->clearYRange();
        m_plot->setSeries({ seen });
        return;
    }
    m_lnw = r.value;
    m_result->setText(summary(level, hasLow(level), r));
    QString note = I18n::tr("imr_dev").arg(r.sumDeficiency, 0, 'f', 1);
    if (ins::impactInsulationClass(level).value < 110 - r.value) note += I18n::tr("imr_cap");
    m_note->setText(note);
    for (int i = 0; i < ins::kIsoCount; ++i)
        ref.pts.push_back({ std::log10(ins::kThirdOctaveHz[ins::kIsoFirst + i]), ins::impactReference(i) + r.shift });
    ref.color = QColor("#C2410C");
    ref.dashed = true;
    ref.label = I18n::tr("imr_ref");
    QVector<MiniSeries> all{ seen, ref };

    // 床仕上げと天井を足した後。書いてある行だけを引く (全部空の行は「無い」)
    double after[ins::kNumBands];
    std::copy(level, level + ins::kNumBands, after);
    bool fitted = false;
    QStringList gaps;
    for (const Row row : { Covering, Ceiling }) {
        double d[ins::kNumBands];
        const QStringList miss = read(row, d, &any);
        if (!any) continue;
        fitted = true;
        for (const QString &m : miss) if (!gaps.contains(m)) gaps << m;
        for (int b = 0; b < ins::kNumBands; ++b) after[b] -= d[b];
    }
    if (!gaps.isEmpty()) {
        m_after->setText(I18n::tr("imr_after_missing").arg(gaps.join(QStringLiteral(", "))));
    } else if (fitted) {
        const ins::RatingResult q = ins::weightedImpact(after);
        const int fall = r.value - q.value;
        m_after->setText(I18n::tr("imr_after") + summary(after, hasLow(after), q)
                         + I18n::tr(fall < 0 ? "imr_after_worse" : "imr_after_gain").arg(std::abs(fall))
                         + I18n::tr("imr_after_flank"));
        MiniSeries s = curve(after);
        s.markers = true;
        s.color = QColor("#15803D");
        s.label = I18n::tr("imr_after_line");
        all << s;
    }
    double lo = 1e300, hi = -1e300;
    for (const MiniSeries &q : all)
        for (const QPointF &pt : q.pts) { lo = std::min(lo, pt.y()); hi = std::max(hi, pt.y()); }
    m_plot->setYRange(std::floor(lo) - 2.0, std::ceil(hi) + 6.0);   // 上は凡例の分
    m_plot->setSeries(all);
}

} // namespace ofd
