// SweepRunner.cpp
#include "SweepRunner.h"
#include "../core/PhcScene.h"
#include "../core/Project.h"
#include "../io/OfdIO.h"
#include "../core/MeshAxis.h"
#include "../core/Material.h"

#include <QPointer>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTimer>

#include <algorithm>
#include <cmath>

using namespace ofd;

SweepRunner::SweepRunner(QObject *parent) : QObject(parent)
{
    addSlot();
}

void SweepRunner::addSlot()
{
    const int i = m_slots.size();
    Slot s;
    s.runner = new Runner(this);
    m_slots.push_back(s);
    connect(s.runner, &Runner::logLine, this, &SweepRunner::logLine);
    connect(s.runner, &Runner::finished, this, [this, i](bool ok) { onPointFinished(i, ok); });
}

QVector<double> SweepRunner::plan(const SweepConfig &cfg)
{
    QVector<double> v;
    // 明示指定があればそれが正 (収束テストの不等間隔な倍率列など)。
    // 1 点しか無い列はスイープとして成立しないので空にする。
    if (!cfg.values.isEmpty())
        return cfg.values.size() >= 2 ? cfg.values : v;
    // 1 点は通常実行と同じ。範囲が 0 幅なら全点が同じ値になり意味が無い。
    if (cfg.points < 2 || cfg.from == cfg.to) return v;
    v.reserve(cfg.points);
    for (int i = 0; i < cfg.points; ++i)
        v.push_back(cfg.from + (cfg.to - cfg.from) * i / double(cfg.points - 1));
    return v;
}

// 寸法 1 つを単位セルに当てる。0 = 反映できた
static int applyMetaSize(OpticalOpts &o, double value, int layer)
{
    if (o.metaShape == 2) o.metaCrossL_nm = value;
    else                  o.metaDiameter_nm = value;
    return applyRcwaMetasurface(o, layer);
}

bool SweepRunner::metaValuesOk(const Project &p, const QVector<double> &values,
                               int metaLayer)
{
    for (const double v : values) {
        OpticalOpts o = p.optical();
        if (applyMetaSize(o, v, metaLayer) != 0) return false;
    }
    return !values.isEmpty();
}

void SweepRunner::applyPoint(Project &p, SweepKind kind, double value,
                             int metaLayer)
{
    if (kind == SweepKind::MetaSize) {
        applyMetaSize(p.optical(), value, metaLayer);
        return;
    }
    if (kind == SweepKind::MeshRefine) {
        // 各区間の分割数を倍率で丸める。1 未満にはしない (0 分割は不正な
        // メッシュになり、カーネルが読めない)。倍率が小さいと分割数が
        // 1 で飽和する区間が出るが、それは「これ以上粗くできない」という
        // 事実で、こちらで区間を統合したりはしない (形状が変わるため)。
        for (int a = 0; a < 3; ++a) {
            MeshAxis &m = p.mesh(a);
            for (int i = 0; i < m.divs.size(); ++i)
                m.divs[i] = qMax(1, int(std::lround(m.divs[i] * value)));
        }
        return;
    }
    PlaneWave &pw = p.planewave();
    // スイープは平面波入射の解析。無効のままでは .ofd に planewave 行が
    // 出ず、全点が同じ (平面波なしの) 計算になってしまう。
    pw.enabled = true;
    if (kind == SweepKind::PlaneWaveTheta) pw.theta = value;
    else                                   pw.phi   = value;
}

bool SweepRunner::applySample(Project &p, const QVector<SweepColumn> &columns,
                              const QVector<double> &values)
{
    bool allOk = true, corner = false;
    const int n = qMin(columns.size(), values.size());
    for (int c = 0; c < n; ++c) {
        const SweepColumn &col = columns[c];
        const double v = values[c] * col.scale;
        switch (col.param) {
        case SweepParam::PlaneWaveTheta:
            applyPoint(p, SweepKind::PlaneWaveTheta, v);
            break;
        case SweepParam::PlaneWavePhi:
            applyPoint(p, SweepKind::PlaneWavePhi, v);
            break;
        case SweepParam::PlaneWavePol:
            p.planewave().enabled = true;
            p.planewave().pol = v == 2.0 ? 2 : 1;
            break;
        case SweepParam::MeshRefine:
            applyPoint(p, SweepKind::MeshRefine, v);
            break;
        case SweepParam::MaterialEpsrDelta: {
            // 材料番号は .ofd の material 行の順 (0 = 空気, 1 = PEC は
            // 変えない)。範囲外は黙って無視せず、何もしないことを守る。
            QVector<Material> &mats = p.materials();
            const int i = col.index;
            if (i >= 0 && i < mats.size()) {
                // 比誘電率は 1 未満にしない (真空以下の誘電率は物理的に
                // 扱えず、カーネルが不安定になる)
                mats[i].epsr = qMax(1.0, mats[i].epsr + v);
            }
            break;
        }
        case SweepParam::PhcCornerR:
        case SweepParam::PhcCornerShift:
            (col.param == SweepParam::PhcCornerR ? p.optical().phcFdtdCornerR : p.optical().phcFdtdCornerShift) = v;
            corner = true;
            break;
        case SweepParam::UnitSize:
            if (!resizeUnit(p, col.index, col.axis, v, col.anchor).ok())
                allOk = false;
            break;
        }
    }
    if (corner) {
        const PhcScene s = phcScene(p.optical());
        if (s.error != PhcScene::Error::None) return false;
        applyPhcScene(p, s);
    }
    return allOk;
}

QString SweepRunner::pointDirName(int index)
{
    return QStringLiteral("sweep_%1").arg(index, 3, 10, QLatin1Char('0'));
}

QString SweepRunner::pointLabel(SweepKind kind, double value)
{
    if (kind == SweepKind::MetaSize)
        return QStringLiteral("%1 nm").arg(value, 0, 'g', 6);
    if (kind == SweepKind::MeshRefine)
        return QStringLiteral("×%1").arg(value, 0, 'f', 3);
    return QStringLiteral("%1 = %2°")
        .arg(kind == SweepKind::PlaneWaveTheta ? QStringLiteral("θ")
                                               : QStringLiteral("φ"))
        .arg(value, 0, 'g', 6);
}

bool SweepRunner::refDbNear(const QVector<FeedSweep> &feeds, double freqHz,
                            double *refDb)
{
    const FeedSweepPoint *best = nullptr;
    double bestDf = 0.0;
    for (const FeedSweep &f : feeds) {
        for (const FeedSweepPoint &pt : f.points) {
            const double df = std::fabs(pt.freqHz - freqHz);
            if (!best || df < bestDf) { best = &pt; bestDf = df; }
        }
    }
    if (!best) return false;
    if (refDb) *refDb = best->refDb;
    return true;
}

SweepResult SweepRunner::collect(const QString &dir, Kernel kernel,
                                 SweepKind kind, double value, bool ok)
{
    SweepResult r;
    r.value = value;
    r.label = pointLabel(kind, value);
    r.dir = dir;
    r.ok = ok;
    if (!ok) return r;

    const QDir d(dir);
    const QString logName =
        kernel == Kernel::RCWA ? QStringLiteral("orcwa.log") :
        kernel == Kernel::BPM  ? QStringLiteral("obpm.log")
                               : QStringLiteral("ofd.log");
    r.feeds = KernelResultReader::readFeedSweeps(d.filePath(logName));
    r.patterns = KernelResultReader::readFar1d(d.filePath(
        QStringLiteral("far1d.log")));

    // 代表値 = 全パターンを通じた E-abs の最大 [dB]
    for (const FarPattern &fp : r.patterns) {
        for (const double v : fp.eAbsDb) {
            if (!std::isfinite(v)) continue;
            if (!r.hasPeak || v > r.peakEAbs_dB) {
                r.peakEAbs_dB = v;
                r.hasPeak = true;
            }
        }
    }
    return r;
}

QString SweepRunner::toCsv(const QVector<SweepResult> &results)
{
    // 代表値が無い点も行として残す (「走ったが遠方界が無い」ことが分かる)
    // 列名は「振った値」— 角度とは限らない (収束テストは倍率)
    QString s = QStringLiteral("value,label,status,peak_eabs_db,dir\n");
    for (const SweepResult &r : results) {
        s += QStringLiteral("%1,%2,%3,%4,%5\n")
                 .arg(r.value, 0, 'g', 10)
                 .arg(r.label,
                      r.ok ? QStringLiteral("ok") : QStringLiteral("failed"),
                      r.hasPeak ? QString::number(r.peakEAbs_dB, 'g', 10)
                                : QString(),
                      QFileInfo(r.dir).fileName());
    }
    return s;
}

bool SweepRunner::start(const Project &base, const SweepConfig &cfg)
{
    m_busyDir.clear();
    if (m_running) return false;
    m_cfg = cfg;
    // モンテカルロ (samples) が指定されていれば点数はその行数
    if (!cfg.samples.isEmpty()) {
        m_values.clear();
        for (int i = 0; i < cfg.samples.size(); ++i) m_values.push_back(i);
    } else {
        m_values = plan(cfg);
    }
    if (m_values.isEmpty()) {
        emit logLine(QStringLiteral(
            "sweep: need at least 2 points over a non-zero range"));
        return false;
    }

    // 途中の点で反映に失敗すると、元の寸法のまま解いた結果が別の寸法として
    // 並んでしまう。始める前に全点を確かめる。
    if (cfg.samples.isEmpty() && cfg.kind == SweepKind::MetaSize
        && !metaValuesOk(base, m_values, cfg.metaLayer)) {
        emit logLine(QStringLiteral("sweep: the metasurface size or the target "
                                    "layer is out of range"));
        return false;
    }

    // 親ディレクトリ。指定が無ければ通常実行と同じ場所の下に sweep/ を掘る。
    QString root = cfg.baseDir;
    if (root.isEmpty()) {
        const QString wd = Runner::resolveWorkingDir(&base, cfg.run);
        if (wd.isEmpty()) {
            emit logLine(QStringLiteral("sweep: no working directory"));
            return false;
        }
        root = QDir(wd).filePath(QStringLiteral("sweep"));
    }
    root = QDir(root).absolutePath();
    if (!QDir().mkpath(root)) {
        emit logLine(QStringLiteral("sweep: cannot create %1").arg(root));
        return false;
    }

    if (!m_dirLock.acquire(root)) {
        m_busyDir = m_dirLock.busyDir();
        emit logLine(QStringLiteral(
            "sweep: another calculation is using %1 — not started").arg(root));
        return false;
    }

    // 走らせる元を 1 度だけ書き出す。各点はこれを読み直してから 1 値だけ
    // 差し替える (前の点の変更が積み上がらない)。base 自身は変更しない
    // ので const 参照のまま OfdIO へ渡す。
    const QString baseName = base.filePath().isEmpty()
        ? QStringLiteral("project")
        : QFileInfo(base.filePath()).completeBaseName();
    const QString baseDir = QDir(root).filePath(QStringLiteral("base"));
    QDir().mkpath(baseDir);
    const QString basePath = QDir(baseDir).filePath(baseName + ".ofd");
    QString err;
    if (!OfdIO::save(basePath, base, &err)) {
        emit logLine(QStringLiteral("sweep: cannot write %1: %2")
                         .arg(basePath, err));
        m_dirLock.release();
        return false;
    }
    OfdxIO::save(QDir(baseDir).filePath(baseName + ".ofdx"), base, nullptr);

    m_cfg.baseDir = root;
    m_basePath = basePath;
    m_results.clear();
    m_results.reserve(m_values.size());
    m_resultIndex.clear();
    m_next = 0;
    m_cfg.parallel = qBound(1, cfg.parallel, int(m_values.size()));
    while (m_slots.size() < m_cfg.parallel) addSlot();
    for (Slot &q : m_slots) q.index = -1;
    m_allOk = true;
    m_running = true;
    ++m_serial;
    delete m_work;
    m_work = new Project(this);
    // samples のときの m_values は行の番号なので、角度として書かない
    if (!cfg.samples.isEmpty())
        emit logLine(QStringLiteral("sweep: %1 points, under %2")
                         .arg(m_values.size()).arg(root));
    else
        emit logLine(QStringLiteral("sweep: %1 points, %2 → %3, under %4")
                         .arg(m_values.size())
                         .arg(pointLabel(m_cfg.kind, m_values.first()),
                              pointLabel(m_cfg.kind, m_values.last()), root));
    fillSlots();
    return true;
}

void SweepRunner::finish(bool ok)
{
    // 受け手が結果を読み終えるまで占有を続ける。受け手が次の計算を始めていれば残す
    const QPointer<SweepRunner> self(this);
    emit finished(ok);
    if (self && !isRunning()) m_dirLock.release();
}

void SweepRunner::fillSlots()
{
    // 起動に失敗した点は launch() の中で終わり、ここへ再び入ることがある
    for (int i = 0; i < m_cfg.parallel && i < m_slots.size(); ++i)
        if (m_running && m_slots[i].index < 0 && m_next < m_values.size()) launch(i);
}

void SweepRunner::launch(int slot)
{
    const int index = m_next++;
    m_slots[slot].index = index;
    const double value = m_values[index];
    const QString label = m_cfg.samples.isEmpty()
        ? pointLabel(m_cfg.kind, value)
        : QStringLiteral("#%1").arg(index + 1);
    emit pointStarted(index, m_values.size(), label);
    if (!m_running) return;    // 受け手が中止した

    // 元を読み直してから 1 値だけ差し替える
    QString err;
    // start() が書いた名前で読む (base/ に別名の古い .ofd が残っていても拾わない)
    if (!m_work->load(m_basePath, &err)) {
        emit logLine(QStringLiteral("sweep: cannot reload the base: %1")
                         .arg(err));
        m_allOk = false;
        m_running = false;
        stopRunners();
        finish(false);
        return;
    }
    if (m_cfg.prepare) m_cfg.prepare(*m_work);
    if (!m_cfg.samples.isEmpty()) {
        if (!applySample(*m_work, m_cfg.columns,
                         m_cfg.samples[qBound(0, int(value),
                                              m_cfg.samples.size() - 1)])) {
            emit logLine(QStringLiteral("sweep: point %1 asks for a size that "
                                        "cannot be built — skipped").arg(index + 1));
            m_slots[slot].dir = QDir(m_cfg.baseDir).filePath(pointDirName(index));
            failPoint(slot);
            return;
        }
    } else
        applyPoint(*m_work, m_cfg.kind, value, m_cfg.metaLayer);

    RunConfig rc = m_cfg.run;
    rc.workingDir = QDir(m_cfg.baseDir).filePath(pointDirName(index));
    m_slots[slot].dir = rc.workingDir;
    QDir().mkpath(rc.workingDir);
    // 前回の掃引の結果を今回のものとして読まないよう先に消す (複素振幅を
    // 書かない古い orcwa に替えたときに残る)
    if (m_cfg.kind == SweepKind::MetaSize)
        for (const char *n : { "rcwa_amplitudes.csv", "rcwa_orders.csv" })
            QFile::remove(QDir(rc.workingDir).filePath(QLatin1String(n)));
    m_slots[slot].runner->start(m_work, rc);
}

void SweepRunner::failPoint(int slot)
{
    // その場で終わらせると、作れない点が続いたときに launch() が点の数だけ
    // 入れ子になる。いったん戻り、その間に中止・再開されていれば何もしない。
    const int serial = m_serial;
    QTimer::singleShot(0, this, [this, slot, serial] {
        if (serial == m_serial) onPointFinished(slot, false);
    });
}

void SweepRunner::onPointFinished(int slot, bool ok)
{
    if (!m_running) return;   // stop() 後の取りこぼしを無視する
    const int index = m_slots[slot].index;
    if (index < 0) return;
    if (!ok) m_allOk = false;

    const SweepResult r = collect(m_slots[slot].dir, m_cfg.run.kernel,
                                  m_cfg.kind, m_values[index], ok);
    m_slots[slot].index = -1;
    const int at = int(std::lower_bound(m_resultIndex.begin(), m_resultIndex.end(), index)
                       - m_resultIndex.begin());
    m_resultIndex.insert(at, index);
    m_results.insert(at, r);
    emit pointFinished(index, r);
    if (!m_running) return;   // 受け手が中止した
    if (m_results.size() == m_values.size()) {
        m_running = false;
        finish(m_allOk);
        return;
    }
    fillSlots();
}

void SweepRunner::stopRunners()
{
    // まず全部へ終了を頼み、それから待つ (1 つずつ待つと本数だけ長くなる)
    for (Slot &q : m_slots) q.runner->requestStop();
    QElapsedTimer t;
    t.start();
    for (Slot &q : m_slots) q.runner->stop(qMax(0, 2000 - int(t.elapsed())));
}

void SweepRunner::stop()
{
    if (!m_running) return;
    m_running = false;
    m_allOk = false;
    stopRunners();
    int n = 0;
    while (n < m_resultIndex.size() && m_resultIndex[n] == n) ++n;
    m_results.resize(n);
    m_resultIndex.resize(n);
    finish(false);
}
