// EnvironmentalNoise.cpp — 屋外騒音伝搬の初等計算 (実装)。
// 式の出典はヘッダのコメントを参照。
#include "EnvironmentalNoise.h"
#include "AirAbsorption.h"

#include <algorithm>
#include <cmath>

namespace ofd {
namespace acoustics {
namespace outdoor {

// 前川のチャートは N ≳ 20 で 24 dB 付近に飽和する
const double kMaekawaMaxDb = 24.0;

namespace {

bool isPositive(double v) { return v == v && v > 0.0 && v < 1e300; }

double log10safe(double v) { return std::log10(v); }

} // namespace

// ── 幾何拡散 ────────────────────────────────────────────────────────────────
double divergencePoint(double distM)
{
    if (!isPositive(distM)) return 0.0;
    return 20.0 * log10safe(distM) + 11.0;
}

double divergenceLine(double distM)
{
    if (!isPositive(distM)) return 0.0;
    return 10.0 * log10safe(distM) + 8.0;
}

double divergenceRelative(double distM, double refDistM, bool lineSource)
{
    if (!isPositive(distM) || !isPositive(refDistM)) return 0.0;
    const double k = lineSource ? 10.0 : 20.0;
    return k * log10safe(distM / refDistM);
}

double pointSourceLevelAt1m(double pwlDb)
{
    // ISO 9613-2 §7.1: L_p = L_W + D_c − A_div、D_c = 0 (無指向・全空間)、
    // d = 1 m で A_div = 11 dB
    return pwlDb - 11.0;
}

// ── 前川チャート ────────────────────────────────────────────────────────────
double fresnelNumber(double pathDiffM, double freqHz, double soundSpeedMs)
{
    if (!isPositive(freqHz) || !isPositive(soundSpeedMs)) return 0.0;
    const double lambda = soundSpeedMs / freqHz;
    if (!isPositive(lambda)) return 0.0;
    return 2.0 * pathDiffM / lambda;
}

double maekawaAttenuation(double fresnelN)
{
    if (!(fresnelN > 0.0)) return 0.0;     // 見通し領域 → 減衰を計上しない
    const double dl = 10.0 * log10safe(3.0 + 20.0 * fresnelN);
    if (dl < 0.0) return 0.0;
    return dl > kMaekawaMaxDb ? kMaekawaMaxDb : dl;
}

BarrierResult barrierDiffraction(const BarrierGeometry &g, double freqHz,
                                 double soundSpeedMs)
{
    BarrierResult r;
    if (!isPositive(g.recvDistM) || !isPositive(freqHz)
        || !isPositive(soundSpeedMs))
        return r;
    if (!(g.barDistM > 0.0) || !(g.barDistM < g.recvDistM))
        return r;   // 壁が音源位置または受音点より遠い → 断面が成立しない
    if (!(g.barHeightM > 0.0)) return r;

    r.valid = true;
    r.wavelengthM = soundSpeedMs / freqHz;

    // 見通し線 (音源→受音点) の壁位置での高さ
    const double t = g.barDistM / g.recvDistM;
    const double losHeight = g.srcHeightM + t * (g.recvHeightM - g.srcHeightM);
    r.shadow = (g.barHeightM > losHeight);

    // 経路差 δ = (音源→頂部) + (頂部→受音点) − (音源→受音点)
    const double dx1 = g.barDistM;
    const double dy1 = g.barHeightM - g.srcHeightM;
    const double dx2 = g.recvDistM - g.barDistM;
    const double dy2 = g.barHeightM - g.recvHeightM;
    const double dxd = g.recvDistM;
    const double dyd = g.recvHeightM - g.srcHeightM;
    const double a = std::sqrt(dx1 * dx1 + dy1 * dy1);
    const double b = std::sqrt(dx2 * dx2 + dy2 * dy2);
    const double d = std::sqrt(dxd * dxd + dyd * dyd);
    r.pathDiffM = a + b - d;
    if (!r.shadow) {
        // 見通しがある場合、経路差は幾何的には正でも回折減衰は計上しない
        r.fresnelN = 0.0;
        r.attenDb = 0.0;
        return r;
    }

    r.fresnelN = fresnelNumber(r.pathDiffM, freqHz, soundSpeedMs);
    const double raw = (r.fresnelN > 0.0)
                           ? 10.0 * log10safe(3.0 + 20.0 * r.fresnelN)
                           : 0.0;
    r.attenDb = maekawaAttenuation(r.fresnelN);
    r.clamped = (raw > kMaekawaMaxDb);
    return r;
}

// ── 環境基準 (平成 10 年環境庁告示第 64 号) ─────────────────────────────────
EnvStandard environmentalStandardJp(int areaType)
{
    EnvStandard s;
    switch (areaType) {
    case AreaAA:        s.dayDb = 50; s.nightDb = 40; break;
    case AreaA:         s.dayDb = 55; s.nightDb = 45; break;
    case AreaB:         s.dayDb = 55; s.nightDb = 45; break;
    case AreaC:         s.dayDb = 60; s.nightDb = 50; break;
    case AreaRoadA:     s.dayDb = 60; s.nightDb = 55; break;
    case AreaRoadBC:    s.dayDb = 65; s.nightDb = 60; break;
    case AreaRoadTrunk: s.dayDb = 70; s.nightDb = 65; break;
    default:            return s;    // valid = false
    }
    s.valid = true;
    return s;
}

// ── 断面予測 ────────────────────────────────────────────────────────────────
double aWeightingDb(int band)
{
    static const double kA[kGroundBandCount] =
        { -26.2, -16.1, -8.6, -3.2, 0.0, 1.2, 1.0, -1.1 };
    return (band >= 0 && band < kGroundBandCount) ? kA[band] : 0.0;
}

namespace {

// 点音源 (または無限に長い線音源) を 1 つの周波数で
PredictionResult predictPoint(const SiteModel &m, double recvDistM,
                              double recvHeightM)
{
    PredictionResult r;
    if (!isPositive(recvDistM) || !isPositive(m.refDistM)) return r;

    r.valid = true;
    const double dh = recvHeightM - m.srcHeightM;
    const double pathM = m.slantDistance ? std::sqrt(recvDistM * recvDistM + dh * dh)
                                         : recvDistM;
    if (m.divergenceEnabled)
        r.aDivDb = divergenceRelative(pathM, m.refDistM, m.lineSource);

    if (m.barrierEnabled) {
        BarrierGeometry g;
        g.srcHeightM  = m.srcHeightM;
        g.barDistM    = m.barDistM;
        g.barHeightM  = m.barHeightM;
        g.recvDistM   = recvDistM;
        g.recvHeightM = recvHeightM;
        r.barrier = barrierDiffraction(g, m.evalFreqHz, m.soundSpeedMs);
        r.aBarDb  = r.barrier.attenDb;
    }

    // 空気吸収・地面効果・気象補正は基準距離との差 (L_ref に基準距離での値が
    // 既に含まれている)
    if (m.atmEnabled) {
        const double a = airAbsorptionDbPerM(m.evalFreqHz, m.tempC, m.humidityPct);
        r.aAtmDb = a * (pathM - m.refDistM);
    }
    if (m.groundEnabled) {
        double grD = 0.0, grRef = 0.0;
        if (m.groundGeneral) {
            const int band = nearestGroundBand(m.evalFreqHz);
            const GroundResult d = groundEffect(band, m.srcHeightM, recvHeightM,
                                                recvDistM, m.groundFactor);
            const GroundResult ref = groundEffect(band, m.srcHeightM, recvHeightM,
                                                  m.refDistM, m.groundFactor);
            if (!d.valid || !ref.valid) return PredictionResult();
            grD = d.totalDb;
            grRef = m.refFreeField ? 0.0 : ref.totalDb;
        } else {
            grD = groundAttenuationSimple(recvDistM, m.srcHeightM, recvHeightM);
            grRef = groundAttenuationSimple(m.refDistM, m.srcHeightM, recvHeightM);
        }
        r.aGrDb = grD - grRef;
        // ISO 9613-2 §7.4: 障壁の陰では A_bar = D_z − A_gr (負なら 0)
        if (m.barrierEnabled && r.aBarDb > 0.0)
            r.aBarDb = std::max(0.0, r.aBarDb - std::max(0.0, grD));
    }
    if (m.metEnabled) {
        r.cMetDb = meteorologicalCorrection(recvDistM, m.srcHeightM, recvHeightM, m.c0Db)
                 - meteorologicalCorrection(m.refDistM, m.srcHeightM, recvHeightM, m.c0Db);
    }

    if (m.miscEnabled)
        r.aMiscDb = foliageAttenuation(m.foliageM, m.evalFreqHz)
                  + housingAttenuation(m.housingDensity, m.housingM);

    r.levelDb = m.refLevelDb - r.aDivDb - r.aAtmDb - r.aGrDb - r.aBarDb
              - r.aMiscDb - r.cMetDb;
    return r;
}

// Gauss-Legendre の分点 (−1〜1)。1 回だけ作る
const int kNodes = 32;
struct GaussRule {
    double x[kNodes], w[kNodes];
    GaussRule()
    {
        const double pi = 3.14159265358979323846;
        for (int i = 0; i < kNodes; ++i) {
            double t = std::cos(pi * (i + 0.75) / (kNodes + 0.5)), dp = 1.0;
            for (int it = 0; it < 100; ++it) {
                double p0 = 1.0, p1 = t;
                for (int k = 2; k <= kNodes; ++k) {
                    const double p2 = ((2 * k - 1) * t * p1 - (k - 1) * p0) / k;
                    p0 = p1;
                    p1 = p2;
                }
                dp = kNodes * (t * p1 - p0) / (t * t - 1.0);
                const double step = p1 / dp;
                t -= step;
                if (std::fabs(step) < 1e-15) break;
            }
            x[i] = t;
            w[i] = 2.0 / ((1.0 - t * t) * dp * dp);
        }
    }
};

// 道路に沿った積分。道路上の位置 x = a·tanφ (a は道路までの最短距離) と置くと、
// 広がりの 1/r² が dφ に吸収されて、無限に長い道路も有限の区間になる
PredictionResult predictRoad(const SiteModel &m, double recvDistM, double recvHeightM)
{
    static const GaussRule rule;
    const double pi = 3.14159265358979323846;
    PredictionResult out;
    if (!isPositive(recvDistM) || !(m.roadLeftM >= 0.0) || !(m.roadRightM >= 0.0)) return out;
    const double dh = recvHeightM - m.srcHeightM;
    const double a = std::sqrt(recvDistM * recvDistM + dh * dh);
    if (!isPositive(a)) return out;
    const double lo = m.roadLeftM > 0.0 ? -std::atan(m.roadLeftM / a) : -0.5 * pi;
    const double hi = m.roadRightM > 0.0 ? std::atan(m.roadRightM / a) : 0.5 * pi;

    SiteModel p = m;                       // 道路 1 m 分の点音源
    p.roadEnabled = p.lineSource = p.slantDistance = false;
    p.divergenceEnabled = p.refFreeField = true;
    p.refDistM = 1.0;
    // L_W' = 1 m のレベル + 10 lg 2。半空間 (2π) か全空間 (4π) への放射にする
    const bool full = m.groundEnabled && m.groundGeneral;
    p.refLevelDb = m.refLevelDb + 10.0 * std::log10(2.0)
                 - 10.0 * std::log10(full ? 4.0 * pi : 2.0 * pi);
    double sum = 0.0;
    const int kPanels = 2;                 // 受音点の正面で分ける
    const double edge[kPanels + 1] = { lo, 0.0, hi };
    for (int k = 0; k < kPanels; ++k) {
        const double half = 0.5 * (edge[k + 1] - edge[k]), mid = 0.5 * (edge[k + 1] + edge[k]);
        for (int i = 0; i < kNodes; ++i) {
            const double cs = std::cos(mid + half * rule.x[i]);
            const double slant = a / cs;
            const double horiz = std::sqrt(slant * slant - dh * dh);
            p.barDistM = m.barDistM * horiz / recvDistM;    // 斜めの経路が壁を横切る所
            const PredictionResult r = predictPoint(p, horiz, recvHeightM);
            if (!r.valid) return PredictionResult();
            // predictPoint の広がりは水平距離なので、斜距離に直す。dx = slant²/a dφ
            const double g = horiz / slant;
            sum += rule.w[i] * half * std::pow(10.0, r.levelDb / 10.0) * g * g * slant * slant / a;
        }
    }
    if (!isPositive(sum)) return out;
    out.valid = true;
    out.levelDb = 10.0 * std::log10(sum);
    out.aDivDb = 10.0 * std::log10(pi * a / (hi - lo));
    p.barDistM = m.barDistM;
    out.barrier = predictPoint(p, recvDistM, recvHeightM).barrier;
    return out;
}

// 帯域ごとに計算して A 特性で合計する。項ごとの内訳は出さない
PredictionResult predictSpectrumTotal(const SiteModel &m, double recvDistM,
                                      double recvHeightM)
{
    PredictionResult out;
    double refSum = 0.0;                      // 基準距離での A 特性の合計 (真値)
    for (int i = 0; i < kGroundBandCount; ++i) {
        if (!std::isfinite(m.bandDb[i])) return out;
        refSum += std::pow(10.0, (m.bandDb[i] + aWeightingDb(i)) / 10.0);
    }
    if (!isPositive(refSum)) return out;
    const double shift = m.refLevelDb - 10.0 * std::log10(refSum);
    double sum = 0.0;
    SiteModel one = m;
    one.spectrumEnabled = false;
    for (int i = 0; i < kGroundBandCount; ++i) {
        one.evalFreqHz = groundBandHz(i);
        one.refLevelDb = m.bandDb[i] + aWeightingDb(i) + shift;
        const PredictionResult r = one.roadEnabled
            ? predictRoad(one, recvDistM, recvHeightM)
            : predictPoint(one, recvDistM, recvHeightM);
        if (!r.valid) return PredictionResult();
        out.bandLevelDb[i] = r.levelDb;
        sum += std::pow(10.0, r.levelDb / 10.0);
        out.aDivDb  = r.aDivDb;               // 周波数に依らない
        out.cMetDb  = r.cMetDb;
        out.barrier = r.barrier;              // 影に入るかどうかも周波数に依らない
    }
    out.valid = isPositive(sum);
    out.levelDb = out.valid ? 10.0 * std::log10(sum) : 0.0;
    return out;
}

// 予測の合計だけ (帯域・道路の場合は項ごとの内訳を求めない)
PredictionResult predictTotal(const SiteModel &m, double recvDistM, double recvHeightM)
{
    if (m.spectrumEnabled) return predictSpectrumTotal(m, recvDistM, recvHeightM);
    if (m.roadEnabled) return predictRoad(m, recvDistM, recvHeightM);
    return predictPoint(m, recvDistM, recvHeightM);
}

} // namespace

PredictionResult predictLevel(const SiteModel &m, double recvDistM,
                              double recvHeightM)
{
    PredictionResult out = predictTotal(m, recvDistM, recvHeightM);
    if (!out.valid || !(m.spectrumEnabled || m.roadEnabled)) return out;
    // ある項の効き目 = その項だけを外したときの合計との差
    const auto effect = [&](bool SiteModel::*term) {
        if (!(m.*term)) return 0.0;
        SiteModel without = m;
        without.*term = false;
        return predictTotal(without, recvDistM, recvHeightM).levelDb - out.levelDb;
    };
    out.aBarDb  = effect(&SiteModel::barrierEnabled);
    out.aAtmDb  = effect(&SiteModel::atmEnabled);
    out.aGrDb   = effect(&SiteModel::groundEnabled);
    out.aMiscDb = effect(&SiteModel::miscEnabled);
    if (m.roadEnabled) out.cMetDb = effect(&SiteModel::metEnabled);
    return out;
}

// ── 空気吸収 (式は AirAbsorption に 1 本化) ─────────────────────────────────
double airAbsorptionDbPerM(double freqHz, double tempC, double rhPct,
                           double pressureKPa)
{
    return isPositive(rhPct)
        ? air::absorptionDbPerM(freqHz, tempC, rhPct, pressureKPa) : 0.0;
}

// ── 地面効果の簡易法 (ISO 9613-2 §7.3.2 式 (10)) ───────────────────────────
double groundAttenuationSimple(double distM, double srcHeightM, double recvHeightM)
{
    if (!isPositive(distM)) return 0.0;
    const double hm = 0.5 * (std::max(0.0, srcHeightM) + std::max(0.0, recvHeightM));
    const double a = 4.8 - (2.0 * hm / distM) * (17.0 + 300.0 / distM);
    return a > 0.0 ? a : 0.0;
}

// ── 地面効果の一般法 (ISO 9613-2:1996 表 3) ─────────────────────────────────────────
double groundBandHz(int band)
{
    static const double hz[kGroundBandCount] =
        { 63, 125, 250, 500, 1000, 2000, 4000, 8000 };
    return (band >= 0 && band < kGroundBandCount) ? hz[band] : 0.0;
}

int nearestGroundBand(double freqHz)
{
    if (!isPositive(freqHz)) return -1;
    int best = 0;
    double bestD = 1e300;
    for (int i = 0; i < kGroundBandCount; ++i) {
        const double d = std::fabs(std::log(freqHz / groundBandHz(i)));
        if (d < bestD) { bestD = d; best = i; }
    }
    return best;
}

namespace {

// 音源側・受音側の項 (同じ式に、それぞれの高さを入れる)
double groundEndDb(int band, double h, double d, double G)
{
    const double e = 1.0 - std::exp(-d / 50.0);
    switch (band) {
    case 0: return -1.5;
    case 1: return -1.5 + G * (1.5
                + 3.0 * std::exp(-0.12 * (h - 5.0) * (h - 5.0)) * e
                + 5.7 * std::exp(-0.09 * h * h)
                      * (1.0 - std::exp(-2.8e-6 * d * d)));
    case 2: return -1.5 + G * (1.5 + 8.6 * std::exp(-0.09 * h * h) * e);
    case 3: return -1.5 + G * (1.5 + 14.0 * std::exp(-0.46 * h * h) * e);
    case 4: return -1.5 + G * (1.5 + 5.0 * std::exp(-0.9 * h * h) * e);
    default: return -1.5 * (1.0 - G);
    }
}

bool isHeight(double v) { return v >= 0.0 && v < 1e300; }

} // namespace

GroundResult groundEffect(int band, double srcHeightM, double recvHeightM,
                          double distM, double groundFactor)
{
    GroundResult r;
    if (band < 0 || band >= kGroundBandCount || !isPositive(distM)
        || !isHeight(srcHeightM) || !isHeight(recvHeightM)
        || !(groundFactor >= 0.0) || !(groundFactor <= 1.0))
        return r;

    r.valid = true;
    r.aSourceDb   = groundEndDb(band, srcHeightM, distM, groundFactor);
    r.aReceiverDb = groundEndDb(band, recvHeightM, distM, groundFactor);
    // 音源側 30·hs と受音側 30·hr の領域が重なるうちは中間の領域が無い
    const double ends = 30.0 * (srcHeightM + recvHeightM);
    const double q = distM > ends ? 1.0 - ends / distM : 0.0;
    r.aMiddleDb = band == 0 ? -3.0 * q : -3.0 * q * (1.0 - groundFactor);
    r.totalDb = r.aSourceDb + r.aReceiverDb + r.aMiddleDb;
    return r;
}

// ── 植栽・住宅群 (ISO 9613-2 附属書 A) ──────────────────────────────────────
double foliageAttenuation(double foliageM, double freqHz)
{
    if (!isPositive(foliageM) || !isPositive(freqHz)) return 0.0;
    // 表 A.1 (63 Hz〜8 kHz のオクターブ帯)
    static const double kShort_dB[8]  = { 0, 0, 1, 1, 1, 1, 2, 3 };       // 10 ≤ d_f ≤ 20 m
    static const double kPerM_dB[8]   = { 0.02, 0.03, 0.04, 0.05,
                                          0.06, 0.08, 0.09, 0.12 };       // 20 ≤ d_f ≤ 200 m
    // 最も近いオクターブ帯 (対数で丸める)
    int band = int(std::floor(std::log2(freqHz / 63.0) + 0.5));
    band = std::max(0, std::min(7, band));
    if (foliageM < 10.0) return 0.0;
    if (foliageM <= 20.0) return kShort_dB[band];
    return kPerM_dB[band] * std::min(foliageM, 200.0);
}

double housingAttenuation(double density, double pathM)
{
    if (!isPositive(density) || !isPositive(pathM)) return 0.0;
    const double a = 0.1 * std::min(density, 1.0) * pathM;
    return std::min(a, 10.0);
}

// ── 気象補正 (ISO 9613-2 §8 式 (21)(22)) ───────────────────────────────────
double meteorologicalCorrection(double distM, double srcHeightM,
                                double recvHeightM, double c0Db)
{
    if (!isPositive(distM)) return 0.0;
    const double hsr = std::max(0.0, srcHeightM) + std::max(0.0, recvHeightM);
    if (distM <= 10.0 * hsr) return 0.0;
    return c0Db * (1.0 - 10.0 * hsr / distM);
}

double distanceForLevel(const SiteModel &m, double targetDb,
                        double recvHeightM, double dMinM, double dMaxM)
{
    if (!isPositive(dMinM) || !isPositive(dMaxM) || !(dMinM < dMaxM))
        return 0.0;

    const PredictionResult lo = predictTotal(m, dMinM, recvHeightM);
    const PredictionResult hi = predictTotal(m, dMaxM, recvHeightM);
    if (!lo.valid || !hi.valid) return 0.0;
    // 両端で target を挟めなければ解を作らない
    if (lo.levelDb < targetDb || hi.levelDb > targetDb) return 0.0;

    double a = dMinM, b = dMaxM;
    for (int i = 0; i < 80; ++i) {
        const double mid = 0.5 * (a + b);
        const PredictionResult p = predictTotal(m, mid, recvHeightM);
        if (!p.valid) return 0.0;
        if (p.levelDb >= targetDb) a = mid;
        else                       b = mid;
    }
    return 0.5 * (a + b);
}

} // namespace outdoor
} // namespace acoustics
} // namespace ofd
