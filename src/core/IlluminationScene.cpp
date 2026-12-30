#include "IlluminationScene.h"

#include "Project.h"
#include "../io/BsdfCsv.h"
#include "../io/RayFileIO.h"

#include <algorithm>
#include <array>

namespace ofd {
namespace illum {

PhosphorEmission phosphorFromOpts(const IlluminationOpts &o)
{
    if (o.spectrum != 0) return {};
    PhosphorLayer p;
    p.index = o.phLayerIndex;
    p.thickness_mm = o.phThick_mm;
    p.scatter_per_mm = o.phScatter_mm;
    p.anisotropy = o.phAniso;
    p.absorb_per_mm = o.phAbsorb_mm;
    p.quantumYield = o.phYield;
    p.floorReflectance = o.phFloorRefl;
    p.blue = { o.bluePeak_nm, o.blueFwhm_nm, 1.0 };
    p.converted = { o.phosPeak_nm, o.phosFwhm_nm, 1.0 };
    // 画面は編集のたびに追跡し直すので、層が変わらない間は前の結果を使う
    using Key = std::array<double, 11>;
    const Key key{ p.index, p.thickness_mm, p.scatter_per_mm, p.anisotropy, p.absorb_per_mm,
                   p.quantumYield, p.floorReflectance, o.bluePeak_nm, o.blueFwhm_nm,
                   o.phosPeak_nm, o.phosFwhm_nm };
    thread_local Key last{};
    thread_local PhosphorEmission cached;
    if (key != last) {
        cached = phosphorEmission(p);
        last = key;
    }
    return cached;
}

const char *sceneFromOpts(const IlluminationOpts &o, Scene *sc, long long *nRays,
                          long long maxRays)
{
    // データが無い選択 — 値を出さずに理由を返す (絶対規則 5)
    RaySetPtr rays;
    if (o.srcModel == 1 && !(rays = RayFileIO::cached(o.rayFile))) return "raydata";
    const bool scatters = o.reflector || o.diffuser;
    MeasuredBsdfPtr table;
    if (o.surface == 2 && scatters && !(table = BsdfCsv::cached(o.bsdfFile))) return "bsdf";
    if (o.phosphor && rays) return "phosphor_ray";
    if (o.phosphor && o.spectrum != 0) return "phosphor_led";

    Scatter model = Scatter::Specular;
    if (o.surface == 1)      model = Scatter::Lambertian;
    else if (o.surface == 2) model = Scatter::Measured;
    else if (o.surface == 3) model = Scatter::ABG;

    Scene &s = *sc;
    s.bsdf = table;
    s.source.kind = rays ? Source::Rays : o.srcModel == 2 ? Source::Chip : Source::Point;
    s.source.raySet = rays;
    s.source.size_mm = o.chipSize_mm;
    s.source.flux_lm = o.flux_lm;
    s.source.phosphor = {};
    if (o.phosphor) {
        s.source.phosphor = phosphorFromOpts(o);
        if (!s.source.phosphor.valid) return "phosphor";
    }

    s.reflector.enabled = o.reflector;
    s.reflector.focal_mm = o.reflFocal_mm;
    s.reflector.radius_mm = o.reflRadius_mm;
    s.reflector.reflectance = o.reflReflect;
    s.reflector.model = model;
    s.reflector.abg = { o.abgA, o.abgB, o.abgG };

    s.diffuser.enabled = o.diffuser;
    s.diffuser.z_mm = o.diffZ_mm;
    s.diffuser.radius_mm = o.diffRadius_mm;
    s.diffuser.transmittance = o.diffTrans;
    // 拡散板の「鏡面」は素通し (散乱しない透明板) の意味になる
    s.diffuser.model = model;
    s.diffuser.abg = { o.abgA, o.abgB, o.abgG };

    s.lens = { o.tirLens, o.tirIndex, o.tirCavityR_mm, o.tirCavityH_mm, o.tirBaseR_mm };
    s.guide = { o.lightGuide, o.lgIndex, o.lgLength_mm, o.lgWidth_mm, o.lgThick_mm,
                o.lgGap_mm, o.lgLeds, o.lgDotStart, o.lgDotEnd, o.lgDotRefl, o.lgSheetRefl };

    s.target.distance_mm = o.targetDist_mm;
    s.target.half_mm = o.targetHalf_mm;

    const double want = (o.rays > 0.0) ? o.rays : 0.0;
    *nRays = (maxRays > 0)
           ? static_cast<long long>(std::min(want, static_cast<double>(maxRays)))
           : static_cast<long long>(want);

    // 同じ光線を何度も使って、本数を多く見せない
    if (rays) *nRays = std::min(*nRays, static_cast<long long>(rays->rays.size()));

    return traceBlocker(s, *nRays);
}

} // namespace illum
} // namespace ofd
