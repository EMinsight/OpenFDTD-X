// PolarimetricRcs.cpp
#include "PolarimetricRcs.h"
#include "../core/Project.h"
#include "../em/RadarCrossSection.h"

#include <cmath>

namespace ofd {

PolRunBlock polarimetricBlock(const Project &p)
{
    if (Runner::kernelForProject(p) != Kernel::FDTD) return PolRunBlock::NotFdtd;
    if (!p.planewave().enabled) return PolRunBlock::NoPlaneWave;
    if (!p.feeds().isEmpty())   return PolRunBlock::HasFeed;
    if (!p.general().hasF2) return PolRunBlock::NoFreq2;
    // 周期境界では散乱体が無限に並ぶので、1 個ぶんの断面積にならない
    const GeneralOpts &g = p.general();
    if (g.pbcX || g.pbcY || g.pbcZ) return PolRunBlock::Periodic;
    return PolRunBlock::Ok;
}

void preparePolarimetricRun(Project &p)
{
    const PlaneWave &pw = p.planewave();
    Far1d cut;
    cut.dir = 'V';
    cut.angle = pw.phi;
    cut.div = 3600;
    for (int d = 4; d < 3600; ++d) {
        const double i = pw.theta * d / 360.0;
        if (std::fabs(i - std::round(i)) < 1e-9) { cut.div = d; break; }
    }
    // 図や近傍界は要らないので、ポスト処理は既定から作り直す
    PostOpts po;
    po.plotiter = false;
    po.far1d.push_back(cut);
    p.post() = po;
}

SweepConfig polarimetricSweep()
{
    SweepConfig c;
    SweepColumn col;
    col.param = SweepParam::PlaneWavePol;
    c.columns.push_back(col);
    c.samples = { { 1.0 }, { 2.0 } };
    c.prepare = &preparePolarimetricRun;
    return c;
}

QVector<PolMatrix> polarimetricMatrix(const QVector<SweepResult> &results,
                                      double thetaInc, double phiInc,
                                      const std::array<double, 3> &center)
{
    const double rad = std::acos(-1.0) / 180.0;
    const double st = std::sin(thetaInc * rad);
    // 後方の単位ベクトル · 領域の中心
    const double shift = st * std::cos(phiInc * rad) * center[0]
                       + st * std::sin(phiInc * rad) * center[1]
                       + std::cos(thetaInc * rad) * center[2];
    QVector<PolMatrix> out;
    if (results.size() != 2 || !results[0].ok || !results[1].ok) return out;
    const QVector<FarPattern> &v = results[0].patterns;
    const QVector<FarPattern> &h = results[1].patterns;
    if (v.size() != h.size()) return out;
    for (int k = 0; k < v.size(); ++k) {
        bool okV = false, okH = false;
        const int i = KernelResultReader::farCutIndexAt(v[k], thetaInc, phiInc, &okV);
        const int j = KernelResultReader::farCutIndexAt(h[k], thetaInc, phiInc, &okH);
        if (i < 0 || j < 0 || !okV || !okH || v[k].freqHz != h[k].freqHz
            || i >= v[k].eThetaDeg.size() || j >= h[k].eThetaDeg.size()
            || i >= v[k].ePhiDeg.size() || j >= h[k].ePhiDeg.size())
            return QVector<PolMatrix>();
        PolMatrix m;
        m.freqHz = v[k].freqHz;
        m.vv = em::rcsFromFar1dDbsm(v[k].eThetaDb[i]);
        m.hv = em::rcsFromFar1dDbsm(v[k].ePhiDb[i]);
        m.vh = em::rcsFromFar1dDbsm(h[k].eThetaDb[j]);
        m.hh = em::rcsFromFar1dDbsm(h[k].ePhiDb[j]);
        // far1d.log の F は S = −jF (ofd の farfield.c は −j を掛けない)。
        // 原点基準なので中心へ移す
        const double base = -90.0 - 360.0 * m.freqHz / 2.99792458e8 * shift;
        const auto deg = [base](double d) {
            d = std::remainder(d + base, 360.0);
            return d <= -180.0 ? d + 360.0 : d;
        };
        m.vvDeg = deg(v[k].eThetaDeg[i] + 180.0);        // V の向きは −θ̂
        m.hvDeg = deg(v[k].ePhiDeg[i]);
        m.vhDeg = deg(h[k].eThetaDeg[j] + 180.0);
        m.hhDeg = deg(h[k].ePhiDeg[j]);
        out.push_back(m);
    }
    return out;
}

} // namespace ofd
