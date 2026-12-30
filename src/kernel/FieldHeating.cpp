// FieldHeating.cpp — ofd の結果から、発熱・SAR・温度上昇の分布を求める
#include "FieldHeating.h"

#include "../core/GeometryInside.h"
#include "../io/H5Reader.h"

#include <QFileInfo>

#include <algorithm>
#include <cmath>

namespace ofd {

using namespace em;

namespace {

const double kEta0 = 2.99792458e8 * 4e-7 * 3.14159265358979323846;

QVector<double> readList(const QString &file, const char *dset)
{
    QVector<double> v;
    QVector<qlonglong> dims;
    H5Reader::readAll(file, QLatin1String(dset), v, dims);
    return v;
}

// 節点がプロジェクトの格子と同じか (.ofd は 6 桁ほどで書かれるので、その分は許す)
bool sameNodes(const MeshAxis &m, const std::vector<double> &n)
{
    if (!m.isValid() || std::size_t(m.totalCells()) + 1 != n.size()) return false;
    const double tol = 1e-5 * (m.max() - m.min());
    std::size_t at = 0;
    for (int s = 0; s < m.divs.size(); ++s)
        for (int i = 0; i < m.divs[s]; ++i, ++at)
            if (std::fabs(n[at] - (m.nodes[s] + (m.nodes[s + 1] - m.nodes[s]) * i / m.divs[s])) > tol) return false;
    return std::fabs(n[at] - m.max()) <= tol;
}

} // namespace

QVector<double> heatingFrequencies(const QString &file)
{
    return QFileInfo::exists(file) && H5Reader::isHdf5(file) ? readList(file, "/freqdomain/freq") : QVector<double>();
}

HeatingStatus prepareHeating(const Project &p, const QString &file, int frequency, HeatingJob *job)
{
    if (!H5Reader::available()) return HeatingStatus::NoHdf5;
    if (!QFileInfo::exists(file) || !H5Reader::isHdf5(file)) return HeatingStatus::NoFile;
    HeatingJob j;
    const QVector<double> freq = heatingFrequencies(file);
    if (frequency < 0 || frequency >= freq.size()) return HeatingStatus::NoFields;
    j.file = file;
    j.frequency = frequency;
    j.freq_Hz = freq[frequency];
    j.opts = p.thermal();

    QVector<double> n[3];
    if (!H5Reader::ofdGridCoords(file, n[0], n[1], n[2])) return HeatingStatus::NoFields;
    std::vector<double> *axis[3] = { &j.grid.x, &j.grid.y, &j.grid.z };
    for (int d = 0; d < 3; ++d) {
        axis[d]->assign(n[d].begin(), n[d].end());
        if (!sameNodes(p.mesh(d), *axis[d])) return HeatingStatus::MeshMismatch;
    }
    if (!j.grid.valid()) return HeatingStatus::MeshMismatch;

    // 励振と倍率。ファイルの値は給電 1 V (波高値) か、振幅 1 V/m の平面波
    const QVector<double> feeds = readList(file, "/metadata/NFeed"), wave = readList(file, "/metadata/IPlanewave");
    if (!wave.isEmpty() && wave[0] != 0.0) {
        const QVector<double> w = readList(file, "/metadata/Planewave"), pol = readList(file, "/metadata/Planewave_pol");
        if (w.size() < 2 || pol.isEmpty()) return HeatingStatus::NoFields;
        j.wave = voxel::incidentWave(w[0], w[1], int(pol[0]));
        j.scale = j.opts.density_Wm2 * 2.0 * kEta0;
    } else if (!feeds.isEmpty() && feeds[0] > 0.0) {
        // 正味の入力は Re(V I*)/2。供給電力は反射して戻る分を含む
        const QVector<double> net = readList(file, "/post/Pin0");
        const QVector<double> all = readList(file, "/post/Pin1");
        const int nf = int(feeds[0]), nq = int(freq.size());
        if (net.size() != nf * nq || all.size() != nf * nq) return HeatingStatus::NoPower;
        double in = 0.0, base = 0.0;
        for (int f = 0; f < nf; ++f) {
            in += 0.5 * net[f * nq + frequency];
            base += 0.5 * (j.opts.available ? all : net)[f * nq + frequency];
        }
        if (!(base > 0.0) || !std::isfinite(base)) return HeatingStatus::NoPower;
        j.scale = j.opts.power_W / base;
        j.feed_W = in * j.scale;
    } else {
        return HeatingStatus::NoExcitation;
    }
    if (!(j.scale > 0.0) || !std::isfinite(j.scale) || !(j.opts.film_Wm2K >= 0.0) || !(j.opts.time_min > 0.0))
        return HeatingStatus::BadInput;

    j.material = cellMaterials(p, j.grid.x, j.grid.y, j.grid.z);
    j.media.resize(std::size_t(p.materials().size()) + 2);
    j.media[1].thermal = j.opts.conductor;
    for (int i = 0; i < p.materials().size(); ++i) {
        const Material &m = p.materials()[i];
        HeatingJob::Medium &d = j.media[std::size_t(i) + 2];
        d.thermal = m.thermal;
        d.dispersive = m.type == 2;
        if (d.dispersive) { d.epsLoss[0] = m.ae; d.epsLoss[1] = m.be; d.epsLoss[2] = m.ce; }
        else { d.esgm = m.esgm; d.msgm = m.msgm; }
    }
    for (int &m : j.material) if (m < 0 || std::size_t(m) >= j.media.size()) m = 0;
    for (const HeatingJob::Medium &m : j.media) {
        const MaterialThermal &t = m.thermal;
        if (t.role != 0 && (!(t.density > 0.0) || !(t.heat > 0.0) || !(t.conductivity > 0.0) || !(t.perfusion >= 0.0)))
            return HeatingStatus::BadInput;
    }
    j.periodic[0] = p.general().pbcX;
    j.periodic[1] = p.general().pbcY;
    j.periodic[2] = p.general().pbcZ;
    *job = std::move(j);
    return HeatingStatus::Ok;
}

HeatingResult runHeating(const HeatingJob &job, const std::atomic<bool> *cancel)
{
    HeatingResult r;
    r.job = job;
    const auto stop = [cancel] { return cancel && cancel->load(); };
    const voxel::Grid &g = job.grid;

    std::vector<double> se, sm;
    bool magnetic = false;
    for (const HeatingJob::Medium &m : job.media) {
        se.push_back(m.dispersive ? voxel::dispersiveConductivity(m.epsLoss[0], m.epsLoss[1], m.epsLoss[2], job.freq_Hz)
                                  : m.esgm);
        sm.push_back(m.msgm);
        magnetic = magnetic || m.msgm != 0.0;
    }
    std::vector<float> e, h;
    QVector<qlonglong> dims;
    if (!H5Reader::readOuter(job.file, QStringLiteral("/freqdomain/E"), job.frequency, e, dims)
        || (magnetic && !H5Reader::readOuter(job.file, QStringLiteral("/freqdomain/H"), job.frequency, h, dims))) {
        r.status = HeatingStatus::NoFields;
        return r;
    }
    if (dims != QVector<qlonglong>{ qlonglong(g.x.size()), qlonglong(g.y.size()), qlonglong(g.z.size()), 3, 2 }) {
        r.status = HeatingStatus::NoFields;
        return r;
    }
    r.loss = voxel::lossDensity(g, job.freq_Hz, job.material, se, sm, e, h, job.wave);
    if (r.loss.empty()) { r.status = HeatingStatus::Failed; return r; }
    e = std::vector<float>();
    h = std::vector<float>();

    // 発熱と SAR
    const std::size_t n = g.cells();
    r.byMaterial_W.assign(job.media.size(), 0.0);
    r.density.assign(n, 0.0);
    std::vector<double> volume(n);
    for (std::size_t i = 0; i < g.nx(); ++i) for (std::size_t j = 0; j < g.ny(); ++j) for (std::size_t k = 0; k < g.nz(); ++k)
        volume[g.at(i, j, k)] = g.volume(i, j, k);
    for (std::size_t c = 0; c < n; ++c) {
        r.loss[c] *= job.scale;
        const std::size_t m = std::size_t(job.material[c]);
        const double w = r.loss[c] * volume[c];
        r.total_W += w;
        r.byMaterial_W[m] += w;
        const MaterialThermal &t = job.media[m].thermal;
        if (t.role != 3) continue;
        r.density[c] = t.density;
        r.tissue_kg += t.density * volume[c];
        r.tissue_W += w;
    }
    if (!(r.total_W > 0.0)) { r.status = HeatingStatus::NoLoss; return r; }
    if (r.tissue_kg > 0.0) {
        r.wholeBody_Wkg = r.tissue_W / r.tissue_kg;
        r.sar1g = voxel::averagedSar(g, r.density, r.loss, 1e-3, cancel);
        r.sar10g = voxel::averagedSar(g, r.density, r.loss, 10e-3, cancel);
    }
    if (stop()) { r.status = HeatingStatus::Cancelled; return r; }

    // 温度
    voxel::HeatProblem q;
    q.grid = g;
    q.film_Wm2K = job.opts.film_Wm2K;
    q.conductivity.assign(n, 0.0);
    q.capacity.assign(n, 0.0);
    q.perfusion.assign(n, 0.0);
    q.heat.assign(n, 0.0);
    q.fixed.assign(n, 0);
    for (std::size_t c = 0; c < n; ++c) {
        const MaterialThermal &t = job.media[std::size_t(job.material[c])].thermal;
        if (t.role == 0) continue;
        q.conductivity[c] = t.conductivity;
        q.capacity[c] = t.density * t.heat;
        if (t.role == 2) { q.fixed[c] = 1; continue; }
        if (t.role == 3) q.perfusion[c] = voxel::perfusionCoefficient(t.perfusion, t.density);
        q.heat[c] = r.loss[c];
        r.hasHeat = true;
    }
    const voxel::Edge edges[3] = { voxel::Edge::Convection, voxel::Edge::Insulated, voxel::Edge::Fixed };
    for (int f = 0; f < 6; ++f)
        q.edge[f] = job.periodic[f / 2] ? voxel::Edge::Insulated : edges[std::min(std::max(job.opts.edge, 0), 2)];
    if (r.hasHeat) {
        r.steady = voxel::steadyRise(q, cancel);
        if (r.steady.ok)
            for (std::size_t c = 0; c < n; ++c)
                if (r.density[c] > 0.0 && !(r.steady.rise[c] <= r.tissueRise_K)) {
                    r.tissueRise_K = r.steady.rise[c];
                    if (std::isnan(r.tissueRise_K)) break;
                }
        if (!stop()) r.history = voxel::riseAfter(q, job.opts.time_min * 60.0, 40, cancel);
    }
    r.status = stop() ? HeatingStatus::Cancelled
             : r.hasHeat && !(r.steady.ok && r.history.ok) ? HeatingStatus::Failed : HeatingStatus::Ok;
    return r;
}

} // namespace ofd
