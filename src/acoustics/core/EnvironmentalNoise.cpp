// EnvironmentalNoise.cpp — 屋外騒音伝搬の初等計算 (実装)。
// 式の出典はヘッダのコメントを参照。
#include "EnvironmentalNoise.h"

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

// ── 空気吸収 (ISO 9613-1:1993 式 3〜5, B.2, B.3) ────────────────────────────
double airAbsorptionDbPerM(double freqHz, double tempC, double humidityPct,
                           double pressureKPa)
{
    if (!isPositive(freqHz) || !isPositive(pressureKPa)) return 0.0;
    if (!(humidityPct >= 0.0) || !(humidityPct <= 100.0)) return 0.0;
    const double T = tempC + 273.15;
    if (!isPositive(T)) return 0.0;

    const double T0  = 293.15;     // 基準温度 [K]
    const double T01 = 273.16;     // 水の三重点 [K]
    const double p   = pressureKPa / 101.325;   // 基準気圧との比
    const double tr  = T / T0;

    // 水蒸気のモル濃度 h [%]
    const double psat = std::pow(10.0,
        -6.8346 * std::pow(T01 / T, 1.261) + 4.6151);
    const double h = humidityPct * psat / p;

    // 酸素・窒素の緩和周波数 [Hz]
    const double frO = p * (24.0 + 4.04e4 * h * (0.02 + h) / (0.391 + h));
    const double frN = p * std::pow(tr, -0.5)
        * (9.0 + 280.0 * h
                 * std::exp(-4.170 * (std::pow(tr, -1.0 / 3.0) - 1.0)));

    const double f2 = freqHz * freqHz;
    const double relax = std::pow(tr, -2.5)
        * (0.01275 * std::exp(-2239.1 / T) / (frO + f2 / frO)
           + 0.1068 * std::exp(-3352.0 / T) / (frN + f2 / frN));
    return 8.686 * f2 * (1.84e-11 / p * std::sqrt(tr) + relax);
}

// ── 地面効果 (ISO 9613-2:1996 表 3) ─────────────────────────────────────────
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

// ── 気象補正 (ISO 9613-2:1996 §8) ───────────────────────────────────────────
double meteorologicalCorrection(double srcHeightM, double recvHeightM,
                                double distM, double c0Db)
{
    if (!isPositive(distM) || !isPositive(c0Db)
        || !isHeight(srcHeightM) || !isHeight(recvHeightM))
        return 0.0;
    const double near10 = 10.0 * (srcHeightM + recvHeightM);
    return distM > near10 ? c0Db * (1.0 - near10 / distM) : 0.0;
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
        const PredictionResult r = predictLevel(one, recvDistM, recvHeightM);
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

PredictionResult predictSpectrum(const SiteModel &m, double recvDistM,
                                 double recvHeightM)
{
    PredictionResult out = predictSpectrumTotal(m, recvDistM, recvHeightM);
    if (!out.valid) return out;
    // ある項の効き目 = その項だけを外したときの合計との差
    const auto effect = [&](bool SiteModel::*term) {
        if (!(m.*term)) return 0.0;
        SiteModel without = m;
        without.*term = false;
        return predictSpectrumTotal(without, recvDistM, recvHeightM).levelDb
               - out.levelDb;
    };
    out.aBarDb = effect(&SiteModel::barrierEnabled);
    out.aAtmDb = effect(&SiteModel::airEnabled);
    out.aGrDb  = effect(&SiteModel::groundEnabled);
    return out;
}

} // namespace

PredictionResult predictLevel(const SiteModel &m, double recvDistM,
                              double recvHeightM)
{
    if (m.spectrumEnabled) return predictSpectrum(m, recvDistM, recvHeightM);
    PredictionResult r;
    if (!isPositive(recvDistM) || !isPositive(m.refDistM)) return r;

    r.valid = true;
    if (m.divergenceEnabled)
        r.aDivDb = divergenceRelative(recvDistM, m.refDistM, m.lineSource);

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

    if (m.airEnabled) {
        const double alpha = airAbsorptionDbPerM(m.evalFreqHz, m.airTempC,
                                                 m.airHumidityPct);
        if (!(alpha > 0.0)) return PredictionResult();
        r.aAtmDb = alpha * (recvDistM - m.refDistM);
    }
    if (m.groundEnabled) {
        const GroundResult g = groundEffect(nearestGroundBand(m.evalFreqHz),
                                            m.srcHeightM, recvHeightM,
                                            recvDistM, m.groundFactor);
        if (!g.valid) return PredictionResult();
        r.aGrDb = g.totalDb;
        if (r.aBarDb > 0.0 && r.aGrDb > 0.0) {
            r.aBarDb -= r.aGrDb;
            if (r.aBarDb < 0.0) r.aBarDb = 0.0;
        }
    }
    if (m.metEnabled)
        r.cMetDb = meteorologicalCorrection(m.srcHeightM, recvHeightM,
                                            recvDistM, m.metC0Db);

    r.levelDb = m.refLevelDb - r.aDivDb - r.aBarDb;
    r.levelDb -= r.aAtmDb + r.aGrDb + r.cMetDb;
    return r;
}

double distanceForLevel(const SiteModel &m, double targetDb,
                        double recvHeightM, double dMinM, double dMaxM)
{
    if (!isPositive(dMinM) || !isPositive(dMaxM) || !(dMinM < dMaxM))
        return 0.0;

    const PredictionResult lo = predictLevel(m, dMinM, recvHeightM);
    const PredictionResult hi = predictLevel(m, dMaxM, recvHeightM);
    if (!lo.valid || !hi.valid) return 0.0;
    // 両端で target を挟めなければ解を作らない
    if (lo.levelDb < targetDb || hi.levelDb > targetDb) return 0.0;

    double a = dMinM, b = dMaxM;
    for (int i = 0; i < 80; ++i) {
        const double mid = 0.5 * (a + b);
        const PredictionResult p = predictLevel(m, mid, recvHeightM);
        if (!p.valid) return 0.0;
        if (p.levelDb >= targetDb) a = mid;
        else                       b = mid;
    }
    return 0.5 * (a + b);
}

} // namespace outdoor
} // namespace acoustics
} // namespace ofd
