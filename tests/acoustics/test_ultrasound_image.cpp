// test_ultrasound_image.cpp — 点散乱体の受信波形と画像 (UltrasoundImage)。
// 周波数の和で別に作った送受信ビーム (ArrayBeam) と点ごとに比べ、点の値は閉形式と比べる。
#include "acoustics/core/UltrasoundImage.h"
#include "test_common.h"

#include <cmath>
#include <vector>

using namespace ofd::acoustics::ultrasound;

namespace {

const double kPi = 3.14159265358979323846;

Medium tissue(double alpha = 0.0)
{
    Medium m = bioMedium(1).medium;
    m.alpha0_dBcmMHz = alpha;
    return m;
}

ArrayBeamInput probe(int elements = 48)
{
    ArrayBeamInput a;
    a.elements = elements;
    a.pitch_m = 0.15e-3;           // 半波長。素子の指向性がほぼ周波数によらない
    a.frequency_Hz = 5.0e6;
    a.bandwidth = 0.6;
    a.focus_m = 0.025;
    a.hanning = false;
    a.absorption = false;
    a.medium = tissue();
    return a;
}

// ArrayBeam が返す包絡線の、深さ range の値
double echoAt(const ArrayBeam &b, double range, double x, double z)
{
    const EchoEnvelope e = b.echo(range, x, z);
    const double at = (range - e.depth0_m) / e.step_m;
    if (!(at >= 0.0) || at + 1.0 >= double(e.amp.size())) return 0.0;
    const size_t i = size_t(at);
    return e.amp[i] + (at - double(i)) * (e.amp[i + 1] - e.amp[i]);
}

// 点 (x, z) だけを見る、2 x 2 の小さな画像の左上の値
double pixel(ImageInput in, double x, double z, const std::vector<Scatterer> &s)
{
    in.tgc = false;
    in.depth0_m = z;
    in.depth1_m = z + 1e-7;
    in.cols = 3;
    in.rows = 2;
    in.halfWidth_m = std::max(std::fabs(x), 1e-6);
    const UltrasoundImage im = formImage(in, s);
    if (!im.ok) return -1.0;
    return im.value(x < 0.0 ? 0 : x > 0.0 ? 2 : 1, 0);
}

// 走査線 1 本 (中央) の、深さ z の値
double line(ImageInput in, double range, const std::vector<Scatterer> &s)
{
    in.mode = ImageLines;
    in.tgc = false;
    in.halfWidth_m = in.array.pitch_m;
    in.depth0_m = range;
    in.depth1_m = range + 1e-7;
    in.cols = 3;
    in.rows = 2;
    const UltrasoundImage im = formImage(in, s);
    return im.ok ? im.value(1, 1) : -1.0;
}

// 扇形の端の走査線 (halfSector_deg の向き) の、距離 range の値
double edge(ImageInput in, double range, const std::vector<Scatterer> &s)
{
    in.tgc = false;
    in.sector = true;
    in.lines = 5;
    in.depth0_m = range;
    in.depth1_m = range + 1e-9;
    in.cols = 3;
    in.rows = 2;
    const UltrasoundImage im = formImage(in, s);
    return im.ok ? im.value(2, 0) : -1.0;
}

void againstBeam()
{
    // 1 つ目の設定の、焦点に置いた点で倍率を決め、ほかは全部その倍率のまま比べる
    const Scatterer at[] = { { 0.0, 0.025, 1 }, { 0.4e-3, 0.025, 1 }, { 1.1e-3, 0.0251, 1 },
                             { -0.7e-3, 0.0248, 1 }, { 0.2e-3, 0.0250, 1 }, { 2.5e-3, 0.0249, 1 },
                             { 0.3e-3, 0.0252, 1 } };
    const char *const names[] = { "focused", "plane transmit", "fixed receive focus", "convex", "strong absorption",
                                  "sector edge", "plane-wave compounding" };
    double unit = 0.0;
    for (int kind = 0; kind < 7; ++kind) {
        ImageInput in;
        in.array = probe();
        if (kind == 1) in.array.txFocus = false;
        if (kind == 2) { in.array.rxDynamic = false; in.array.focus_m = 0.020; }
        if (kind == 3) in.array.radius_m = 0.010;
        if (kind == 4) {
            in.array.absorption = true;
            in.array.medium = tissue(1.0);            // 中心周波数が 0.9 MHz 下がる
            in.array.medium.alphaExponent = 1.0;
        }
        ArrayBeamInput b = in.array;
        double ux = 0.0, uz = 1.0;
        if (kind == 5) {
            // 素子の指向性を中心周波数で代表させているので、斜めほど差が出る (比帯域 60 % で 1.7 %、
            // 30 % で 1.1 %)。帯域を狭くして、その近似を除いて比べる
            in.array.bandwidth = b.bandwidth = 0.1;
            in.halfSector_deg = b.steer_deg = 40.0;
            ux = std::sin(40.0 * kPi / 180.0);
            uz = std::cos(40.0 * kPi / 180.0);
        }
        if (kind == 6) {
            in.mode = ImagePlaneWave;
            in.angles = b.planeWaves = 7;
            in.array.planeMax_deg = b.planeMax_deg = 12.0;
        }
        const ArrayBeam beam(b);
        const double scale = unit * 0.6 / b.bandwidth;     // ArrayBeam のスペクトルの面積は帯域に比例
        double top = 0.0, worst = 0.0;
        for (const Scatterer &p : at) {
            const Scatterer s{ p.x_m * uz + p.z_m * ux, p.z_m * uz - p.x_m * ux, 1.0 };      // 走査線の向きへ回す
            const double e = echoAt(beam, 0.025, s.x_m, s.z_m);
            const double v = kind == 6 ? pixel(in, 0.0, 0.025, { s }) : kind == 5 ? edge(in, 0.025, { s })
                                                                                  : line(in, 0.025, { s });
            CHECK(v > 0.0);
            if (unit == 0.0) unit = v / e;
            top = std::max(top, e);
            worst = std::max(worst, std::fabs(v / (kind == 0 ? unit : scale) - e));
        }
        std::printf("  %s: worst difference %.4f of the peak\n", names[kind], worst / top);
        CHECK(worst < (kind == 4 ? 0.01 : 0.007) * top);
    }
}

void closedForms()
{
    // 点の上では、全部の組が同じ位相で重なる: (Σ w B)² (全素子)、Σ (w B)² (開口合成)
    ImageInput in;
    in.array = probe(32);
    in.array.hanning = true;
    in.array.absorption = true;
    in.array.medium = tissue(0.6);
    in.array.medium.alphaExponent = 1.0;
    const double x = 1.2e-3, z = 0.018;
    const ArrayBeam beam(in.array);
    const double a = attenuation_Np_per_m(in.array.medium, 5.0e6), k = 2.0 * kPi * 5.0e6 / in.array.medium.c;
    double one = 0.0, two = 0.0;
    for (const ArrayBeam::Element &e : beam.elements()) {
        const double d = std::hypot(x - e.x, z - e.z), sinB = std::fabs(x - e.x) / d, v = 0.5 * k * 0.15e-3 * sinB;
        const double g = e.w * (z / d) * (v > 0.0 ? std::sin(v) / v : 1.0) * std::exp(-a * d) / d;
        one += g;
        two += g * g;
    }
    // 吸収が周波数に比例するとき、パルスの帯域の中の平均の減り方 (ガウス形の積分)
    const double half = 0.5 * 0.6 * 5.0e6, drop = a / 5.0e6 * 2.0 * std::hypot(x, z);
    const double lift = std::exp(drop * drop * half * half / (4.0 * std::log(2.0)));
    const std::vector<Scatterer> s{ { x, z, 2.0 } };
    in.mode = ImageTfm;
    CHECK_NEAR(pixel(in, x, z, s) / (2.0 * lift * one * one), 1.0, 2e-3);
    in.mode = ImageSaft;
    CHECK_NEAR(pixel(in, x, z, s) / (2.0 * lift * two), 1.0, 2e-3);
    // 深さの補正
    in.mode = ImageTfm;
    in.cols = in.rows = 41;
    in.halfWidth_m = 2.0e-3;
    in.depth0_m = 0.017;
    in.depth1_m = 0.019;
    in.tgc = false;
    const UltrasoundImage plain = formImage(in, s);
    in.tgc = true;
    const UltrasoundImage comp = formImage(in, s);
    CHECK(plain.ok && comp.ok);
    CHECK_NEAR(comp.value(30, 24) / plain.value(30, 24), std::exp(2.0 * a * 0.0182), 1e-4);
    CHECK_NEAR(comp.value(30, 16) / plain.value(30, 16), std::exp(2.0 * a * 0.0178), 1e-4);
    in.mode = ImageLines;
    const UltrasoundImage swept = formImage(in, s);
    in.tgc = false;
    CHECK_NEAR(swept.value(30, 24) / formImage(in, s).value(30, 24), std::exp(2.0 * a * 0.0182), 2e-3);
    in.tgc = true;
    in.mode = ImageTfm;
    // 位置と、重ね合わせ
    const PointSpread p = measurePoint(plain, x, z, 1e-3);
    CHECK(p.ok && std::fabs(p.x_m - x) <= plain.dx_m && std::fabs(p.z_m - z) <= plain.dz_m);
    const std::vector<Scatterer> twoPoints{ { x, z, 2.0 }, { x, z, -2.0 } };
    CHECK(formImage(in, twoPoints).peak < 1e-4 * comp.peak);
}

void widths()
{
    // 開口をずらす走査の横幅は、走査線を固定して反射体を動かした幅と同じ
    ImageInput in;
    in.array = probe();
    in.array.hanning = true;
    in.halfWidth_m = 2.1e-3;
    in.depth0_m = 0.024;
    in.depth1_m = 0.026;
    in.cols = 201;
    in.rows = 401;
    const std::vector<Scatterer> s{ { 0.0, 0.025, 1.0 } };
    const ArrayBeam beam(in.array);
    const PointSpread lines = measurePoint(formImage(in, s), 0.0, 0.025, 1e-3);
    std::printf("  lateral %.4f mm (beam %.4f), axial %.4f mm (beam %.4f)\n", lines.lateral_m * 1e3,
                beam.lateralWidth(0.025) * 1e3, lines.axial_m * 1e3, beam.axialWidth(0.025) * 1e3);
    CHECK_NEAR(lines.lateral_m / beam.lateralWidth(0.025), 1.0, 0.02);
    CHECK_NEAR(lines.axial_m / beam.axialWidth(0.025), 1.0, 0.02);

    // 重みの無い開口 D の遠方の横幅: 全素子の組は sinc²(Dx/λz) で 0.886 λz/D、
    // 1 素子の開口合成は sinc(2Dx/λz) で 0.603 λz/D
    const std::vector<Scatterer> deep{ { 0.0, 0.040, 1.0 } };
    in.array.hanning = false;
    in.array.bandwidth = 0.2;
    in.depth0_m = 0.0395;
    in.depth1_m = 0.0405;
    in.array.focus_m = 0.015;
    const double fixed = measurePoint(formImage(in, deep), 0.0, 0.040, 1e-3).lateral_m;
    const double unit = in.array.medium.c / 5.0e6 * 0.040 / (48 * 0.15e-3);
    in.mode = ImageTfm;
    const double tfm = measurePoint(formImage(in, deep), 0.0, 0.040, 1e-3).lateral_m;
    in.mode = ImageSaft;
    const double saft = measurePoint(formImage(in, deep), 0.0, 0.040, 1e-3).lateral_m;
    std::printf("  at 40 mm: fixed focus %.3f, TFM %.3f, SAFT %.3f, lambda z/D %.3f mm\n", fixed * 1e3, tfm * 1e3,
                saft * 1e3, unit * 1e3);
    CHECK_NEAR(tfm / unit, 0.886, 0.02);
    CHECK_NEAR(saft / unit, 0.603, 0.02);
    CHECK(fixed > 1.2 * tfm);
}

// 走査の形: どの並べ方でも、点は置いた所に出る
void geometry()
{
    ImageInput in;
    in.array = probe();
    in.lines = 121;
    in.cols = 301;
    in.rows = 301;
    const std::vector<Scatterer> s{ { 6.0e-3, 0.022, 1.0 } };
    const auto check = [&](const char *what) {
        const UltrasoundImage im = formImage(in, s);
        const PointSpread p = measurePoint(im, 0.0, 0.022, 0.03);
        std::printf("  %s: (%.3f, %.3f) mm\n", what, p.x_m * 1e3, p.z_m * 1e3);
        CHECK(im.ok && p.ok);
        CHECK(std::fabs(p.x_m - 6.0e-3) < 1.5 * im.dx_m + 1e-5);
        CHECK(std::fabs(p.z_m - 0.022) < 1.5 * im.dz_m + 1e-5);
        return im;
    };
    in.halfWidth_m = 0.010;
    in.depth0_m = 0.015;
    in.depth1_m = 0.030;
    check("linear");
    in.array.steer_deg = 12.0;
    const UltrasoundImage tilted = check("steered");
    CHECK(tilted.value(tilted.cols - 1, 0) < 0.0 && tilted.value(0, 0) >= 0.0);   // 平行四辺形の外
    in.array.steer_deg = 0.0;
    in.sector = true;
    in.halfSector_deg = 30.0;
    const UltrasoundImage fan = check("sector");
    CHECK(fan.value(0, 0) < 0.0 && fan.value(fan.cols / 2, fan.rows / 2) >= 0.0);
    CHECK_NEAR(fan.x0_m, -0.030 * std::sin(kPi / 6.0), 1e-9);
    in.sector = false;
    in.array.radius_m = 0.040;
    in.halfWidth_m = 0.015;
    check("convex");
    // 回した分だけ、画像の縁も曲がる
    const UltrasoundImage c = formImage(in, s);
    CHECK_NEAR(-c.x0_m, 0.070 * std::sin(0.375), 1e-9);
    CHECK_NEAR(c.z0_m, 0.055 * std::cos(0.375) - 0.040, 1e-9);
    CHECK(c.elements == 48 + 200);                     // ±15 mm を 0.15 mm ずつ
    in.array.radius_m = 0.0;
    in.halfWidth_m = 0.010;
    for (ImageMode m : { ImagePlaneWave, ImageSaft, ImageTfm }) { in.mode = m; check("synthetic"); }
}

void speckleStatistics()
{
    // 十分な数の散乱体が重なると、包絡線はレイリー分布 (平均/標準偏差 = √(π/(4 − π)) = 1.913)。
    // 1 点の値を、散乱体の並びを変えて集める
    ImageInput in;
    in.array = probe(8);
    in.halfWidth_m = 0.15e-3;
    in.depth0_m = 0.0196;
    in.depth1_m = 0.0204;
    in.cols = 3;
    in.rows = 2;
    SpeckleInput sp;
    sp.x0_m = -6e-3;
    sp.x1_m = 6e-3;
    sp.z0_m = 0.0190;
    sp.z1_m = 0.0210;
    sp.perArea_m2 = 4.0e7;         // −6 dB の範囲 1 つに約 60 個
    const int trials = 1500;
    double sum[2] = {}, sq[2] = {}, ratio = 0.0;
    for (int k = 0; k < trials; ++k) {
        sp.seed = 100 + std::uint64_t(k);
        const UltrasoundImage im = formImage(in, speckle(sp));
        for (int i = 0; i < 2; ++i) { sum[i] += im.value(1, i); sq[i] += im.value(1, i) * im.value(1, i); }
    }
    for (int i = 0; i < 2; ++i) {
        const double m = sum[i] / trials;
        ratio += m / std::sqrt(sq[i] / trials - m * m) / 2.0;
    }
    std::printf("  speckle mean/deviation %.3f\n", ratio);
    CHECK_NEAR(ratio, 1.913, 0.08);

    // 散乱体の無い円の中は暗い
    in.array = probe(32);
    in.mode = ImageTfm;
    in.array.hanning = true;
    in.halfWidth_m = 0.004;
    in.depth0_m = 0.015;
    in.depth1_m = 0.023;
    in.cols = in.rows = 81;
    sp = SpeckleInput();
    sp.x0_m = -0.006;
    sp.x1_m = 0.006;
    sp.z0_m = 0.013;
    sp.z1_m = 0.025;
    sp.cysts.push_back({ 0.0, 0.019, 0.0025, 0.0 });
    const std::vector<Scatterer> s = speckle(sp);
    const UltrasoundImage im = formImage(in, s);
    const RegionStats out = regionStats(im, 0.0, 0.019, 0.0032, 0.0040), cyst = regionStats(im, 0.0, 0.019, 0.0, 0.0012);
    std::printf("  %d scatterers, cyst %.1f dB\n", int(s.size()), 10.0 * std::log10(cyst.power / out.power));
    CHECK(10.0 * std::log10(cyst.power / out.power) < -25.0);

    // 密度と強さの分布
    sp.cysts.clear();
    const std::vector<Scatterer> all = speckle(sp);
    double m = 0.0, v = 0.0, mx = 0.0;
    for (const Scatterer &p : all) { m += p.amp; v += p.amp * p.amp; mx += p.x_m; }
    CHECK_NEAR(double(all.size()), 0.012 * 0.012 * 1.0e7, 1.5);
    CHECK(std::fabs(m / all.size()) < 0.08 && std::fabs(v / all.size() - 1.0) < 0.12);
    CHECK(std::fabs(mx / all.size()) < 3e-4);
    CHECK(speckle(sp).front().x_m == all.front().x_m);
    sp.seed = 2;
    CHECK(speckle(sp).front().x_m != all.front().x_m);
}

// 面は鏡のように返す: 傾いた面は、面に垂直な送受信の組でだけ強い
void reflectors()
{
    ImageInput in;
    in.array = probe(48);
    in.mode = ImageTfm;
    in.halfWidth_m = 0.006;
    in.depth0_m = 0.015;
    in.depth1_m = 0.025;
    in.cols = in.rows = 201;
    const std::vector<Scatterer> flat = lineReflector(-4e-3, 0.020, 4e-3, 0.020, 0.05e-3, 1.0);
    double sum = 0.0;
    for (const Scatterer &p : flat) sum += p.amp;
    CHECK(flat.size() == 160 && std::fabs(sum - 8e-3) < 1e-12);
    const UltrasoundImage im = formImage(in, flat);
    const PointSpread p = measurePoint(im, 0.0, 0.020, 1e-3);
    CHECK(std::fabs(p.z_m - 0.020) < 2.0 * im.dz_m);
    const UltrasoundImage steep = formImage(in, lineReflector(-1e-3, 0.018, 1e-3, 0.022, 0.05e-3, 1.0));
    const double tip = measurePoint(steep, -1e-3, 0.018, 0.4e-3).amp, middle = measurePoint(steep, 0.0, 0.020, 0.3e-3).amp;
    std::printf("  steep line: tip %.3g, middle %.3g\n", tip, middle);
    CHECK(tip > 50.0 * middle);     // 端からの回折が見え、面の中ほどは弱い
}

void controls()
{
    ImageInput in;
    in.array = probe(16);
    in.halfWidth_m = 0.004;
    in.depth0_m = 0.018;
    in.depth1_m = 0.022;
    in.cols = in.rows = 41;
    in.lines = 21;
    const std::vector<Scatterer> s{ { 1e-3, 0.020, 1.0 }, { -2e-3, 0.019, 0.5 } };
    for (ImageMode m : { ImageLines, ImagePlaneWave, ImageSaft, ImageTfm }) {
        in.mode = m;
        in.threads = 1;
        const UltrasoundImage a = formImage(in, s);
        in.threads = 5;
        ImageControl c;
        const UltrasoundImage b = formImage(in, s, &c);
        CHECK(a.ok && a.amp == b.amp);
        CHECK(c.done.load() == c.total.load() && c.total.load() > 0);
        c.cancel = true;
        CHECK(!formImage(in, s, &c).ok);
    }
    in.mode = ImageLines;
    in.sector = true;
    in.threads = 1;
    const UltrasoundImage one = formImage(in, s);
    in.threads = 3;
    CHECK(one.ok && one.elements == 16 && formImage(in, s).amp == one.amp);
    in.sector = false;
    // 円環の統計は、深さの差でも絞れる
    CHECK(regionStats(one, 0.0, 0.020, 0.0, 1e-3).count > regionStats(one, 0.0, 0.020, 0.0, 1e-3, 3e-4).count);
    in.mode = ImageLines;
    const auto bad = [&](const char *what, void (*edit)(ImageInput &)) {
        ImageInput q = in;
        edit(q);
        if (formImage(q, s).ok) { std::printf("  accepted: %s\n", what); CHECK(false); } else CHECK(true);
    };
    bad("one line", [](ImageInput &q) { q.sector = true; q.lines = 1; });
    bad("narrower than an element", [](ImageInput &q) { q.halfWidth_m = 1e-4; });
    bad("depth", [](ImageInput &q) { q.depth1_m = q.depth0_m; });
    bad("sector", [](ImageInput &q) { q.sector = true; q.halfSector_deg = 70.0; });
    bad("sector of a convex", [](ImageInput &q) { q.sector = true; q.array.radius_m = 0.05; });
    bad("steered convex", [](ImageInput &q) { q.array.radius_m = 0.05; q.array.steer_deg = 5.0; });
    bad("width", [](ImageInput &q) { q.halfWidth_m = 0.0; });
    bad("no width", [](ImageInput &q) { q.mode = ImageTfm; q.halfWidth_m = 0.0; });
    bad("angles", [](ImageInput &q) { q.mode = ImagePlaneWave; q.angles = 0; });
    bad("cols", [](ImageInput &q) { q.cols = 1; });
    bad("probe", [](ImageInput &q) { q.array.elements = 1; });
}

} // namespace

int main()
{
    againstBeam();
    closedForms();
    widths();
    geometry();
    speckleStatistics();
    reflectors();
    controls();
    return testutil::summary("ultrasound_image");
}
