// H5ViewerSeries.cpp — H5アニメタブのうち、3 次元の時系列の見せ方。
//
//   - 成分 (大きさ / x / y / z) と周波数の選択
//   - 全コマ共通の目盛 (コマごとに正規化すると、減っていく場が減って見えない)
//   - BPM のコマ (時刻ではなく z 位置ごとの断面) を 3D の正しい位置へ置く
//   - クリックした点の時刻歴
#include "H5ViewerTab.h"
#include "../I18n.h"
#include "../io/NodeImage.h"
#include "../widgets/MiniPlot.h"

#include <QCheckBox>
#include <QComboBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <limits>

using namespace ofd;

namespace {

// これより節点の多い格子では、共通の目盛を自動では調べない
// (1 コマの展開に時間がかかり、画面が引っかかるため)
constexpr double kScanNodes = 4.0e6;

const bool kRegistered = [] {
    I18n::reg("h5_common", "全コマ共通", "Same for all frames");
    I18n::reg("h5_common_tip",
              "色の範囲を全コマ (時間範囲で絞っていればその範囲) の最小・最大に"
              "そろえます。外すとコマごとに合わせるので、弱いコマも強いコマも"
              "同じ明るさになります。",
              "Uses the minimum and maximum over all frames (or the limited "
              "time range) as the colour range. When off, every frame is "
              "scaled on its own, so weak and strong frames look equally "
              "bright.");
    I18n::reg("h5_scale_busy", "▸ 全コマ共通の目盛を調べています (%1 / %2)。",
              "▸ Finding the common scale (%1 / %2).");
    I18n::reg("h5_scale_common",
              "▸ 色の範囲は %1 コマで共通です。同じ色は同じ強さを表します。",
              "▸ One colour range for %1 frames: the same colour means the "
              "same strength.");
    I18n::reg("h5_scale_now", "いまのコマの最大は、その範囲の %1 % です。",
              " This frame peaks at %1 % of it.");
    I18n::reg("h5_scale_each",
              "▸ 色の範囲はコマごとに違います。コマどうしの強さは比べられません。",
              "▸ The colour range differs per frame; strengths cannot be "
              "compared between frames.");
    I18n::reg("h5_scale_big",
              "▸ 格子が大きいので、共通の目盛は自動では調べていません。"
              "「全コマ共通」を入れると調べます。",
              "▸ Large grid: the common scale is not computed automatically. "
              "Tick the all-frames scale to compute it.");
    I18n::reg("h5_aspect", "実寸の縦横比", "True aspect ratio");
    I18n::reg("h5_aspect_tip",
              "断面を実際の寸法の比で描きます。細長くて見づらいときは外すと"
              "枠いっぱいに広げます。",
              "Draws the slice with its real proportions. Untick to fill the "
              "frame when the slice is very long and thin.");
    I18n::reg("h5_part", "成分", "Component");
    I18n::reg("h5_part_mag", "大きさ |%1|", "Magnitude |%1|");
    I18n::reg("h5_part_tip",
              "x / y / z を選ぶと符号つきの瞬時値を表示します (負 = 青、"
              "正 = 赤)。",
              "x / y / z show the signed instantaneous value (negative = "
              "blue, positive = red).");
    I18n::reg("h5_part_tip_amp",
              "x / y / z を選ぶと、その成分の複素振幅の大きさを表示します。",
              "x / y / z show the magnitude of that component's complex "
              "amplitude.");
    I18n::reg("h5_freq", "周波数", "Frequency");
    I18n::reg("h5_not_time",
              "  ※ このファイルのコマは時刻ごとの場ではなく、周波数領域の場を"
              "計算している途中経過です (最後のコマが結果)。",
              "  Note: the frames of this file are not fields at successive "
              "times but the frequency-domain field while it accumulates (the "
              "last frame is the result).");
    I18n::reg("h5_stack_label", "H5アニメ %1  z = %2 m",
              "H5 animation %1  z = %2 m");
    I18n::reg("h5_pick_hint",
              "▸ 場の上をクリックすると点を選べます。",
              "▸ Click the field to pick a point.");
    I18n::reg("h5_pick_at", "▸ 選んだ点: x = %1 m, y = %2 m, z = %3 m",
              "▸ Picked point: x = %1 m, y = %2 m, z = %3 m");
    I18n::reg("h5_pick_node", "▸ 選んだ点: 節点 (%1, %2, %3)",
              "▸ Picked point: node (%1, %2, %3)");
    I18n::reg("h5_pick_btn", "選んだ点の時刻歴", "Time history at the point");
    I18n::reg("h5_pick_peak",
              " · |%1| の最大 %2 (t = %3 s) · %4 コマ",
              " · max |%1| %2 (t = %3 s) · %4 frames");
    I18n::reg("h5_pick_fail", "▸ 時刻歴を読めませんでした: %1",
              "▸ Could not read the time history: %1");
    I18n::reg("h5_pick_x", "時刻 [s]", "time [s]");
    return true;
}();

} // namespace

// ── 成分・周波数 ───────────────────────────────────────────────────────────
void H5ViewerTab::setupSeriesUi(QVBoxLayout *layout, QWidget *parent)
{
    Q_UNUSED(kRegistered);
    auto *row = new QHBoxLayout();
    row->addWidget(new QLabel(I18n::tr("h5_part"), parent));
    m_partBox = new QComboBox(parent);
    m_partBox->setObjectName("h5Part");
    m_partBox->setEnabled(false);
    row->addWidget(m_partBox);
    m_freqLabel = new QLabel(I18n::tr("h5_freq"), parent);
    m_freqBox = new QComboBox(parent);
    m_freqBox->setObjectName("h5Freq");
    m_freqLabel->setVisible(false);
    m_freqBox->setVisible(false);
    row->addWidget(m_freqLabel);
    row->addWidget(m_freqBox);
    row->addStretch(1);
    layout->addLayout(row);

    m_scanTimer = new QTimer(this);
    m_scanTimer->setInterval(0);
    connect(m_scanTimer, &QTimer::timeout, this, &H5ViewerTab::scanStep);
    connect(m_partBox, &QComboBox::currentIndexChanged, this,
            [this](int) { selectPart(); });
    connect(m_freqBox, &QComboBox::currentIndexChanged, this,
            [this](int) { selectPart(); });
    connect(m_commonScale, &QCheckBox::toggled, this, [this](bool) {
        restartScan();
        updateSliceControls();              // 3D の注記
        if (m_nframes > 0) loadCurrentFrame();
    });
    connect(m_aspectChk, &QCheckBox::toggled, this, [this](bool on) {
        m_canvas->setTrueAspect(on);
        for (FieldCanvas *c : m_multiCanvas) c->setTrueAspect(on);
    });
}

int H5ViewerTab::part() const
{
    return m_seriesMode ? m_partBox->currentIndex() - 1 : -1;
}

int H5ViewerTab::freqIndex() const
{
    return std::max(0, m_freqBox->currentIndex());
}

QString H5ViewerTab::compLabel() const
{
    if (!m_seriesMode) return m_dataset.section(QLatin1Char('/'), -1);
    if (part() < 0) return QStringLiteral("|%1|").arg(m_seriesComp);
    const QString c = m_seriesComp + QLatin1Char("xyz"[part()]);
    return m_seriesInfo.instantaneous ? c : QStringLiteral("|%1|").arg(c);
}

bool H5ViewerTab::signedNow() const
{
    if (m_seriesMode) return part() >= 0 && m_seriesInfo.instantaneous;
    // BPM の複素電界の実部・虚部
    return !m_stackZ.isEmpty() && (m_dataset.endsWith(QLatin1String("_r"))
                                   || m_dataset.endsWith(QLatin1String("_i")));
}

void H5ViewerTab::updatePartChoices()
{
    {
        const QSignalBlocker b1(m_partBox), b2(m_freqBox);
        const int keep = std::max(0, m_partBox->currentIndex());
        m_partBox->clear();
        m_freqBox->clear();
        if (m_seriesMode) {
            m_partBox->addItem(I18n::tr("h5_part_mag").arg(m_seriesComp));
            for (const char *c : { "x", "y", "z" })
                m_partBox->addItem(m_seriesComp + QLatin1String(c));
            m_partBox->setCurrentIndex(std::min(keep, 3));
            m_partBox->setToolTip(I18n::tr(m_seriesInfo.instantaneous
                                               ? "h5_part_tip"
                                               : "h5_part_tip_amp"));
            QVector<double> f;
            QVector<qlonglong> dims;
            if (m_seriesInfo.freqs > 1)
                H5Reader::readAll(m_filePath, QStringLiteral("/metadata/Freq2"),
                                  f, dims);
            for (int i = 0; i < m_seriesInfo.freqs; ++i)
                m_freqBox->addItem(i < f.size()
                    ? QStringLiteral("%1 GHz").arg(
                          QString::number(f[i] * 1e-9, 'g', 6))
                    : QStringLiteral("#%1").arg(i + 1));
        }
    }
    m_partBox->setEnabled(m_seriesMode);
    const bool many = m_seriesMode && m_seriesInfo.freqs > 1;
    m_freqLabel->setVisible(many);
    m_freqBox->setVisible(many);
    applyColormap();
}

void H5ViewerTab::selectPart()
{
    applyColormap();
    restartScan();
    if (m_nframes > 0) loadCurrentFrame();
}

void H5ViewerTab::applyColormap()
{
    const int c = m_cmapFor[signedNow() ? 1 : 0];
    if (m_cmap->currentIndex() != c) {
        const QSignalBlocker b(m_cmap);
        m_cmap->setCurrentIndex(c);
    }
    m_canvas->setColormap(c);
    for (FieldCanvas *cv : m_multiCanvas) cv->setColormap(c);
    m_bar->setColormap(c);
}

void H5ViewerTab::symmetrize(double *lo, double *hi) const
{
    if (!signedNow()) return;
    const double m = std::max(std::fabs(*lo), std::fabs(*hi));
    *lo = -m;
    *hi = m;
}

bool H5ViewerTab::readSeries(int frame, int axis, QVector<double> &d,
                             int &rows, int &cols, QString *label,
                             QString *err, bool magnitude) const
{
    return H5Reader::readOfdSeriesFrame(m_filePath, m_seriesComp, frame, axis,
                                        m_secPos[axis], d, rows, cols, label,
                                        err, magnitude ? -1 : part(),
                                        freqIndex());
}

void H5ViewerTab::applyNodes()
{
    static const QString kName[3] = { QStringLiteral("X"), QStringLiteral("Y"),
                                      QStringLiteral("Z") };
    const auto give = [this](FieldCanvas *c, int axis) {
        if (!m_seriesMode) {            // BPM のコマは面内の座標を持つ
            c->setNodes(m_stackU, m_stackV, kName[0], kName[1]);
            return;
        }
        int u = 0, v = 1;
        H5Reader::seriesSliceAxes(axis, &u, &v);
        c->setNodes(m_coord[u], m_coord[v], kName[u], kName[v]);
    };
    give(m_canvas, sliceAxis());
    for (int p = 0; p < 3; ++p) give(m_multiCanvas[p], 2 - p);  // XY / XZ / YZ
    m_aspectChk->setEnabled(m_seriesMode
        ? !m_coord[0].isEmpty() && !m_coord[1].isEmpty() && !m_coord[2].isEmpty()
        : !m_stackU.isEmpty());
}

// ── BPM のコマ ─────────────────────────────────────────────────────────────
// /field/frames* {nframes, Ny, Nx} は時刻ではなく伝搬方向 z の断面の列。
// 各コマの位置は /field/frames_z、面内は /metadata/Xc, Yc (セルの中心)
void H5ViewerTab::loadStack()
{
    m_stackZ.clear();
    m_stackU.clear();
    m_stackV.clear();
    if (m_dataset != QLatin1String("/field/frames")
        && m_dataset != QLatin1String("/field/frames_r")
        && m_dataset != QLatin1String("/field/frames_i"))
        return;
    QVector<qlonglong> shape;
    for (const H5DatasetInfo &ds : m_dsets)
        if (ds.path == m_dataset) shape = ds.dims;
    QVector<double> z, x, y;
    QVector<qlonglong> d;
    if (shape.size() == 3
        && H5Reader::readAll(m_filePath, QStringLiteral("/field/frames_z"), z, d)
        && H5Reader::readAll(m_filePath, QStringLiteral("/metadata/Xc"), x, d)
        && H5Reader::readAll(m_filePath, QStringLiteral("/metadata/Yc"), y, d)
        && z.size() == shape[0] && y.size() == shape[1] && x.size() == shape[2]
        && nodeAxisValid(x) && nodeAxisValid(y)) {
        m_stackZ = z;
        m_stackU = x;
        m_stackV = y;
    }
}

QVector<double> H5ViewerTab::stackUp(const QVector<double> &d, int rows,
                                     int cols) const
{
    // ファイルの行 0 は y の − 側
    if (m_stackU.isEmpty() || cols != m_stackU.size() || rows != m_stackV.size()
        || d.size() != qsizetype(rows) * cols)
        return d;
    QVector<double> up(d.size());
    for (int r = 0; r < rows; ++r)
        std::copy_n(d.constBegin() + qsizetype(rows - 1 - r) * cols, cols,
                    up.begin() + qsizetype(r) * cols);
    return up;
}

bool H5ViewerTab::buildStackSlice(H5SliceForScene *out) const
{
    if (m_stackZ.isEmpty() || m_frame < 0 || m_frame >= m_stackZ.size()
        || m_data.isEmpty() || m_cols != m_stackU.size()
        || m_rows != m_stackV.size())
        return false;
    out->cells = stackUp(m_data, m_rows, m_cols);
    out->rows = m_rows;
    out->cols = m_cols;
    out->axis = 2;
    out->pos_m = m_stackZ[m_frame];
    out->u0 = m_stackU.first();
    out->u1 = m_stackU.last();
    out->v0 = m_stackV.first();
    out->v1 = m_stackV.last();
    out->uNodes = m_stackU;
    out->vNodes = m_stackV;
    out->signedValues = signedNow();
    out->scaleMax = sceneScaleMax();
    out->frame = m_frame;
    out->frameCount = m_nframes;
    out->playing = m_timer && m_timer->isActive();
    out->label = I18n::tr("h5_stack_label")
                     .arg(compLabel(), QString::number(out->pos_m, 'g', 4));
    return true;
}

QString H5ViewerTab::frameCaption(int f) const
{
    if (f >= 0 && f < m_stackZ.size() && !m_seriesMode)
        return QStringLiteral("  z = %1 m")
            .arg(QString::number(m_stackZ[f], 'g', 4));
    if (m_seriesMode && f >= 0 && f < m_frameTimes.size())
        return QStringLiteral("  t = %1 %2")
            .arg(QString::number(m_frameTimes[f] / timeUnitToSeconds(), 'g', 4),
                 m_timeUnit->text());
    return QString();
}

// ── 全コマ共通の目盛 ───────────────────────────────────────────────────────
// 1 コマごとに断面ぜんぶの最小・最大を控えるので、断面を動かしても調べ
// 直さない。画面を止めないよう、イベントループの合間に 1 コマずつ進める
void H5ViewerTab::restartScan()
{
    if (!m_scanTimer) return;
    m_scanTimer->stop();
    m_scan.clear();
    if (m_autoScale->isChecked() && m_commonScale->isChecked()
        && m_nframes > 1) {
        const double nodes = m_seriesMode
            ? double(m_seriesInfo.nx1) * m_seriesInfo.ny1 * m_seriesInfo.nz1
            : 0.0;
        // 利用者が自分で入れたとき (sender) は大きくても調べる
        if (nodes <= kScanNodes || sender() == m_commonScale) {
            m_scanTimer->start();
        } else {
            const QSignalBlocker b(m_commonScale);
            m_commonScale->setChecked(false);
            updateScaleNote();
            m_scaleNote->setText(I18n::tr("h5_scale_big"));
            return;
        }
    }
    updateScaleNote();
}

void H5ViewerTab::scanStep()
{
    // 見えていない間は止める (3D に重ねているあいだは続ける)
    if (!isVisible() && !m_sceneChk->isChecked()) {
        m_scanTimer->stop();
        return;
    }
    const int f = int(m_scan.size());
    if (f >= m_nframes) { m_scanTimer->stop(); return; }
    FrameRange r;
    bool ok = false;
    if (m_seriesMode) {
        ok = H5Reader::ofdFramePlaneRange(m_filePath, m_seriesComp, f, part(),
                                          freqIndex(), r.lo, r.hi);
    } else {
        QVector<double> d;
        int rows = 0, cols = 0;
        ok = H5Reader::readFrame(m_filePath, m_dataset, f, d, rows, cols);
        double lo = std::numeric_limits<double>::infinity(), hi = -lo;
        for (const double v : d)
            if (std::isfinite(v)) { lo = std::min(lo, v); hi = std::max(hi, v); }
        r.lo[2] = { lo };
        r.hi[2] = { hi };
    }
    if (!ok) {                    // 読めないコマがあれば共通の目盛は作らない
        m_scanTimer->stop();
        m_scan.clear();
        m_scaleNote->setText(I18n::tr("h5_scale_each"));
        return;
    }
    m_scan.push_back(r);
    if (m_scan.size() == m_nframes) {
        m_scanTimer->stop();
        loadCurrentFrame();       // そろった目盛で描き直す
    }
    updateScaleNote();
}

bool H5ViewerTab::commonRange(double *lo, double *hi, int only) const
{
    if (!m_autoScale->isChecked() || !m_commonScale->isChecked()
        || m_nframes <= 1 || m_scan.size() != m_nframes)
        return false;
    double l = std::numeric_limits<double>::infinity(), h = -l;
    const int last = (m_playLast < 0) ? m_nframes - 1 : m_playLast;
    for (int f = std::max(0, m_playFirst); f <= last && f < m_nframes; ++f) {
        if (only >= 0 && f != only) continue;
        const FrameRange &r = m_scan[f];
        for (int a = 0; a < 3; ++a) {
            if (m_seriesMode && !multiActive() && a != sliceAxis()) continue;
            const int n = int(r.lo[a].size());
            if (n == 0) continue;
            const int i = !m_seriesMode ? 0
                        : (m_secPos[a] < 0) ? (n - 1) / 2
                                            : std::min(m_secPos[a], n - 1);
            l = std::min(l, r.lo[a][i]);
            h = std::max(h, r.hi[a][i]);
        }
    }
    if (!(l <= h)) return false;
    *lo = l;
    *hi = h;
    symmetrize(lo, hi);
    return true;
}

double H5ViewerTab::sceneScaleMax() const
{
    double lo = 0.0, hi = 0.0;
    if (m_autoScale->isChecked()) {
        if (!commonRange(&lo, &hi)) return 0.0;
        return std::max(std::fabs(lo), std::fabs(hi));
    }
    bool okLo = false, okHi = false;
    lo = m_scaleMin->text().trimmed().toDouble(&okLo);
    hi = m_scaleMax->text().trimmed().toDouble(&okHi);
    if (signedNow() && okLo && okHi)
        return std::max(std::fabs(lo), std::fabs(hi));
    return (okHi && hi > 0.0) ? hi : 0.0;
}

void H5ViewerTab::updateScaleNote()
{
    m_scaleNote->setVisible(m_nframes > 1 && m_autoScale->isChecked());
    double lo = 0.0, hi = 0.0;
    if (!m_commonScale->isChecked()) {
        m_scaleNote->setText(I18n::tr("h5_scale_each"));
    } else if (commonRange(&lo, &hi)) {
        const int last = (m_playLast < 0) ? m_nframes - 1 : m_playLast;
        QString note = I18n::tr("h5_scale_common")
                           .arg(last - std::max(0, m_playFirst) + 1);
        // 減衰しきったコマは一色になるので、強さを数字でも添える
        double flo = 0.0, fhi = 0.0;
        const double all = std::max(std::fabs(lo), std::fabs(hi));
        if (all > 0.0 && commonRange(&flo, &fhi, m_frame))
            note += I18n::tr("h5_scale_now").arg(QString::number(
                100.0 * std::max(std::fabs(flo), std::fabs(fhi)) / all, 'g', 3));
        m_scaleNote->setText(note);
    } else {
        m_scaleNote->setText(I18n::tr("h5_scale_busy")
                                 .arg(m_scan.size()).arg(m_nframes));
    }
}

void H5ViewerTab::showEvent(QShowEvent *e)
{
    QScrollArea::showEvent(e);
    if (m_autoScale->isChecked() && m_commonScale->isChecked() && m_nframes > 1
        && m_scan.size() < m_nframes)
        m_scanTimer->start();       // 隠れている間に止めた続き
}

// ── 点の時刻歴 ─────────────────────────────────────────────────────────────
void H5ViewerTab::setupPickUi(QVBoxLayout *layout, QWidget *parent)
{
    auto *row = new QHBoxLayout();
    m_pickBtn = new QPushButton(I18n::tr("h5_pick_btn"), parent);
    m_pickBtn->setObjectName("h5PickHistory");
    m_pickNote = new QLabel(parent);
    m_pickNote->setObjectName("h5PickNote");
    m_pickNote->setWordWrap(true);
    m_pickNote->setStyleSheet("font-size:11px; color:palette(mid);");
    row->addWidget(m_pickBtn);
    row->addWidget(m_pickNote, 1);
    layout->addLayout(row);
    m_pickPlot = new MiniPlot(parent);
    m_pickPlot->setMinimumHeight(170);
    layout->addWidget(m_pickPlot);
    connect(m_pickBtn, &QPushButton::clicked, this,
            &H5ViewerTab::showNodeHistory);
    connect(m_canvas, &FieldCanvas::nodePicked, this,
            [this](int r, int c) { pickNode(sliceAxis(), r, c); });
    for (int p = 0; p < 3; ++p)
        connect(m_multiCanvas[p], &FieldCanvas::nodePicked, this,
                [this, p](int r, int c) { pickNode(2 - p, r, c); });
    clearPick();
}

void H5ViewerTab::clearPick()
{
    if (!m_pickBtn) return;
    m_pick[0] = m_pick[1] = m_pick[2] = -1;
    m_pickBtn->setEnabled(false);
    m_pickPlot->setVisible(false);
    // 時刻歴が描けるのは瞬時値を時刻ごとに持つファイルだけ
    const bool can = m_seriesMode && m_seriesInfo.instantaneous
                     && m_nframes > 1;
    m_pickBtn->setVisible(can);
    m_pickNote->setVisible(can);
    m_pickNote->setText(I18n::tr("h5_pick_hint"));
    m_canvas->setMark(-1, -1);
    for (FieldCanvas *c : m_multiCanvas) c->setMark(-1, -1);
}

void H5ViewerTab::pickNode(int axis, int row, int col)
{
    if (!m_seriesMode || !m_seriesInfo.instantaneous || m_nframes <= 1) return;
    const int n[3] = { m_seriesInfo.nx1, m_seriesInfo.ny1, m_seriesInfo.nz1 };
    int u = 0, v = 1;
    H5Reader::seriesSliceAxes(axis, &u, &v);
    m_pick[axis] = (m_secPos[axis] < 0) ? (n[axis] - 1) / 2 : m_secPos[axis];
    m_pick[u] = qBound(0, col, n[u] - 1);
    m_pick[v] = qBound(0, n[v] - 1 - row, n[v] - 1);     // 行 0 = + 側
    m_pickBtn->setEnabled(true);
    m_pickPlot->setVisible(false);                       // 前の点の図を残さない
    m_canvas->setMark(-1, -1);
    for (FieldCanvas *c : m_multiCanvas) c->setMark(-1, -1);
    (multiActive() ? m_multiCanvas[2 - axis] : m_canvas)->setMark(row, col);
    const bool pos = !m_coord[0].isEmpty() && !m_coord[1].isEmpty()
                     && !m_coord[2].isEmpty();
    QString s = I18n::tr(pos ? "h5_pick_at" : "h5_pick_node");
    for (int a = 0; a < 3; ++a)
        s = s.arg(pos ? QString::number(m_coord[a][m_pick[a]], 'g', 4)
                      : QString::number(m_pick[a]));
    m_pickNote->setText(s);
}

void H5ViewerTab::showNodeHistory()
{
    if (m_pick[0] < 0) return;
    QVector<double> v[3];
    QString err;
    QGuiApplication::setOverrideCursor(Qt::WaitCursor);
    const bool ok = H5Reader::readOfdNodeSeries(m_filePath, m_seriesComp,
                                                m_pick, v, &err)
                    && v[0].size() == m_frameTimes.size();
    QGuiApplication::restoreOverrideCursor();
    if (!ok) {
        m_pickPlot->setVisible(false);
        m_pickNote->setText(I18n::tr("h5_pick_fail").arg(err));
        return;
    }
    static const char *const kColor[3] = { "#dc2626", "#16a34a", "#0078D4" };
    QVector<MiniSeries> all;
    int best = 0;
    double peak = -1.0;
    for (int c = 0; c < 3; ++c) {
        MiniSeries s;
        for (qsizetype i = 0; i < v[c].size(); ++i)
            s.pts.push_back(QPointF(m_frameTimes[i], v[c][i]));
        s.color = QColor(QLatin1String(kColor[c]));
        s.label = m_seriesComp + QLatin1Char("xyz"[c]);
        all.push_back(s);
    }
    for (qsizetype i = 0; i < v[0].size(); ++i) {
        const double m = std::sqrt(v[0][i] * v[0][i] + v[1][i] * v[1][i]
                                   + v[2][i] * v[2][i]);
        if (m > peak) { peak = m; best = int(i); }
    }
    m_pickPlot->setSeries(all);
    m_pickPlot->setLabels(I18n::tr("h5_pick_x"), m_seriesComp);
    m_pickPlot->clearYRange();
    m_pickPlot->setVisible(true);
    const QString base = m_pickNote->text().section(QStringLiteral(" · "), 0, 0);
    m_pickNote->setText(base + I18n::tr("h5_pick_peak")
        .arg(m_seriesComp, QString::number(peak, 'g', 4),
             QString::number(m_frameTimes[best], 'g', 4))
        .arg(v[0].size()));
}
