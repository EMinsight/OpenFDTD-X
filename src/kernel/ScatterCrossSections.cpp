// ScatterCrossSections.cpp
#include "ScatterCrossSections.h"
#include "../core/Project.h"

#include <QDir>
#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

namespace ofd {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kC0 = 2.99792458e8;

double waveNumber(double freqHz) { return 2.0 * kPi * freqHz / kC0; }

// 全球の平均 (1/4π)∮ f dΩ。θ = 180°·i/n の等間隔格子なので、cosθ についての
// Clenshaw–Curtis の重みを使う (n 次までの多項式で厳密。物体の大きさで決まる
// 有限の次数の関数なので、台形則より粗い格子で足りる)。
double sphereMeanDb(const FieldMap &m)
{
    const int n = m.rows - 1, nPhi = m.cols - 1;
    double sum = 0.0;
    for (int i = 0; i <= n; ++i) {
        double w = 1.0;
        for (int j = 1; j <= n / 2; ++j) {
            const double b = (2 * j == n) ? 1.0 : 2.0;
            w -= b / (4.0 * j * j - 1.0) * std::cos(2.0 * kPi * j * i / n);
        }
        w *= ((i == 0 || i == n) ? 1.0 : 2.0) / n;
        double ring = 0.0;               // φ = 0 と 360 は同じ方向なので片方だけ
        for (int j = 0; j < nPhi; ++j)
            ring += std::pow(10.0, m.values[qsizetype(i) * m.cols + j] / 10.0);
        sum += w * ring / nPhi;
    }
    return 0.5 * sum;                    // ∫ d(cosθ) = 2
}

} // namespace

void prepareCrossSectionRun(Project &p)
{
    preparePolarimetricRun(p);           // φ_inc の V 面は前方 (180° + θ_inc) も通る
    // 散乱の強度は球面調和関数で 2ka 次程度まで。物体は領域に収まるので、
    // 領域の半対角を a と見れば足りる
    double a2 = 0.0;
    for (int i = 0; i < 3; ++i) {
        const double h = 0.5 * (p.mesh(i).max() - p.mesh(i).min());
        a2 += h * h;
    }
    const double ka = waveNumber(std::max(p.general().f2min, p.general().f2max))
                      * std::sqrt(a2);
    const int n = 2 * int(std::ceil(std::min(ka * 2.0 + 8.0, 180.0)));
    PostOpts &po = p.post();
    po.far2d = true;
    po.far2dDivTheta = std::max(36, std::min(n, 360));
    po.far2dDivPhi = 2 * po.far2dDivTheta;
}

SweepConfig crossSectionSweep(const Project &p)
{
    SweepConfig c;
    SweepColumn col;
    col.param = SweepParam::PlaneWavePol;
    c.columns.push_back(col);
    c.samples = { { double(p.planewave().pol == 2 ? 2 : 1) } };
    c.prepare = &prepareCrossSectionRun;
    return c;
}

CrossSectionSetup crossSectionSetup(const Project &p)
{
    CrossSectionSetup s;
    s.theta = p.planewave().theta;
    s.phi = p.planewave().phi;
    s.pol = p.planewave().pol == 2 ? 2 : 1;
    for (int i = 0; i < 3; ++i)
        s.center[i] = 0.5 * (p.mesh(i).min() + p.mesh(i).max());
    return s;
}

QVector<CrossSections> crossSections(const QVector<FarPattern> &cuts,
                                     const QVector<FieldMap> &maps,
                                     const CrossSectionSetup &in)
{
    QVector<CrossSections> out;
    const double rad = kPi / 180.0;
    const double ti = in.theta * rad, fi = in.phi * rad;
    // 前方 = 到来方向の反対。入射電界は V が −θ̂、H が +φ̂
    const double fwd[3] = { -std::sin(ti) * std::cos(fi),
                            -std::sin(ti) * std::sin(fi), -std::cos(ti) };
    double e[3] = { -std::cos(ti) * std::cos(fi), -std::cos(ti) * std::sin(fi),
                    std::sin(ti) };
    if (in.pol == 2) {
        e[0] = -std::sin(fi);
        e[1] = std::cos(fi);
        e[2] = 0.0;
    }
    double shift = 0.0;                  // 前方の単位ベクトル · 領域の中心
    for (int i = 0; i < 3; ++i)
        shift += fwd[i] * in.center[i];

    for (const FarPattern &c : cuts) {
        const int i = KernelResultReader::farCutIndexAt(
            c, 180.0 - in.theta, in.phi + 180.0);
        if (i < 0) continue;
        if (i >= c.eThetaDeg.size() || i >= c.ePhiDeg.size()) return {};
        const FieldMap *map = nullptr;
        for (const FieldMap &m : maps)
            if (m.isValid() && m.freqHz == c.freqHz) map = &m;
        if (!map || map->rows < 3 || map->rows % 2 == 0 || map->cols < 3) return {};
        double th = 0, ph = 0;
        KernelResultReader::farCutDirection(c, i, &th, &ph);
        th *= rad;
        ph *= rad;
        // その点の θ̂ / φ̂ と入射電界の向き
        const double et = std::cos(th) * std::cos(ph) * e[0]
                        + std::cos(th) * std::sin(ph) * e[1] - std::sin(th) * e[2];
        const double ep = -std::sin(ph) * e[0] + std::cos(ph) * e[1];
        const std::complex<double> f =
              et * std::polar(std::pow(10.0, c.eThetaDb[i] / 20.0),
                              c.eThetaDeg[i] * rad)
            + ep * std::polar(std::pow(10.0, c.ePhiDb[i] / 20.0),
                              c.ePhiDeg[i] * rad);
        const double k = waveNumber(c.freqHz);
        const double unit = std::sqrt(4.0 * kPi) / k;
        CrossSections r;
        r.freqHz = c.freqHz;
        r.ext = unit * (f * std::polar(1.0, -k * shift)).real();
        r.sca = sphereMeanDb(*map);
        r.abs = r.ext - r.sca;
        r.absFloor = 0.1 * unit * std::abs(f);
        out.push_back(r);
    }
    return out;
}

QVector<CrossSections> crossSections(const SweepResult &r,
                                     const CrossSectionSetup &in)
{
    if (!r.ok) return {};
    return crossSections(r.patterns, KernelResultReader::readFar2d(
        QDir(r.dir).filePath(QStringLiteral("far2d.log"))), in);
}

} // namespace ofd
