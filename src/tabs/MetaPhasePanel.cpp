// MetaPhasePanel.cpp
#include "MetaPhasePanel.h"
#include "../I18n.h"
#include "../core/Project.h"
#include "../kernel/SweepRunner.h"
#include "../widgets/MiniPlot.h"
#include "TabHelpers.h"
#include "TimeText.h"

#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTableWidget>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

using namespace ofd;

namespace {

void registerStrings()
{
    static bool done = false;
    if (done) return;
    done = true;
    I18n::reg("mpl_title", "位相ライブラリ (寸法 → 透過位相)",
              "Phase library (size → transmission phase)");
    I18n::reg("mpl_hint",
              "上の単位セルの寸法 (柱・穴は直径、十字は腕の長さ。腕の幅は固定) を振って "
              "orcwa を 1 点ずつ実行し、0 次透過光の透過率と位相を求めます。周期・層・"
              "波長・入射角は今の設定を使い、設定そのものは変えません。位相は入射と同じ"
              "偏波の成分で、光路が長いほど増える向きです。同じ構造が並ぶ周期配列での値"
              "です。場所ごとの寸法の割り当ては下の位相設計で行います。",
              "Sweeps the unit-cell size above (diameter for pillars and holes, arm length "
              "for crosses with the arm width fixed), runs orcwa once per point, and gives "
              "the zero-order transmittance and phase. The current period, layers, "
              "wavelengths and incidence are used and your settings are not changed. The "
              "phase is that of the component with the incident polarization and grows with "
              "optical path. Values are for a uniform periodic array; the phase design "
              "below assigns sizes to positions.");
    I18n::reg("mpl_range", "寸法の範囲", "Size range");
    I18n::reg("mpl_points", "点", "points");
    I18n::reg("mpl_run", "ライブラリを計算", "Compute library");
    I18n::reg("mpl_stop", "中止", "Stop");
    I18n::reg("mpl_csv", "CSV 保存", "Save CSV");
    I18n::reg("mpl_view", "表示", "Show");
    I18n::reg("mpl_d", "直径 [nm]", "Diameter [nm]");
    I18n::reg("mpl_l", "腕の長さ [nm]", "Arm length [nm]");
    I18n::reg("mpl_t0", "0 次透過率", "Zero-order T");
    I18n::reg("mpl_phase", "位相 [°]", "Phase [deg]");
    I18n::reg("mpl_failed", "失敗", "failed");
    I18n::reg("mpl_running", "%2 点中 %1 点が完了。計算中: %3",
              "%1 of %2 points done. Running: %3");
    I18n::reg("mpl_left", "経過 %1、残り 約 %2", "Elapsed %1, about %2 left");
    I18n::reg("mpl_left_guess", "経過 %1、残り 約 %2 (おおよその目安)",
              "Elapsed %1, about %2 left (rough guess)");
    I18n::reg("mpl_left_over", "経過 %1、まもなく終わる見込みです",
              "Elapsed %1, expected to finish soon");
    I18n::reg("mpl_estimate",
              "計算時間の目安: 約 %1 (寸法 %2 点 × 波長 %3 点)。PC の速さで変わります。",
              "Estimated time: about %1 (%2 sizes × %3 wavelengths). Depends on the PC.");
    I18n::reg("mpl_parallel",
              "%1 点を同時に計算します (ツールバーのスレッド数とコア数、メモリの目安で決まり"
              "ます)。",
              "Solves %1 points at the same time (set by the toolbar threads, the number of "
              "cores and the estimated memory).");
    I18n::reg("mpl_estimate_cut",
              "次数を下げると大きく短くなります (時間は次数のほぼ 6 乗)。",
              "Fewer harmonics shorten it greatly (time grows with about the 6th power).");
    I18n::reg("mpl_no_check",
              "この次数では、下の位相設計を orcwa で検証できません。検証もする場合は、縦横の"
              "次数を %1 以下にしてください。",
              "With this many harmonics the phase design below cannot be checked with orcwa. "
              "To check it as well, use %1 harmonics or fewer in both directions.");
    I18n::reg("mpl_summary",
              "%1 点中 %2 点が有効。位相の変化幅 %3°、0 次透過率の最小 %4",
              "%2 of %1 points valid. Phase span %3°, lowest zero-order T %4");
    I18n::reg("mpl_short",
              "位相の変化幅が 360° に届いていません。全位相を使う設計には、層を厚くする、"
              "寸法の範囲を広げるなどが必要です。",
              "The phase span is below 360°. A design that needs every phase requires, for "
              "example, a thicker layer or a wider size range.");
    I18n::reg("mpl_coarse",
              "隣の点との位相差が最大 %1° あります。180° に近いと回った向きを決められない"
              "ので、点数を増やしてください。",
              "Neighbouring points differ by up to %1°. Near 180° the direction of rotation "
              "is ambiguous; use more points.");
    I18n::reg("mpl_partial", "失敗した点があります。計算コンソールのログを確認してください。",
              "Some points failed. Check the log in the calculation console.");
    I18n::reg("mpl_stopped", "中止しました (%1 点まで計算済み)", "Stopped (%1 points computed)");
    I18n::reg("mpl_old",
              "計算は終わりましたが rcwa_amplitudes.csv がありません。複素振幅を出力する"
              "新しい orcwa が必要です。",
              "The runs finished but rcwa_amplitudes.csv is missing. A newer orcwa that "
              "writes complex amplitudes is required.");
    I18n::reg("mpl_nothing", "位相を求められた点がありません",
              "No point gave a transmission phase");
    I18n::reg("mpl_start_err", "掃引を開始できませんでした。計算コンソールのログを確認"
              "してください。",
              "The sweep could not start. Check the log in the calculation console.");
    I18n::reg("mpl_need_rcwa", "ソルバーを RCWA または FMM にしてください",
              "Set the solver to RCWA or FMM");
    I18n::reg("mpl_need_size",
              "寸法の範囲か対象層を確認してください (0 < 直径 ≤ 周期、十字は幅 ≤ 長さ ≤ "
              "周期。始点と終点は別の値。対象層は最初と最後以外)",
              "Check the size range and the target layer (0 < diameter ≤ period; for a "
              "cross width ≤ length ≤ period; different start and end; not the first or "
              "last layer)");
    I18n::reg("mpl_need_stack", "RCWA の層・形状の設定に誤りがあります",
              "The RCWA layers or shapes are invalid");
    I18n::reg("mpl_need_bin", "orcwa が見つかりません (カーネルパス設定で指定できます)",
              "orcwa was not found (set it in the kernel path settings)");
    I18n::reg("mpl_contrast",
              "対象層の ε1 / ε2 の大小が選んだ構造と逆です。",
              "The ε1 / ε2 contrast of the target layer is opposite to the selected structure.");
}

SweepConfig sweepConfig(const OpticalOpts &o, int layer)
{
    SweepConfig c;
    c.kind = SweepKind::MetaSize;
    c.from = o.metaSweepFrom_nm;
    c.to = o.metaSweepTo_nm;
    c.points = o.metaSweepPoints;
    c.metaLayer = layer;
    return c;
}

} // namespace

MetaPhasePanel::MetaPhasePanel(Project *project, QWidget *parent)
    : QWidget(parent), m_p(project)
{
    registerStrings();
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 8, 0, 0);
    auto *title = new QLabel(I18n::tr("mpl_title"), this);
    QFont f = title->font();
    f.setBold(true);
    title->setFont(f);
    v->addWidget(title);
    auto *hint = new QLabel(I18n::tr("mpl_hint"), this);
    hint->setWordWrap(true);
    hint->setStyleSheet("font-size:11px; color:palette(mid);");
    v->addWidget(hint);

    m_from = new QLineEdit(this);
    m_to = new QLineEdit(this);
    m_from->setMaximumWidth(80);
    m_to->setMaximumWidth(80);
    m_points = new QSpinBox(this);
    m_points->setRange(2, 201);
    auto *row = new QHBoxLayout;
    row->addWidget(new QLabel(I18n::tr("mpl_range"), this));
    row->addWidget(m_from);
    row->addWidget(new QLabel(QStringLiteral("→"), this));
    row->addWidget(m_to);
    row->addWidget(new QLabel(QStringLiteral("nm"), this));
    row->addWidget(m_points);
    row->addWidget(new QLabel(I18n::tr("mpl_points"), this));
    m_run = new QPushButton(I18n::tr("mpl_run"), this);
    m_run->setObjectName(QStringLiteral("metaPhaseRun"));
    row->addWidget(m_run);
    row->addStretch(1);
    v->addLayout(row);

    m_estimate = new QLabel(this);
    m_estimate->setObjectName(QStringLiteral("metaPhaseEstimate"));
    m_estimate->setWordWrap(true);
    v->addWidget(m_estimate);
    m_status = new QLabel(this);
    m_status->setObjectName(QStringLiteral("metaPhaseStatus"));
    m_status->setWordWrap(true);
    v->addWidget(m_status);

    m_result = new QWidget(this);
    auto *rv = new QVBoxLayout(m_result);
    rv->setContentsMargins(0, 0, 0, 0);
    auto *sel = new QHBoxLayout;
    sel->addWidget(new QLabel(I18n::tr("mpl_view"), m_result));
    m_freq = new QComboBox(m_result);
    m_pol = new QComboBox(m_result);
    m_pol->addItem(QStringLiteral("TE"));
    m_pol->addItem(QStringLiteral("TM"));
    m_csv = new QPushButton(I18n::tr("mpl_csv"), m_result);
    sel->addWidget(m_freq);
    sel->addWidget(m_pol);
    sel->addWidget(m_csv);
    sel->addStretch(1);
    rv->addLayout(sel);
    m_phasePlot = new MiniPlot(m_result);
    m_phasePlot->setMinimumHeight(170);
    rv->addWidget(m_phasePlot);
    m_tPlot = new MiniPlot(m_result);
    m_tPlot->setMinimumHeight(130);
    m_tPlot->setYRange(0.0, 1.0);
    rv->addWidget(m_tPlot);
    m_table = new QTableWidget(0, 3, m_result);
    m_table->setObjectName(QStringLiteral("metaPhaseTable"));
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_table->verticalHeader()->setVisible(false);
    m_table->setMinimumHeight(180);
    rv->addWidget(m_table);
    m_result->setVisible(false);
    v->addWidget(m_result);

    m_sweeper = new SweepRunner(this);
    connect(m_sweeper, &SweepRunner::logLine, this, &MetaPhasePanel::sweepLog);
    connect(m_sweeper, &SweepRunner::pointStarted, this,
            [this](int i, int n, const QString &label) {
        m_count = n;
        m_active.push_back({ i, label, m_total.elapsed() * 1e-3 });
        showProgress();
        m_tick->start();
    });
    connect(m_sweeper, &SweepRunner::pointFinished, this,
            [this](int i, const SweepResult &) {
        for (int k = 0; k < m_active.size(); ++k) {
            if (m_active[k].index != i) continue;
            m_spent += m_total.elapsed() * 1e-3 - m_active[k].since;
            m_active.removeAt(k);
            break;
        }
        m_guess = m_spent / ++m_done;    // 終わった点の平均で見積もり直す
    });
    m_tick = new QTimer(this);
    m_tick->setInterval(1000);
    connect(m_tick, &QTimer::timeout, this, &MetaPhasePanel::showProgress);
    connect(m_p, &Project::changed, this, &MetaPhasePanel::updateEstimate);
    connect(m_sweeper, &SweepRunner::finished, this, [this](bool) { onFinished(); });
    connect(m_run, &QPushButton::clicked, this, &MetaPhasePanel::startOrStop);
    connect(m_csv, &QPushButton::clicked, this, &MetaPhasePanel::exportCsv);
    connect(m_from, &QLineEdit::editingFinished, this, &MetaPhasePanel::edited);
    connect(m_to, &QLineEdit::editingFinished, this, &MetaPhasePanel::edited);
    connect(m_points, &QSpinBox::valueChanged, this, &MetaPhasePanel::edited);
    connect(m_freq, &QComboBox::currentIndexChanged, this, &MetaPhasePanel::rebuild);
    connect(m_pol, &QComboBox::currentIndexChanged, this, &MetaPhasePanel::rebuild);
    refresh();
}

void MetaPhasePanel::setStatus(const QString &text, bool bad)
{
    m_status->setStyleSheet(bad ? QStringLiteral("color: #C42B1C;") : QString());
    m_status->setText(text);
}

void MetaPhasePanel::apply()
{
    OpticalOpts &o = m_p->optical();
    o.metaSweepFrom_nm = m_from->text().toDouble();
    o.metaSweepTo_nm = m_to->text().toDouble();
    o.metaSweepPoints = m_points->value();
}

void MetaPhasePanel::refresh()
{
    const OpticalOpts &o = m_p->optical();
    const QSignalBlocker b(m_points);
    m_from->setText(QString::number(o.metaSweepFrom_nm, 'g', 8));
    m_to->setText(QString::number(o.metaSweepTo_nm, 'g', 8));
    m_points->setValue(o.metaSweepPoints);
    updateEstimate();
}

namespace {

bool kernelMirrors(RunConfig rc)
{
    rc.kernel = Kernel::RCWA;
    rc.engine = Engine::CPU;
    return rcwa::solvesByMirror(Runner::resolvedSolverPath(rc));
}

// 掃引する層。ここで決まるのは目安だけなので、画面の値を取り込まずに今の構造から見る
// (違っていれば鏡像対称を数えず、長めの目安になる)
int shapedLayer(const OpticalOpts &o)
{
    return o.rcwaShapes.isEmpty() ? 2 : o.rcwaShapes.first().layer;
}

} // namespace

int MetaPhasePanel::mirrorAxes(bool supercell) const
{
    const OpticalOpts &o = m_p->optical();
    return kernelMirrors(m_runCfg) ? metaMirrorAxes(o, shapedLayer(o), supercell) : 0;
}

double MetaPhasePanel::pointSeconds() const
{
    const double n = metaMirrorSize(rcwaMetaCellMatrix(m_p->optical(), 1), mirrorAxes(false));
    return kMetaCheckRate * std::pow(n, 3.0) * (std::max(m_p->general().f1div, 0) + 1);
}

int MetaPhasePanel::parallelRuns() const
{
    const double n = metaMirrorMemorySize(rcwaMetaCellMatrix(m_p->optical(), 1), mirrorAxes(false));
    return metaParallelRuns(int(n), m_runCfg.threads, QThread::idealThreadCount());
}

void MetaPhasePanel::updateEstimate()
{
    const OpticalOpts &o = m_p->optical();
    const int n = SweepRunner::plan(sweepConfig(o, 2)).size();
    const bool show = Runner::kernelForProject(*m_p) == Kernel::RCWA && n > 0;
    m_estimate->setVisible(show);
    if (!show) return;
    const int k = std::min(parallelRuns(), n);
    const double total = std::ceil(double(n) / k) * pointSeconds()
                       * (k > 1 ? kMetaParallelLoss : 1.0);
    QStringList s;
    s << I18n::tr("mpl_estimate").arg(timeSpanText(total, true)).arg(n)
             .arg(std::max(m_p->general().f1div, 0) + 1);
    if (k > 1) s << I18n::tr("mpl_parallel").arg(k);
    if (total > 1800.0) s << I18n::tr("mpl_estimate_cut");
    // 検証の 1 周期は少なくとも構造 3 個
    const int limit = metaMirrorLimit(kMetaMaxCellMatrix, mirrorAxes(true));
    const bool noCheck = rcwaMetaMaxCells(o, limit) < 3;
    if (noCheck)
        s << I18n::tr("mpl_no_check").arg(rcwaMetaMaxHarmonics(3, limit));
    m_estimate->setStyleSheet(total > 1800.0 || noCheck ? QStringLiteral("color: #C42B1C;")
                                                        : QString());
    m_estimate->setText(s.join(QLatin1Char('\n')));
}

void MetaPhasePanel::showProgress()
{
    if (!m_sweeper->isRunning() || m_stopped) {
        m_tick->stop();
        return;
    }
    const double now = m_total.elapsed() * 1e-3;
    QVector<double> ages;
    QStringList labels;
    for (const Active &a : m_active) {
        ages.push_back(now - a.since);
        labels << a.label;
    }
    const double left = metaSweepRemaining(ages, m_count - m_done - m_active.size(), m_guess);
    const QString so = timeSpanText(now, false);
    setStatus(I18n::tr("mpl_running").arg(m_done).arg(m_count)
                      .arg(labels.join(QStringLiteral(", ")))
                  + QLatin1Char('\n')
                  + (left <= 0.0 ? I18n::tr("mpl_left_over").arg(so)
                                 : I18n::tr(m_done > 0 ? "mpl_left" : "mpl_left_guess")
                                       .arg(so, timeSpanText(left, true))), false);
}

void MetaPhasePanel::clearResults()
{
    // 別のプロジェクトの結果を混ぜない。実行中なら止める
    if (m_sweeper->isRunning()) m_sweeper->stop();
    m_runs.clear();
    m_lib = MetaPhaseLibrary();
    m_result->setVisible(false);
    setStatus(QString(), false);
    m_ctx = MetaLibraryContext();
    emit libraryChanged(m_lib, m_ctx);
}

QString MetaPhasePanel::blockReason(int layer) const
{
    if (Runner::kernelForProject(*m_p) != Kernel::RCWA)
        return I18n::tr("mpl_need_rcwa");
    const QVector<double> v = SweepRunner::plan(sweepConfig(m_p->optical(), layer));
    if (v.isEmpty() || !SweepRunner::metaValuesOk(*m_p, v, layer))
        return I18n::tr("mpl_need_size");
    OpticalOpts o = m_p->optical();
    applyRcwaMetasurface(o, layer);
    if (!isValidRcwaOptions(o)) return I18n::tr("mpl_need_stack");
    RunConfig rc = m_runCfg;
    rc.kernel = Kernel::RCWA;
    rc.engine = Engine::CPU;
    if (Runner::resolvedSolverPath(rc).isEmpty()) return I18n::tr("mpl_need_bin");
    return QString();
}

void MetaPhasePanel::startOrStop()
{
    if (m_sweeper->isRunning()) {
        m_stopped = true;
        m_sweeper->stop();
        return;
    }
    const int layer = m_prepare ? m_prepare() : 2;
    const QString why = blockReason(layer);
    if (!why.isEmpty()) {
        setStatus(why, true);
        return;
    }
    const OpticalOpts &o = m_p->optical();
    SweepConfig cfg = sweepConfig(o, layer);
    cfg.run = m_runCfg;
    cfg.run.kernel = Kernel::RCWA;
    cfg.run.engine = Engine::CPU;        // RCWA は orcwa (CPU) だけが解ける
    cfg.run.mode = RunMode::Solver;      // RCWA にポスト処理は無い
    cfg.parallel = parallelRuns();
    if (cfg.parallel > 1) cfg.run.threads = 1;
    // 平面波の掃引 (sweep/) と混ざらない場所に置く
    cfg.baseDir = QDir(Runner::resolveWorkingDir(m_p, cfg.run))
                      .filePath(QStringLiteral("meta_sweep"));
    m_ctx = MetaLibraryContext();
    m_ctx.period_nm = o.metaPeriod_nm;
    m_ctx.theta_deg = o.rcwaTheta_deg;
    m_ctx.shape = o.metaShape;
    m_ctx.crossW_nm = o.metaCrossW_nm;
    m_ctx.layer = layer;
    m_ctx.workDir = QDir(cfg.baseDir).filePath(QStringLiteral("steering"));
    m_opts = o;
    m_phi = o.rcwaPhi_deg;
    m_note = rcwaMetaContrastOk(o, layer) ? QString() : I18n::tr("mpl_contrast");
    m_runs.clear();
    m_stopped = false;
    m_guess = pointSeconds() * (cfg.parallel > 1 ? kMetaParallelLoss : 1.0);
    m_spent = 0.0;
    m_done = m_count = 0;
    m_active.clear();
    m_total.start();
    m_result->setVisible(false);
    emit libraryChanged(MetaPhaseLibrary(), MetaLibraryContext());
    if (!m_sweeper->start(*m_p, cfg)) {
        setStatus(m_sweeper->busyDir().isEmpty()
            ? I18n::tr("mpl_start_err")
            : I18n::tr("run_dir_busy").arg(m_sweeper->busyDir()), true);
        return;
    }
    if (m_sweeper->isRunning()) m_run->setText(I18n::tr("mpl_stop"));
}

void MetaPhasePanel::onFinished()
{
    m_tick->stop();
    m_run->setText(I18n::tr("mpl_run"));
    m_runs.clear();
    bool anyOk = false;
    for (const SweepResult &r : m_sweeper->results()) {
        MetaPhaseRun run;
        run.size_nm = r.value;
        if (r.ok) {
            anyOk = true;
            const QDir d(r.dir);
            run.amps = rcwa::readAmplitudes(d.filePath(QStringLiteral("rcwa_amplitudes.csv")));
            run.orders = rcwa::readOrders(d.filePath(QStringLiteral("rcwa_orders.csv")));
        }
        m_runs.push_back(run);
    }
    // 終点 < 始点でも寸法の昇順で展開する
    if (m_runs.size() > 1 && m_runs.first().size_nm > m_runs.last().size_nm)
        std::reverse(m_runs.begin(), m_runs.end());

    QVector<double> freqs;
    for (const MetaPhaseRun &r : m_runs) {
        for (const rcwa::AmplitudePoint &a : r.amps.points)
            if (!freqs.contains(a.freqHz)) freqs.push_back(a.freqHz);
        if (!freqs.isEmpty()) break;     // 周波数の列は全点で同じ
    }
    if (freqs.isEmpty()) {
        if (m_stopped) setStatus(I18n::tr("mpl_stopped").arg(m_runs.size()), false);
        else setStatus(I18n::tr(anyOk ? "mpl_old" : "mpl_partial"), true);
        return;
    }
    {
        const QSignalBlocker b(m_freq);
        m_freq->clear();
        for (const double fHz : freqs)
            m_freq->addItem(QStringLiteral("λ = %1 nm")
                                .arg(2.99792458e17 / fHz, 0, 'f', 1), fHz);
    }
    m_result->setVisible(true);
    rebuild();
}

void MetaPhasePanel::rebuild()
{
    if (m_runs.isEmpty() || m_freq->count() == 0) return;
    m_lib = buildMetaPhaseLibrary(m_runs, m_freq->currentData().toDouble(),
                                  m_pol->currentIndex() == 0, m_ctx.theta_deg, m_phi);
    const QString xName = I18n::tr(m_ctx.shape == 2 ? "mpl_l" : "mpl_d");
    m_table->setHorizontalHeaderLabels({ xName, I18n::tr("mpl_t0"), I18n::tr("mpl_phase") });
    m_table->setRowCount(m_lib.points.size());
    MiniSeries ph, tr;
    ph.markers = tr.markers = true;
    tr.color = QColor("#107C10");
    for (int i = 0; i < m_lib.points.size(); ++i) {
        const MetaPhasePoint &p = m_lib.points[i];
        m_table->setItem(i, 0, tabhelp::roItem(QString::number(p.size_nm, 'g', 6)));
        m_table->setItem(i, 1, tabhelp::roItem(
            p.ok ? QString::number(p.t0, 'f', 4) : I18n::tr("mpl_failed")));
        m_table->setItem(i, 2, tabhelp::roItem(
            p.ok ? QString::number(p.phase_deg, 'f', 1) : QStringLiteral("—")));
        if (!p.ok) continue;
        ph.pts.push_back({ p.size_nm, p.phase_deg });
        tr.pts.push_back({ p.size_nm, p.t0 });
    }
    m_phasePlot->setSeries({ ph });
    m_phasePlot->setLabels(xName, I18n::tr("mpl_phase"));
    m_tPlot->setSeries({ tr });
    m_tPlot->setLabels(xName, I18n::tr("mpl_t0"));
    m_csv->setEnabled(m_lib.validCount() > 0);

    const int good = m_lib.validCount();
    m_ctx.valid = good > 0;
    m_ctx.basePath = m_sweeper->basePath();
    m_ctx.freqHz = m_freq->currentData().toDouble();
    m_ctx.te = m_pol->currentIndex() == 0;
    // 出射側 = 最後の層。分散があれば波長ごとに屈折率が違う
    const int last = m_opts.rcwaLayerList.size();
    m_ctx.exitIndex = rcwaLosslessIndex(m_opts, last, m_ctx.freqHz);
    // 入射光の傾き n_i sinθ_i (cosφ, sinφ)。垂直入射なら入射側の屈折率は要らない
    const double deg = 3.14159265358979323846 / 180.0;
    const bool oblique = m_ctx.theta_deg != 0.0;
    auto part = [&](double v) {       // cos 90° などの丸め誤差は 0 とみなす
        return !oblique || std::fabs(v) < 1e-12 ? 0.0 : std::sin(m_ctx.theta_deg * deg) * v;
    };
    const double sx = part(std::cos(m_phi * deg)), sy = part(std::sin(m_phi * deg));
    const double inIndex = rcwaLosslessIndex(m_opts, 1, m_ctx.freqHz);
    m_ctx.phi_deg = m_phi;
    m_ctx.incidentOk = !oblique || inIndex > 0.0;
    m_ctx.incident = inIndex * sx;
    m_ctx.incidentY = inIndex * sy;
    m_ctx.spectrum.clear();
    for (int i = 0; i < m_freq->count(); ++i) {
        const double fHz = m_freq->itemData(i).toDouble();
        const double ni = rcwaLosslessIndex(m_opts, 1, fHz);
        m_ctx.spectrum.push_back({ fHz, oblique && !(ni > 0.0)
                                            ? 0.0 : rcwaLosslessIndex(m_opts, last, fHz),
                                   buildMetaPhaseLibrary(m_runs, fHz, m_ctx.te,
                                                         m_ctx.theta_deg, m_phi),
                                   ni * sx, ni * sy });
    }
    emit libraryChanged(m_lib, m_ctx);
    if (good == 0) {
        setStatus(I18n::tr("mpl_nothing"), true);
        return;
    }
    QStringList s{ I18n::tr("mpl_summary").arg(m_lib.points.size()).arg(good)
                       .arg(m_lib.coverage_deg(), 0, 'f', 1)
                       .arg(m_lib.minT0(), 0, 'f', 3) };
    const bool coarse = m_lib.maxStep_deg() > 120.0;
    if (coarse) s << I18n::tr("mpl_coarse").arg(m_lib.maxStep_deg(), 0, 'f', 0);
    if (m_lib.coverage_deg() < 360.0) s << I18n::tr("mpl_short");
    const bool partial = good < m_lib.points.size();
    if (partial) s << I18n::tr("mpl_partial");
    if (m_stopped) s.prepend(I18n::tr("mpl_stopped").arg(m_runs.size()));
    if (!m_note.isEmpty()) s << m_note;
    setStatus(s.join(QLatin1Char('\n')), coarse || partial || !m_note.isEmpty());
}

void MetaPhasePanel::exportCsv()
{
    const QString p = QFileDialog::getSaveFileName(
        this, I18n::tr("mpl_csv"), QStringLiteral("meta_phase.csv"),
        QStringLiteral("CSV (*.csv)"));
    if (p.isEmpty()) return;
    QFile f(p);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)
        || f.write(m_lib.toCsv().toUtf8()) < 0) {
        setStatus(p + QStringLiteral(": ") + f.errorString(), true);
        return;
    }
    emit sweepLog(QStringLiteral("meta phase library: wrote %1").arg(p));
}
