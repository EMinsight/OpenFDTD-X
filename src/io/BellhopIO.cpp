// BellhopIO.cpp
#include "BellhopIO.h"
#include "BeamPatternCsv.h"
#include "../core/Project.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTextStream>
#include <algorithm>
#include <cmath>

using namespace ofd;

// .ofd 系と同じ簡潔な数値表記 (指数の冗長なゼロを出さない)
static QString num(double v) { return QString::number(v, 'g', 10); }

QString BellhopIO::caseName(const Project &p)
{
    const QString path = p.filePath();
    return path.isEmpty() ? QStringLiteral("project")
                          : QFileInfo(path).completeBaseName();
}

namespace {

// 地形断面を距離昇順・単調増加に整える (BELLHOP は単調増加を要求し、
// そうでなければ実行時エラーになる)。距離が重複する点は後勝ちで潰す。
QVector<BathyPoint> cleanBathymetry(const QVector<BathyPoint> &in)
{
    QVector<BathyPoint> b = in;
    std::sort(b.begin(), b.end(), [](const BathyPoint &a, const BathyPoint &c) {
        return a.range_km < c.range_km;
    });
    QVector<BathyPoint> out;
    for (const BathyPoint &q : b) {
        if (!std::isfinite(q.range_km) || !std::isfinite(q.depth_m)) continue;
        if (q.depth_m <= 0.0) continue;   // 陸域・欠測は落とす
        if (!out.isEmpty() && out.last().range_km >= q.range_km)
            out.last() = q;
        else
            out.push_back(q);
    }
    return out;
}

// 3D の地形 (.bty)。x = 伝搬方位、y = その右向き [km]、値は水深 [m]。
// まわりの地形があればそれを、無ければ断面を y 方向へ一様に延ばして使う。
// 射線の箱の外まで届くよう、端の値をそのまま外へ延ばす。どちらも無ければ空
QString planBtyText(const UnderwaterOpts &u)
{
    const double need = 1.05 * (u.rangeMax_km + 1.0);
    QVector<double> xs, ys;
    QVector<QVector<double>> rows;          // rows[iy][ix]
    if (u.bathyPlan.isValid()) {
        const int n = u.bathyPlan.n;
        const bool pad = u.bathyPlan.half_km < need;
        for (int i = 0; i < n; ++i) xs.push_back(u.bathyPlan.half_km * (2.0 * i / (n - 1) - 1.0));
        for (int iy = 0; iy < n; ++iy) {
            QVector<double> r = u.bathyPlan.depth_m.mid(qsizetype(iy) * n, n);
            if (pad) { r.prepend(r.first()); r.push_back(r.last()); }
            rows.push_back(r);
        }
        if (pad) {
            xs.prepend(-need);
            xs.push_back(need);
            rows.prepend(rows.first());
            rows.push_back(rows.last());
        }
        ys = xs;
    } else {
        const QVector<BathyPoint> b = cleanBathymetry(u.bathymetry);
        if (b.size() < 2) return QString();
        QVector<double> r{ b.first().depth_m };
        xs.push_back(-need);
        for (const BathyPoint &q : b) {
            if (q.range_km <= xs.last()) continue;
            xs.push_back(q.range_km);
            r.push_back(q.depth_m);
        }
        if (xs.last() < need) { xs.push_back(need); r.push_back(r.last()); }
        ys = { -need, need };
        rows = { r, r };
    }
    QString text;
    QTextStream out(&text);
    const auto line = [&out](const QVector<double> &v) {
        for (qsizetype i = 0; i < v.size(); ++i) out << (i ? " " : "") << num(v[i]);
        out << "\n";
    };
    out << "'R'\n" << xs.size() << "\n";
    line(xs);
    out << ys.size() << "\n";
    line(ys);
    for (const QVector<double> &r : rows) line(r);
    return text;
}

// RunType 1 文字目 (BELLHOP: R=レイ / E=固有線 / C=コヒーレント TL /
// S=セミコヒーレント / I=インコヒーレント / A=到達時間 ASCII)
char runTypeChar(const QString &mode)
{
    if (mode == QLatin1String("ray"))          return 'R';
    if (mode == QLatin1String("eigenray"))     return 'E';
    if (mode == QLatin1String("incoherent"))   return 'I';
    if (mode == QLatin1String("semicoherent")) return 'S';
    if (mode == QLatin1String("arrivals"))     return 'A';
    return 'C';   // coherent (既定)
}

// RunType 2 文字目 = ビーム種別。既定 'G' は bellhopcuda の
// src/module/runtype.hpp Validate() が未指定時に入れる値と同じなので、
// 従来 (1 文字だけ書いていた頃) と挙動が変わらない。
char beamTypeChar(const QString &type)
{
    if (type == QLatin1String("gaussian"))     return 'B';  // 幾何ガウシアン
    if (type == QLatin1String("hat"))          return 'g';  // 幾何 hat (レイ中心)
    if (type == QLatin1String("cartesian"))    return 'C';  // Cerveny 直交
    if (type == QLatin1String("raycentered"))  return 'R';  // Cerveny レイ中心
    return 'G';   // geometric (幾何 hat / 直交座標) — 既定
}

} // namespace

QVector<BathyPoint> BellhopIO::track(const UnderwaterOpts &u) { return cleanBathymetry(u.bathymetry); }

int BellhopIO::propagation(const UnderwaterOpts &u)
{
    const char mode = runTypeChar(u.runMode);
    return mode == 'C' || mode == 'I' || mode == 'S' ? qBound(0, u.propagation, 2) : 0;
}

int BellhopIO::bearingCount(const UnderwaterOpts &u)
{
    return qBound(3, u.numBearings, 361) | 1;
}

int BellhopIO::bearingRays(const UnderwaterOpts &u)
{
    // 自動はカーネルの見積り (隣の射線との位相差) と同じ式で、下限は 1° 間隔。
    // 奇数にするのは、中央の 1 本を伝搬方位にちょうど乗せるため
    const double n = u.numBearingRays > 0
        ? double(u.numBearingRays)
        : std::max(360.0, 0.1 * u.rangeMax_km * 1000.0 * u.sonarFreq_kHz * 1000.0 / 1500.0);
    return int(std::min(n, 1.0e6)) | 1;
}

int BellhopIO::elevationRays(const UnderwaterOpts &u)
{
    if (u.numRays > 0) return u.numRays;
    const double r = std::max(1.0, u.rangeMax_km * 1000.0);
    const double byPhase = 0.3 * r * u.sonarFreq_kHz * 1000.0 / 1500.0;
    const double byDepth = 3.14159265358979323846 / std::atan(bottomDepth(u) / (10.0 * r));
    return int(std::min(1.0e8, std::max({ 300.0, byPhase, byDepth })));
}

// ── 設定 → .env の値 ───────────────────────────────────────────────────────
// いずれも「既定値のままなら従来の .env と 1 バイトも変わらない」ように
// 既定を選んである (絶対規則 2)。

double BellhopIO::surfaceSigma(const UnderwaterOpts &u)
{
    // 鏡面として扱う (既定) なら粗さ無し。Bragg 散乱を選んだときだけ、
    // 有義波高から RMS 粗さ σ = Hs/4 (レイリー海面) を作る。
    if (u.surfSpecular || !u.surfBragg) return 0.0;
    if (!(u.waveHeight_m > 0.0)) return 0.0;
    if (surfaceShaped(u)) return acoustics::sea::make(seaState(u)).residual_m;
    return u.waveHeight_m / 4.0;
}

// ── 海面の形 (.ati) ─────────────────────────────────────────────────────────
bool BellhopIO::surfaceShaped(const UnderwaterOpts &u)
{
    return u.surfShape && u.waveHeight_m > 0.0 && propagation(u) == 0 && u.rangeMax_km > 0.0;
}

double BellhopIO::shortestWave(const UnderwaterOpts &u)
{
    // 点の数は、指定したときで 4 万まで、自動では 8000 まで
    if (u.waveShortest_m > 0.0) return std::max(u.waveShortest_m, 0.2 * (u.rangeMax_km + 1.0));
    // 波長の 10 倍より短い波は、音から見て面として扱えない
    return std::max(10.0 * 1500.0 / std::max(1.0, u.sonarFreq_kHz * 1000.0), u.rangeMax_km);
}

acoustics::sea::State BellhopIO::seaState(const UnderwaterOpts &u)
{
    acoustics::sea::State s;
    s.height_m = u.waveHeight_m;
    s.swell_m = std::max(0.0, u.swellLength_m);
    s.shortest_m = shortestWave(u);
    s.seed = unsigned(std::max(0, u.waveSeed));
    return s;
}

QVector<BathyPoint> BellhopIO::surfaceTrack(const UnderwaterOpts &u)
{
    if (!surfaceShaped(u)) return {};
    const acoustics::sea::State s = seaState(u);
    // 画面の表示のたびに呼ばれるので、同じ条件なら前の結果を使う (GUI のスレッドだけから呼ぶ)
    struct Kept { acoustics::sea::State state; double range_km = -1.0; QVector<BathyPoint> track; };
    static Kept kept;
    if (kept.range_km == u.rangeMax_km && kept.state.height_m == s.height_m && kept.state.swell_m == s.swell_m
        && kept.state.shortest_m == s.shortest_m && kept.state.seed == s.seed) return kept.track;
    const acoustics::sea::Surface sea = acoustics::sea::make(s);
    // 計算の範囲 (RBOX) は rangeMax より 1 km 先まで
    const double end = (u.rangeMax_km + 1.0) * 1000.0;
    const double length = s.swell_m > 0.0 ? s.swell_m / 4.0 : s.shortest_m;
    const int n = int(qBound(2.0, std::ceil(end / (length / 8.0)), 200000.0));
    QVector<BathyPoint> out;
    out.reserve(n + 1);
    for (int i = 0; i <= n; ++i) {
        const double r = end * i / n;
        out.push_back({ r / 1000.0, -sea.at(r) });
    }
    kept = { s, u.rangeMax_km, out };
    return out;
}

double BellhopIO::surfaceCrest(const UnderwaterOpts &u)
{
    double h = 0.0;
    for (const BathyPoint &p : surfaceTrack(u)) h = std::max(h, -p.depth_m);
    return h;
}

QString BellhopIO::atiText(const UnderwaterOpts &u)
{
    const QVector<BathyPoint> track = surfaceTrack(u);
    if (track.isEmpty()) return QString();
    QString text;
    QTextStream out(&text);
    // 'C' = 曲線補間。波の山と谷での音の集まり・広がりは面の曲がりで決まり、直線の継ぎ足しでは出ない
    out << "'C'\n" << track.size() << "\n";
    for (const BathyPoint &p : track) out << num(p.range_km) << " " << num(p.depth_m) << "\n";
    return text;
}

double BellhopIO::bottomDepth(const UnderwaterOpts &u)
{
    // envText と同じ規則: SSP が 2 点未満なら等速 100 m の既定プロファイル、
    // 地形断面がそれより深ければそこまで延ばす。
    double d = (u.ssp.size() >= 2) ? u.ssp.last().depth_m : 100.0;
    if (!(d > 0.0)) d = 100.0;
    for (const BathyPoint &q : u.bathymetry)
        if (std::isfinite(q.depth_m) && q.depth_m > d) d = q.depth_m;
    if (propagation(u) > 0 && u.bathyPlan.isValid())
        for (const double q : u.bathyPlan.depth_m)
            if (std::isfinite(q) && q > d) d = q;
    return d;
}

double BellhopIO::sourceDepth(const UnderwaterOpts &u)
{
    const double bottom = bottomDepth(u);
    return (u.srcDepth_m > 0.0)
               ? std::min(u.srcDepth_m, bottom - 1.0)
               : std::min(std::max(1.0, bottom * 0.1), bottom - 1.0);
}

bool BellhopIO::patternEnabled(const UnderwaterOpts &u)
{
    // 計測パターンを取り込んでいるときは形が表で決まるので、
    // 指向性の種別やビーム幅 (閉形式の引数) は問わない。
    return u.sbpPattern && (!u.sbpMeasured.isEmpty()
                            || (u.sonarDir != 0 && u.beamWidth_deg > 0.0));
}

dir::Shape BellhopIO::patternShape(const UnderwaterOpts &u)
{
    // 指向性 = ガウス開口、アレイ = 一様励振の直線開口、円形ピストン = エアリー
    if (u.sonarDir == 1) return dir::Shape::Gaussian;
    if (u.sonarDir == 2) return dir::Shape::LineAperture;
    if (u.sonarDir == 3) return dir::Shape::CircularPiston;
    return dir::Shape::Uniform;
}

void BellhopIO::beamAngles(const UnderwaterOpts &u, double *a1, double *a2)
{
    double lo = u.angleMin_deg, hi = u.angleMax_deg;
    // .sbp を渡すときは扇を絞らない。主ローブの外 (サイドローブ・裾) も
    // 射出したうえでパターンの重みを掛けるのが本来の指向性で、扇で切ると
    // その外側が完全に消えてしまう。
    if (!patternEnabled(u) && u.sonarDir != 0 && u.beamWidth_deg > 0.0) {
        // 指向性 / アレイ: 水平 (0°) を中心に ±ビーム幅/2 で扇を絞る。
        // 既存の射出角範囲との積 (どちらか狭い方) を採る。
        const double half = 0.5 * u.beamWidth_deg;
        lo = std::max(lo, -half);
        hi = std::min(hi,  half);
        if (!(hi > lo)) { lo = -half; hi = half; }   // 交差が空なら扇そのもの
    }
    if (a1) *a1 = lo;
    if (a2) *a2 = hi;
}

QString BellhopIO::sbpText(const Project &p) { return sbpText(p.underwater()); }
QString BellhopIO::btyText(const Project &p) { return btyText(p.underwater()); }
QString BellhopIO::envText(const Project &p) { return envText(p.underwater()); }

QString BellhopIO::sbpText(const UnderwaterOpts &u)
{
    if (!patternEnabled(u)) return QString();

    // 表は射出角の扇を必ず内側に含める幅にする。BELLHOP は表の外を
    // 参照しない造りだが、端で外挿されるより端点を持っている方が確実。
    double a1 = 0.0, a2 = 0.0;
    beamAngles(u, &a1, &a2);
    const double lo = std::min(-90.0, std::min(a1, a2));
    const double hi = std::max( 90.0, std::max(a1, a2));

    // 計測パターンがあれば閉形式より優先する。**計測値は間引かず、
    // 角度もこちらで足さない** — 表の形をそのまま渡すのが取り込みの意味。
    if (!u.sbpMeasured.isEmpty()) {
        const QVector<BeamPatternPoint> pts =
            beamcsv::clampToFloor(u.sbpMeasured, u.sbpFloor_dB);
        QString text;
        QTextStream out(&text);
        out << pts.size() << "\t! NSBPPts — measured pattern";
        if (!u.sbpSource.isEmpty()) out << " (" << u.sbpSource << ")";
        out << ", peak normalised to 0 dB\n";
        for (const BeamPatternPoint &b : pts)
            out << num(b.angle_deg) << " " << num(b.level_dB) << "\n";
        return text;
    }

    const dir::Shape shape = patternShape(u);
    const int n = dir::recommendedPoints(u.beamWidth_deg, hi - lo);
    const dir::Pattern pat =
        dir::sample(shape, u.beamWidth_deg, lo, hi, n, u.sbpFloor_dB);
    if (!pat.valid()) return QString();

    QString text;
    QTextStream out(&text);
    // 1 行目 = 点数。'!' 以降は註釈 (LDIFile が行末まで読み飛ばす)。
    out << pat.angle_deg.size() << "\t! NSBPPts — "
        << (shape == dir::Shape::Gaussian         ? "gaussian aperture"
            : shape == dir::Shape::CircularPiston ? "uniform circular piston"
                                          : "uniform line aperture")
        << ", -3 dB width " << num(u.beamWidth_deg) << " deg\n";
    // 以降 NSBPPts 行 = 角度 [deg] と相対レベル [dB]。
    // **dB は 10^(dB/20) で振幅に戻される** (bellhopcuda module/sbp.hpp の
    // Preprocess)。表の間は振幅で線形補間される (src/trace.hpp)。
    for (std::size_t i = 0; i < pat.angle_deg.size(); ++i)
        out << num(pat.angle_deg[i]) << " " << num(pat.db[i]) << "\n";
    return text;
}

QString BellhopIO::sspOption(const UnderwaterOpts &u)
{
    // C = SSP 区分線形, V = 海面は真空 (完全反射) / F = 反射係数の表 (.trc), W = 減衰は dB/波長。
    // 4 文字目 'T' で Thorp の体積吸収が加わる (BELLHOP の SSPOPT)。
    // 距離で変わる音速は 1 文字目が Q (距離 × 深さの表) か H (3 次元の格子)、値は .ssp から。
    QString top = surfaceSigma(u) > 0.0 ? QStringLiteral("CFW") : QStringLiteral("CVW");
    if (sspField(u).isValid()) top[0] = QLatin1Char(propagation(u) > 0 ? 'H' : 'Q');
    if (surfaceShaped(u)) return top + (u.tlAbsorb ? QStringLiteral("T~") : QStringLiteral(" ~"));
    return u.tlAbsorb ? top + QLatin1Char('T') : top;
}

// kσ — 海面の音速は、SSP が 2 点未満なら envText の既定と同じ 1500 m/s
static double surfaceRoughness(const UnderwaterOpts &u)
{
    double c = 1500.0, top = 1.0e300;
    if (u.ssp.size() >= 2)
        for (const SSPPoint &s : u.ssp)
            if (s.depth_m < top) { top = s.depth_m; c = s.c_mps; }
    const double sigma = BellhopIO::surfaceSigma(u);
    return c > 0.0 ? 2.0 * 3.14159265358979323846 * u.sonarFreq_kHz * 1000.0 / c * sigma : 0.0;
}

double BellhopIO::surfaceReflection(const UnderwaterOpts &u, double grazing_deg)
{
    const double g = surfaceRoughness(u) * std::sin(grazing_deg * 3.14159265358979323846 / 180.0);
    return std::exp(-2.0 * g * g);
}

QString BellhopIO::trcText(const UnderwaterOpts &u)
{
    if (!(surfaceSigma(u) > 0.0)) return QString();
    // カーネルは表の間を直線で補う。kσ sin θ が 0.02 ずつ増える角度に置くと、直線との差は
    // 2e-4 以下になる。kσ sin θ = 4 (反射 1e-14) から先は 90° までまとめてよい
    const double g = std::max(surfaceRoughness(u), 1e-9);
    const double step = std::min(0.02 / g, 1.0 / 180.0);
    QString rows;
    QTextStream out(&rows);
    int n = 0;
    const auto row = [&](double deg) {
        out << num(deg) << " " << num(surfaceReflection(u, deg)) << " 180\n";      // 圧力が逆向きになる
        ++n;
    };
    for (int i = 0; i * step < 1.0 && (i - 1) * step * g < 4.0; ++i)
        row(std::asin(i * step) * 180.0 / 3.14159265358979323846);
    row(90.0);
    out.flush();
    return QStringLiteral("%1\t! NTHETA — rough surface, RMS height %2 m, %3 Hz: angle (deg), |R|, phase (deg)\n")
               .arg(QString::number(n), num(surfaceSigma(u)), num(u.sonarFreq_kHz * 1000.0)) + rows;
}

bool BellhopIO::writeCase(const UnderwaterOpts &u, const QString &dir, const QString &base,
                          const Receiver *rx, bool removeStale, QString *err, QStringList *log)
{
    const auto write = [&](const QString &ext, const QString &text) {
        QFile f(QDir(dir).filePath(base + ext));
        const QByteArray data = text.toUtf8();
        if (f.open(QIODevice::WriteOnly | QIODevice::Text) && f.write(data) == data.size() && f.flush()) return true;
        if (err) *err = QStringLiteral("cannot write %1: %2").arg(ext, f.errorString());
        return false;
    };
    if (!write(QStringLiteral(".env"), envText(u, rx))) return false;
    const struct { const char *ext; QString text; const char *what; } side[] = {
        { ".bty", btyText(u), "bathymetry" },
        { ".sbp", sbpText(u), "source beam pattern" },
        { ".trc", trcText(u), "sea-surface reflection" },
        { ".ssp", sspText(u), "range-dependent sound speed" },
        { ".ati", atiText(u), "sea-surface shape" },
    };
    for (const auto &s : side) {
        const QString ext = QLatin1String(s.ext);
        if (s.text.isEmpty()) {
            // 前回の残骸を消す (残っていると、次に設定を外した実行で紛らわしい)
            if (removeStale) QFile::remove(QDir(dir).filePath(base + ext));
            continue;
        }
        if (!write(ext, s.text)) return false;
        if (!log) continue;
        const QStringList lines = s.text.split('\n');
        QString count = lines.value(0).section('\t', 0, 0);
        if (ext == QLatin1String(".ati")) count = lines.value(1);
        if (ext == QLatin1String(".bty")) {
            count = lines.value(1);
            if (propagation(u) > 0) count += QStringLiteral(" x ") + lines.value(3);
        }
        if (ext == QLatin1String(".ssp")) {
            const SspField f = sspField(u);
            count = QStringLiteral("%1 profiles x %2").arg(f.range_km.size()).arg(f.depth_m.size());
        }
        *log << QStringLiteral("%1: %2 (%3 points)").arg(QLatin1String(s.what), base + ext, count);
    }
    return true;
}

// 深さの昇順に整え、同じ深さは後の値を採った断面
static QVector<SSPPoint> cleanProfile(QVector<SSPPoint> p)
{
    std::stable_sort(p.begin(), p.end(), [](const SSPPoint &a, const SSPPoint &b) { return a.depth_m < b.depth_m; });
    QVector<SSPPoint> out;
    for (const SSPPoint &s : p) {
        if (!std::isfinite(s.depth_m) || !(s.depth_m >= 0.0) || !std::isfinite(s.c_mps) || !(s.c_mps > 0.0)) continue;
        if (!out.isEmpty() && s.depth_m - out.last().depth_m < 1e-3) out.last().c_mps = s.c_mps;
        else out.push_back(s);
    }
    return out;
}

static double speedAt(const QVector<SSPPoint> &p, double z)
{
    if (z <= p.first().depth_m) return p.first().c_mps;
    for (qsizetype i = 1; i < p.size(); ++i)
        if (z <= p[i].depth_m)
            return p[i - 1].c_mps + (p[i].c_mps - p[i - 1].c_mps)
                                        * (z - p[i - 1].depth_m) / (p[i].depth_m - p[i - 1].depth_m);
    return p.last().c_mps;
}

BellhopIO::SspField BellhopIO::sspField(const UnderwaterOpts &u)
{
    SspField f;
    QVector<SspSection> s;
    for (const SspSection &q : u.sspSections) {
        const QVector<SSPPoint> p = cleanProfile(q.points);
        if (std::isfinite(q.range_km) && q.range_km > 0.0 && !p.isEmpty()) s.push_back({ q.range_km, p });
    }
    if (s.isEmpty()) return f;
    std::stable_sort(s.begin(), s.end(), [](const SspSection &a, const SspSection &b) { return a.range_km < b.range_km; });
    QVector<SSPPoint> first = cleanProfile(u.ssp);
    if (first.size() < 2) first = { { 0.0, 1500.0 }, { 100.0, 1500.0 } };      // envText の既定と同じ
    s.prepend({ 0.0, first });

    const double bottom = bottomDepth(u);
    QVector<double> z{ 0.0, bottom };
    for (const SspSection &q : s)
        for (const SSPPoint &p : q.points)
            if (p.depth_m > 1e-3 && p.depth_m < bottom - 1e-3) z.push_back(p.depth_m);
    std::sort(z.begin(), z.end());
    for (const double d : z)
        if (f.depth_m.isEmpty() || d - f.depth_m.last() >= 1e-3) f.depth_m.push_back(d);
    f.depth_m.last() = bottom;
    if (const double crest = surfaceCrest(u); crest > 0.0) f.depth_m.prepend(-crest);     // 波の山まで
    for (const SspSection &q : s) {
        // 同じ距離が 2 つあれば後のほうを採る。1 m より近い距離は同じとみなす
        if (!f.range_km.isEmpty() && q.range_km - f.range_km.last() < 1e-3) {
            f.c_mps.resize(f.c_mps.size() - f.depth_m.size());
            f.range_km.removeLast();
        }
        f.range_km.push_back(f.range_km.isEmpty() ? 0.0 : q.range_km);
        for (const double d : f.depth_m) f.c_mps.push_back(speedAt(q.points, d));
    }
    return f;
}

QString BellhopIO::sspText(const UnderwaterOpts &u)
{
    const SspField f = sspField(u);
    if (!f.isValid()) return QString();
    // カーネルは表の外へ出た射線で止まる。後ろ向きに返る射線もあるので、計算する範囲より
    // 先まで両側に同じ値を延ばす
    const double need = 2.0 * (u.rangeMax_km + 1.0) + f.range_km.last();
    QVector<double> x{ -need };
    x += f.range_km;
    x.push_back(need);
    const auto column = [&](qsizetype i) { return qBound(qsizetype(0), i - 1, f.range_km.size() - 1); };
    QString text;
    QTextStream out(&text);
    const auto line = [&out](const QVector<double> &v) {
        for (qsizetype i = 0; i < v.size(); ++i) out << (i ? " " : "") << num(v[i]);
        out << "\n";
    };
    const bool grid = propagation(u) > 0;
    out << x.size() << "\t! ranges (km), then the sound speed (m/s): one line per depth\n";
    line(x);
    if (grid) {
        // 横方向には一様とみなす
        out << "2\n";
        line({ -need, need });
        out << f.depth_m.size() << "\n";
        line(f.depth_m);
    }
    for (qsizetype iz = 0; iz < f.depth_m.size(); ++iz) {
        QVector<double> row;
        for (qsizetype i = 0; i < x.size(); ++i) row.push_back(f.at(column(i), iz));
        line(row);
        if (grid) line(row);
    }
    return text;
}

QString BellhopIO::btyText(const UnderwaterOpts &u)
{
    if (propagation(u) > 0) return planBtyText(u);
    const QVector<BathyPoint> b = cleanBathymetry(u.bathymetry);
    if (b.size() < 2) return QString();

    QString text;
    QTextStream out(&text);
    // 補間種別 'L' = 区分線形。曲線補間 'C' は点が疎だと法線が暴れるので使わない。
    out << "'L'\n";
    out << b.size() << "\n";
    for (const BathyPoint &q : b)
        out << num(q.range_km) << " " << num(q.depth_m) << "\n";
    return text;
}

QString BellhopIO::envText(const UnderwaterOpts &u, const Receiver *rx)
{
    // ── SSP: 深度昇順に整列。2 点未満なら等速 1500 m/s の既定プロファイル ──
    QVector<SSPPoint> ssp = u.ssp;
    std::sort(ssp.begin(), ssp.end(),
              [](const SSPPoint &a, const SSPPoint &b) {
                  return a.depth_m < b.depth_m;
              });
    if (ssp.size() < 2) {
        ssp = { { 0.0, 1500.0 }, { 100.0, 1500.0 } };
    }
    if (ssp.first().depth_m > 0.0) {
        // BELLHOP は海面 (0 m) からのプロファイルを要求する
        ssp.prepend({ 0.0, ssp.first().c_mps });
    }
    if (const double crest = surfaceCrest(u); crest > 0.0) ssp.prepend({ -crest, ssp.first().c_mps });

    // ── 海底地形 (.bty)。BELLHOP は「地形が SSP より深い」とエラーにするので
    //    (bellhopcuda src/module/boundary.hpp: "Bathymetry drops below the
    //    sound speed profile")、断面の最深点まで SSP を末尾の音速で延長する ──
    const QVector<BathyPoint> bathy = cleanBathymetry(u.bathymetry);
    const int dims = propagation(u);
    const bool useBty = bathy.size() >= 2 || (dims > 0 && u.bathyPlan.isValid());
    // **底の深さと音源深度は純関数に出してある** (bottomDepth / sourceDepth)。
    // 3D シーンの海がここと同じ値を使うためで、片方だけ直すと画面と .env が
    // 食い違う (selftest がこの一致を判定している)。
    const double bottomDepth = BellhopIO::bottomDepth(u);
    if (useBty && bottomDepth > ssp.last().depth_m)
        ssp.push_back({ bottomDepth, ssp.last().c_mps });

    // 距離で変わるときは、.ssp と同じ深さの並びにする (音速は .ssp の値で上書きされる)
    const SspField field = sspField(u);
    if (field.isValid()) {
        ssp.clear();
        for (qsizetype i = 0; i < field.depth_m.size(); ++i) ssp.push_back({ field.depth_m[i], field.at(0, i) });
    }

    // ── 音源深度: 既定 0 なら従来どおり自動 (最大深度の 10%、1 m 以上・底より上) ──
    const double srcDepth = BellhopIO::sourceDepth(u);

    QString text;
    QTextStream out(&text);

    out << "'OpenFDTD-X underwater (" << u.bottomType << " bottom)'\t! TITLE\n";
    out << num(u.sonarFreq_kHz * 1000.0) << "\t\t\t! FREQ (Hz)\n";
    out << "1\t\t\t! NMEDIA\n";
    out << "'" << sspOption(u) << "'\t\t\t! SSPOPT (" << (field.isValid() ? "range-dependent" : "C-linear")
        << (surfaceSigma(u) > 0.0 ? ", surface reflection table, dB/wavelength" : ", vacuum surface, dB/wavelength")
        << (surfaceShaped(u) ? ", altimetry file" : "")
        << (u.tlAbsorb ? ", Thorp volume attenuation" : "") << ")\n";
    // SIGMA = 海面の RMS 粗さ [m] (有義波高から。既定は鏡面 = 0)。bellhopcxx は読み捨てるので、
    // 効くのは .trc のほう。ほかの BELLHOP 系の入力と見比べられるように値は書いておく
    // 0 は "0.0" と書く — 従来の .env と 1 バイトも変えないため (絶対規則 2)
    const double sigma = surfaceSigma(u);
    out << "0 " << (sigma > 0.0 ? num(sigma) : QStringLiteral("0.0"))
        << " " << num(bottomDepth)
        << "\t\t! NMESH, SIGMA, DEPTH of bottom (m)\n";
    for (const SSPPoint &s : ssp)
        out << num(s.depth_m) << " " << num(s.c_mps) << " /\n";

    // 底面: 音響半無限層 ('A')。2 文字目 '~' は BTYFIL (.bty) を読ませる指示で、
    // これが無いと .bty があっても黙って無視され平坦海底になる
    // (bellhopcuda src/module/boundary.hpp の IsFile(): '~' または '*')。
    // 減衰は UnderwaterOpts::bottomAlpha_dBlambda [dB/λ] (SSPOPT 3 文字目 'W'
    // = dB/wavelength と整合)。既定 0.5 は砂〜シルト底の代表値 (従来の
    // ハードコード値 — 既定なら .env はバイト一致)。密度は kg/m^3 → g/cm^3。
    out << (useBty ? "'A~' 0.0\n" : "'A' 0.0\n");
    out << num(bottomDepth) << " " << num(u.bottomC_mps) << " 0.0 "
        << num(u.bottomRho_kgm3 / 1000.0) << " "
        << num(u.bottomAlpha_dBlambda) << " /\n";

    // 音源・受波器・距離レンジ
    if (dims > 0)
        out << "1\t\t\t! NSX\n0.0 /\t\t\t! SX (km)\n"
               "1\t\t\t! NSY\n0.0 /\t\t\t! SY (km)\n";
    out << "1\t\t\t! NSD\n";
    out << num(srcDepth) << " /\t\t\t! SD (m)\n";
    if (rx) {
        out << "1\t\t\t! NRD\n" << num(rx->depth_m) << " /\t\t\t! RD (m)\n"
            << "1\t\t\t! NR\n" << num(rx->range_km) << " /\t\t\t! R (km)\n";
    } else {
        out << num(u.numRcvDepth) << "\t\t\t! NRD\n";
        out << "0.0 " << num(bottomDepth) << " /\t\t! RD (m)\n";
        out << num(u.numRcvRange) << "\t\t\t! NR\n";
    }
    // 受波器距離の下限 (既定 0 = 従来どおり) と上限
    if (!rx)
        out << (u.tlRangeMin_km > 0.0 ? num(u.tlRangeMin_km)
                                  : QStringLiteral("0.0"))
        << " " << num(u.rangeMax_km) << " /\t\t! R (km)\n";

    if (dims > 0) {
        const double half = qBound(1.0, u.bearingHalf_deg, 170.0);
        out << bearingCount(u) << "\t\t\t! NTHETA (receiver bearings)\n"
            << num(-half) << " " << num(half) << " /\t\t! THETA (degrees from the track)\n";
    }

    // RunType (1 文字目 = 計算モード, 2 文字目 = ビーム種別) と
    // ビーム本数・射出角。いずれも UnderwaterTab の設定から。
    // 3 文字目 '*' で <ケース名>.sbp (音源ビームパターン) を読ませる
    // (bellhopcuda src/module/sbp.hpp: SBPFlag = RunType[2])。
    // 4 文字目以降は空白のまま渡り、読み手が既定値で埋める
    // (src/util/ldio.hpp の Read(char*,7) が空白詰めする)。
    const bool sbp = patternEnabled(u);
    char beam = beamTypeChar(u.beamType);
    // 3D のカーネルに Cerveny ビームは無い。幾何ビームで解く
    const bool cerveny = beam == 'C' || beam == 'R';
    if (cerveny && dims == 2) beam = 'G';
    const char rt[4] = { runTypeChar(u.runMode), beam, sbp ? '*' : '\0', 0 };
    out << "'" << QString::fromLatin1(rt, sbp ? 3 : 2);
    if (dims > 0)       // 6 文字目 = 次元 (3 = 3D、2 = Nx2D)
        out << (sbp ? "  " : "   ") << (dims == 2 ? "3" : "2");
    out << "'\t\t\t! RunType, beam type\n";
    out << num(u.numRays) << "\t\t\t! NBEAMS (0 = auto)\n";
    double a1 = 0.0, a2 = 0.0;
    beamAngles(u, &a1, &a2);
    out << num(a1) << " " << num(a2) << " /\t\t! ALPHA1,2 (degrees)\n";
    const QString box = num(u.rangeMax_km + 1.0);
    if (dims > 0)
        out << (dims == 2 ? bearingRays(u) : bearingCount(u))
            << "\t\t\t! NBETA (ray bearings)\n-180 180 /\t\t! BETA (degrees)\n"
            << "0.0 " << box << " " << box << " " << num(bottomDepth + 100.0)
            << "\t! STEP (m), XBOX, YBOX (km), ZBOX (m)\n";
    else
        out << "0.0 " << num(bottomDepth + 100.0) << " " << box
            << "\t! STEP (m), ZBOX (m), RBOX (km)\n";
    // Cerveny ビームは幅と像の数の 2 行が要る (無いと読み取りで止まる)。
    // 値は BELLHOP の見本 (最小幅・標準の曲率、像 3、窓 5) と同じ
    if (cerveny && dims != 2 && runTypeChar(u.runMode) != 'R')
        out << "'MS' 1.0 100.0 0\t! beam width, curvature, epsilon, loop range (km)\n"
               "3 5 'P'\t\t\t! images, beam window, pressure\n";
    return text;
}
