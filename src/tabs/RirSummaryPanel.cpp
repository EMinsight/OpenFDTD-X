// RirSummaryPanel.cpp
#include "RirSummaryPanel.h"
#include "../acoustics/qt/AcousticResultModel.h"
#include "../acoustics/qt/QtAcousticAdapter.h"
#include "../core/Project.h"
#include "../I18n.h"
#include "../widgets/MiniPlot.h"
#include "TabHelpers.h"

#include <QFileInfo>
#include <QDateTime>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

using namespace ofd;
using namespace ofd::acoustics;

static const bool s_keys = [] {
    I18n::reg("rsum_run", "選んだ指標を RIR から計算", "Compute the chosen metrics from the RIR");
    I18n::reg("rsum_none", "RIR が決まっていません。「Image-Source」でこの室の RIR を作るか、「実測RIR分析」タブで WAV を選んでください。",
              "No RIR is set. Make one for this room with Image-Source, or choose a WAV on the RIR Analysis tab.");
    I18n::reg("rsum_ready", "読むファイル: %1", "File: %1");
    I18n::reg("rsum_err", "解析できませんでした: %1", "The analysis failed: %1");
    I18n::reg("rsum_done", "%1 の結果です。動的範囲 %2 dB。上のチェック・解析タイプ・対象帯域で、出すものが変わります。",
              "Results for %1. Dynamic range %2 dB. The check boxes, the analysis type and the target bands choose what is shown.");
    I18n::reg("rsum_third", "1/3 オクターブで計算できるのは 100 Hz〜5 kHz です。", "1/3-octave bands cover 100 Hz to 5 kHz.");
    I18n::reg("rsum_oct", "1 オクターブで計算できるのは 63 Hz〜8 kHz です。", "Octave bands cover 63 Hz to 8 kHz.");
    I18n::reg("rsum_lf", "LF は無指向の RIR だけからは求まりません。「Image-Source」の計算が、直方体の室の LF を表に出します。",
              "LF cannot be found from an omnidirectional RIR alone. The Image-Source calculation lists it for a box-shaped room.");
    I18n::reg("rsum_c_metric", "指標", "Metric");
    I18n::reg("rsum_c_band", "帯域", "Band");
    I18n::reg("rsum_c_value", "値", "Value");
    I18n::reg("rsum_c_note", "注意", "Note");
    I18n::reg("rsum_na", "算出不可", "Not computable");
    I18n::reg("rsum_wide", "全帯域", "All bands");
    I18n::reg("rsum_x_ms", "時間 [ms] (直接音から)", "time [ms] (from the direct sound)");
    I18n::reg("rsum_x_f", "周波数 [Hz]", "frequency [Hz]");
    I18n::reg("rsum_y_db", "レベル [dB] (最大値から)", "level [dB] (re maximum)");
    I18n::reg("rsum_y_s", "減衰時間 [s]", "decay time [s]");
    I18n::reg("rsum_y_mti", "変調伝達指数 MTI", "modulation transfer index MTI");
    return true;
}();

struct RirSummaryPanel::Result {
    QString key;
    QString error;
    RirAnalysisResult rir;
    std::vector<double> samples;
    double fs = 0.0;
};

namespace {
OperaAcousticSettings settingsOf(const Project &p)
{
    OperaAcousticSettings s = p.operaAcoustic();
    s.bandMode = p.acoustic().thirdOctave ? 2 : 1;
    return s;
}
// 「500」「1.25k」→「500 Hz」「1.25 kHz」
QString bandText(QString label)
{
    return label.endsWith(QLatin1Char('k')) ? label.chopped(1) + QStringLiteral(" kHz") : label + QStringLiteral(" Hz");
}
} // namespace

RirSummaryPanel::RirSummaryPanel(Project *project, QWidget *parent) : QWidget(parent), m_p(project)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    auto *row = new QHBoxLayout();
    m_run = new QPushButton(I18n::tr("rsum_run"), this);
    m_run->setObjectName(QStringLiteral("rirSummaryRun"));
    row->addWidget(m_run);
    row->addStretch(1);
    v->addLayout(row);
    m_status = new QLabel(this);
    m_status->setObjectName(QStringLiteral("rirSummaryStatus"));
    m_status->setWordWrap(true);
    v->addWidget(m_status);
    m_plot = new MiniPlot(this);
    m_plot->setMinimumHeight(190);
    v->addWidget(m_plot);
    m_table = new QTableWidget(0, 4, this);
    m_table->setObjectName(QStringLiteral("rirSummaryTable"));
    m_table->setHorizontalHeaderLabels({ I18n::tr("rsum_c_metric"), I18n::tr("rsum_c_band"), I18n::tr("rsum_c_value"), I18n::tr("rsum_c_note") });
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setMinimumHeight(180);
    v->addWidget(m_table);
    connect(m_run, &QPushButton::clicked, this, &RirSummaryPanel::compute);
    refresh();
}

RirSummaryPanel::~RirSummaryPanel() = default;

bool RirSummaryPanel::bandInRange(int range, double centerHz)
{
    // 帯域の端は 1/3 オクターブの半分だけ広くとる (呼び値と厳密な中心周波数の差で落とさない)
    const double lo = (range == 1 ? 500.0 : 125.0) / 1.12, hi = (range == 1 ? 2000.0 : 16000.0) * 1.12;
    return centerHz >= lo && centerHz <= hi;
}

QString RirSummaryPanel::inputKey() const
{
    const OperaAcousticSettings s = settingsOf(*m_p);
    const QFileInfo f(s.rirPath);
    QStringList k{ s.rirPath, QString::number(f.lastModified().toMSecsSinceEpoch()), QString::number(f.size()) };
    for (double v : { double(s.bandMode), double(s.channelMode), double(s.directSoundMethod), double(s.noiseCorrection), s.minimumDynamicRangeDb,
                      double(s.sweepDeconvolve), s.sweepStartHz, s.sweepEndHz, s.sweepSec })
        k << QString::number(v, 'g', 12);
    return k.join(QLatin1Char('|'));
}

void RirSummaryPanel::compute()
{
    if (m_p->operaAcoustic().rirPath.trimmed().isEmpty()) return refresh();
    std::unique_ptr<Result> r(new Result);
    r->key = inputKey();
    const AcousticResult<RirAnalysisResult> out = QtAcousticAdapter::analyzeFile(settingsOf(*m_p), &r->samples, &r->fs);
    if (out.success()) r->rir = out.value();
    else r->error = QString::fromStdString(out.message());
    m_result = std::move(r);
    show_();
}

void RirSummaryPanel::refresh()
{
    if (m_result && m_result->key != inputKey()) m_result.reset();
    show_();
}

void RirSummaryPanel::show_()
{
    const AcousticOpts &a = m_p->acoustic();
    const QString path = m_p->operaAcoustic().rirPath.trimmed();
    m_run->setEnabled(!path.isEmpty());
    const bool ok = m_result && m_result->error.isEmpty();
    m_table->setVisible(ok);
    m_plot->setVisible(ok && a.impulseResponse);
    m_table->setRowCount(0);
    if (!ok) {
        m_plot->setSeries({});
        m_status->setText(path.isEmpty() ? I18n::tr("rsum_none")
                          : m_result ? I18n::tr("rsum_err").arg(m_result->error)
                                     : I18n::tr("rsum_ready").arg(QFileInfo(path).fileName()));
        return;
    }
    const RirAnalysisResult &r = m_result->rir;
    QStringList text{ I18n::tr("rsum_done").arg(QFileInfo(path).fileName(), QString::number(r.preprocess.dynamicRangeDb, 'f', 0)),
                      I18n::tr(a.thirdOctave ? "rsum_third" : "rsum_oct") };
    if (a.lf) text << I18n::tr("rsum_lf");
    m_status->setText(text.join(QLatin1Char('\n')));

    // ── 表: 選んだ指標 × 対象帯域 ──
    const auto wanted = [&a](const QString &m) {
        return m == QLatin1String("T20") || m == QLatin1String("T30") ? a.rt60
             : m == QLatin1String("EDT") ? a.edt : m == QLatin1String("C80") ? a.c80
             : m == QLatin1String("D50") ? a.d50 : m == QLatin1String("STI") ? a.sti : false;
    };
    QStringList inRange;
    for (const BandMetricsResult &b : r.bands)
        if (!b.band.fullBand && bandInRange(a.bandRange, b.band.centerHz)) inRange << QString::fromStdString(b.band.label);
    const auto add = [this](int row, int col, const QString &t) { m_table->setItem(row, col, tabhelp::roItem(t)); };
    for (const AcousticResultRow &q : AcousticResultModel::metricRows(r)) {
        if (!wanted(q.metric) || (q.metric != QLatin1String("STI") && !inRange.contains(q.band))) continue;
        const int n = m_table->rowCount();
        m_table->insertRow(n);
        add(n, 0, q.metric);
        add(n, 1, q.metric == QLatin1String("STI") ? I18n::tr("rsum_wide") : bandText(q.band));
        add(n, 2, q.valid ? q.valueText + (q.unit == QLatin1String("-") ? QString() : QLatin1Char(' ') + q.unit) : I18n::tr("rsum_na"));
        add(n, 3, q.warning);
    }

    // ── 図: 解析タイプ ──
    QVector<MiniSeries> series;
    const bool time = a.analysisType == 0;
    m_plot->setXTickPow10(!time);
    m_plot->clearYRange();
    if (time) {
        MiniSeries s;
        const std::vector<double> &x = m_result->samples;
        double top = 0.0;
        for (double v : x) top = std::max(top, std::fabs(v));
        // 区間ごとの最大値 (間引いてもピークが消えない)
        const std::size_t step = std::max<std::size_t>(1, x.size() / 1200);
        for (std::size_t i = 0; top > 0.0 && i < x.size(); i += step) {
            double peak = 0.0;
            for (std::size_t j = i; j < std::min(x.size(), i + step); ++j) peak = std::max(peak, std::fabs(x[j]));
            s.pts << QPointF(1000.0 * (double(i) / m_result->fs - r.directSound.timeSeconds), 20.0 * std::log10(std::max(peak / top, 1e-5)));
        }
        series << s;
        m_plot->setLabels(I18n::tr("rsum_x_ms"), I18n::tr("rsum_y_db"));
    } else if (a.analysisType == 1) {
        static const struct { const char *name; MetricValue AcousticMetricsSet::*m; const char *color; } k[] = {
            { "EDT", &AcousticMetricsSet::edt, "#C42B1C" }, { "T20", &AcousticMetricsSet::t20, "#0078D4" }, { "T30", &AcousticMetricsSet::t30, "#2E8B57" } };
        for (const auto &c : k) {
            MiniSeries s;
            s.label = QLatin1String(c.name);
            s.color = QColor(c.color);
            s.markers = true;
            for (const BandMetricsResult &b : r.bands)
                if (inRange.contains(QString::fromStdString(b.band.label)) && b.filterOk && (b.metrics.*c.m).valid)
                    s.pts << QPointF(std::log10(b.band.centerHz), (b.metrics.*c.m).value);
            series << s;
        }
        m_plot->setLabels(I18n::tr("rsum_x_f"), I18n::tr("rsum_y_s"));
    } else {
        MiniSeries s;
        s.markers = true;
        for (const StiBandResult &b : r.sti.bands)
            if (b.valid) s.pts << QPointF(std::log10(b.centerHz), b.mti);
        series << s;
        m_plot->setYRange(0.0, 1.0);
        m_plot->setLabels(I18n::tr("rsum_x_f"), I18n::tr("rsum_y_mti"));
    }
    m_plot->setSeries(series);
}
