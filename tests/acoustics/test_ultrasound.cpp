// test_ultrasound.cpp — 超音波アレイのビーム (ArrayBeam) と探触子の閉形式 (UltrasoundProbe)。
// 期待値はフラウンホーファー近似・ガウス形パルス・直接の数値積分から、実装と別に作る。
#include "../../src/acoustics/core/ArrayBeam.h"
#include "../../src/acoustics/core/UltrasoundProbe.h"
#include "test_common.h"

#include <cmath>
#include <complex>
#include <cstdio>

using namespace ofd::acoustics::ultrasound;

namespace {
const double kPi = 3.14159265358979323846;
bool near(double v, double want, double tol) { return std::fabs(v - want) <= tol * std::fabs(want); }

ArrayBeamInput base()
{
    ArrayBeamInput a;
    a.elements = 32;
    a.medium.c = 1540.0;
    a.hanning = false;
    a.absorption = false;
    a.bandwidth = 0.05;
    return a;
}
} // namespace

int main()
{
    // ── 横方向: 一様な開口の送受信は sinc²。−6 dB 幅 0.886 λz/D ────────────
    {
        ArrayBeamInput a = base();
        a.focus_m = 0.08;
        const ArrayBeam b(a);
        CHECK(b.valid() && near(b.aperture_m(), 9.6e-3, 1e-9));
        const double w = 0.8859 * b.wavelength_m() * 0.08 / b.aperture_m();
        CHECK(near(b.lateralWidth(0.08), w, 0.01));
        // ハニング窓: sinc(u)/(1−u²) が 1/√2 になる u = 0.7203
        a.hanning = true;
        CHECK(near(ArrayBeam(a).lateralWidth(0.08) / b.lateralWidth(0.08), 0.7203 / 0.4430, 0.01));
    }
    // ── 深さ方向: ガウス形スペクトルの包絡線の −6 dB 幅 c ln2/(πh) ──────────
    for (double bw : { 0.1, 0.3, 0.7 }) {
        ArrayBeamInput a = base();
        a.bandwidth = bw;
        a.focus_m = 0.08;
        const ArrayBeam b(a);
        const double h = 0.5 * bw * a.frequency_Hz;
        CHECK(near(b.axialWidth(0.08), a.medium.c * std::log(2.0) / (kPi * h), 0.01));
        CHECK(near(b.echo(0.08, 0, 0.08).peakDepth_m, 0.08, 1e-3));
    }
    // ── グレーティングローブ: sinθ = sinθs + mλ/p ───────────────────────────
    {
        ArrayBeamInput a = base();
        a.steer_deg = 20;
        a.focus_m = 0.3;
        a.elements = 12;          // 素子どうしの遅れより十分長いパルスにして、連続波の値と比べる
        a.bandwidth = 0.02;
        const ArrayBeam b(a);
        const std::vector<double> g = b.gratingAngles();
        const double want = std::asin(std::sin(20 * kPi / 180) - b.wavelength_m() / a.pitch_m) * 180 / kPi;
        CHECK(g.size() == 1 && std::fabs(g[0] - want) < 1e-9);
        const BeamPattern p = beamPattern(b, 0.3);
        size_t top = 0;
        double lobe = -300, at = 0;
        for (size_t i = 0; i < p.angle_deg.size(); ++i) {
            if (p.level_dB[i] > p.level_dB[top]) top = i;
            if (std::fabs(p.angle_deg[i] - want) < 6 && p.level_dB[i] > lobe) { lobe = p.level_dB[i]; at = p.angle_deg[i]; }
        }
        CHECK(std::fabs(p.angle_deg[top] - 20) < 0.6);
        CHECK(std::fabs(at - want) < 1.5);
        // 高さは素子の指向性の比の 2 乗 (送受)
        const auto el = [&](double deg) {
            const double s = std::sin(deg * kPi / 180), v = kPi * a.pitch_m / b.wavelength_m() * s;
            return std::sin(v) / v * std::cos(deg * kPi / 180);
        };
        CHECK(std::fabs(lobe - 40 * std::log10(std::fabs(el(want) / el(20)))) < 0.4);
        CHECK(p.hasSidelobe && p.sidelobe_dB >= lobe - 1e-9);
        a.pitch_m = 0.5 * b.wavelength_m();       // λ/2 では出ない
        CHECK(ArrayBeam(a).gratingAngles().empty());
    }
    // ── 吸収 (y = 1) はガウス形の重心を 2z α₁ h²/(2 ln2) だけ下げる ──────────
    {
        ArrayBeamInput a = base();
        a.bandwidth = 0.3;
        a.focus_m = 0.05;
        const double f0 = ArrayBeam(a).echo(0.05, 0, 0.05).centroid_Hz;
        a.absorption = true;
        a.medium.alpha0_dBcmMHz = 0.5;
        a.medium.alphaExponent = 1.0;
        const EchoEnvelope e = ArrayBeam(a).echo(0.05, 0, 0.05);
        const double slope = 0.5 * 100 / 8.685889638 * 1e-6, h = 0.15 * a.frequency_Hz;
        // 振幅 e^{−2αz} をかけた G の山の移動
        CHECK(near(f0 - e.centroid_Hz, 2 * 0.05 * slope * h * h / (2 * std::log(2.0)), 0.03));
        const double loss = 20 * std::log10(ArrayBeam(base()).echo(0.05, 0, 0.05).peak);
        ArrayBeamInput n = base();
        n.absorption = true;
        n.medium = a.medium;
        CHECK(std::fabs(loss - 20 * std::log10(ArrayBeam(n).echo(0.05, 0, 0.05).peak) - 25.0) < 0.3);
    }
    // ── 焦点の扱い ──────────────────────────────────────────────────────────
    {
        ArrayBeamInput a = base();
        a.elements = 64;
        a.bandwidth = 0.6;
        const ArrayBeam dyn(a);
        a.rxDynamic = false;
        const ArrayBeam fix(a);
        CHECK(near(dyn.lateralWidth(a.focus_m), fix.lateralWidth(a.focus_m), 1e-9));
        CHECK(dyn.lateralWidth(0.02) < 0.5 * fix.lateralWidth(0.02));
        // 送信の焦点を外すと受信だけの幅 (sinc 1 つ。−6 dB で 1.207 λz/D) に近づく
        ArrayBeamInput p = base();
        p.txFocus = false;
        p.focus_m = 0.04;
        const ArrayBeam plane(p);
        CHECK(plane.lateralWidth(0.04) > 1.2 * ArrayBeam(base()).lateralWidth(0.04));
        // 平面波を ±αmax で足すと送信も絞れる: 開口角をそろえれば sinc² の幅
        ArrayBeamInput c = base();
        c.focus_m = 0.04;
        c.planeWaves = 41;
        c.planeMax_deg = std::atan(0.5 * ArrayBeam(c).aperture_m() / 0.04) * 180 / kPi;
        c.elements = 64;                          // 端が切れないように広い開口で送る
        const double sinMax = std::sin(c.planeMax_deg * kPi / 180), D = 64 * 0.3e-3;
        // 期待値: |sinc(2 sinα x/λ)·sinc(Dx/(λ z))| = 1/2 を直接解く
        const double lam = 1540 / 5e6;
        double x = 0;
        const auto s = [](double v) { return v == 0 ? 1.0 : std::sin(kPi * v) / (kPi * v); };
        while (s(2 * sinMax * x / lam) * s(D * x / lam / 0.04) > 0.5) x += 1e-8;
        CHECK(near(ArrayBeam(c).lateralWidth(0.04), 2 * x, 0.05));
        CHECK(near(ArrayBeam(c).echo(0.03, 0, 0.03).peakDepth_m, 0.03, 1e-3));
    }
    // ── コンベックス: 半径が大きければ平ら、傾けても距離は同じ ──────────────
    {
        ArrayBeamInput a = base();
        const double flat = ArrayBeam(a).lateralWidth(0.04);
        a.radius_m = 1000;
        CHECK(near(ArrayBeam(a).lateralWidth(0.04), flat, 1e-3));
        a.radius_m = 0.03;
        CHECK(near(ArrayBeam(a).aperture_m(), 2 * 0.03 * std::sin(0.16), 1e-9));
        CHECK(ArrayBeam(a).lateralWidth(0.04) > 0 && near(ArrayBeam(a).echo(0.04, 0, 0.04).peakDepth_m, 0.04, 1e-3));
        // 端の素子は中央より後ろにある: 連続波の直接の和と、40° 斜めの点で比べる
        a.elements = 12;
        a.bandwidth = 0.02;
        a.radius_m = 0.004;
        a.rxDynamic = false;
        const auto cw = [&](double x, double z) {
            const double k = 2 * kPi * a.frequency_Hz / 1540, R = a.radius_m;
            std::complex<double> s(0, 0);
            for (int i = 0; i < a.elements; ++i) {
                const double t = (i - 5.5) * a.pitch_m / R;
                const double ex = R * std::sin(t), ez = R * std::cos(t) - R;
                const double d = std::hypot(x - ex, z - ez);
                const double cosB = ((x - ex) * std::sin(t) + (z - ez) * std::cos(t)) / d;
                if (cosB <= 0) continue;
                const double v = 0.5 * k * a.pitch_m * std::sqrt(std::max(0.0, 1 - cosB * cosB));
                s += std::polar(cosB / d * (v > 1e-9 ? std::sin(v) / v : 1), -k * (d - std::hypot(ex, a.focus_m - ez)));
            }
            return std::norm(s);
        };
        const ArrayBeam cv(a);
        CHECK(near(cv.echo(0.04, 0.0257, 0.0306).peak / cv.echo(0.04, 0, 0.04).peak,
                   cw(0.0257, 0.0306) / cw(0, 0.04), 0.05));
        a.radius_m = 0.0003;                      // 半周を越える
        CHECK(!ArrayBeam(a).valid());
    }
    // ── 探触子 ──────────────────────────────────────────────────────────────
    {
        const double D = 0.010, lam = 1.18e-3;
        const double N = pistonNearField(D, lam);
        CHECK(near(pistonAxial(D, lam, N), 2.0, 1e-6));          // 最後の極大
        // 軸上の音圧と −6 dB の角度を、円板の Rayleigh 積分と比べる
        const auto wave = [&](double x, double z, int nr, int na) {
            std::complex<double> p(0, 0);
            for (int i = 0; i < nr; ++i)
                for (int j = 0; j < na; ++j) {
                    const double r = (i + 0.5) / nr * D / 2, t = (j + 0.5) / na * 2 * kPi;
                    const double d = std::sqrt(std::pow(x - r * std::cos(t), 2) + std::pow(r * std::sin(t), 2) + z * z);
                    p += std::polar(r / d, -2 * kPi * d / lam);
                }
            return p * (D / 2 / nr) * (2 * kPi / na) / lam;
        };
        const auto field = [&](double x, double z) { return std::abs(wave(x, z, 200, 200)); };
        CHECK(near(field(0, 0.05), pistonAxial(D, lam, 0.05), 1e-3));
        const double th = pistonPulseEchoHalfAngle(D, lam) * kPi / 180, R = 5.0;
        CHECK(std::fabs(std::pow(field(R * std::sin(th), R * std::cos(th)) / field(0, R), 2) - 0.5) < 2e-3);
        // 平底穴: 遠方で S_p S_f/(λz)²、減衰は往復
        const double z = 2.0, d = 0.002;
        const double far = std::pow(kPi / 4, 2) * D * D * d * d / std::pow(lam * z, 2);
        CHECK(near(flatBottomHoleEcho(D, d, lam, 0, z), far, 1e-3));
        CHECK(near(flatBottomHoleEcho(D, d, lam, 0.5, z), far * std::exp(-2.0), 1e-3));
        // 真上からずらした穴: 円板の Rayleigh 積分の音場の 2 乗を、穴の面で足した値と比べる
        {
            const double zh = 0.120, dh = 0.004;
            const auto exact = [&](double off) {
                std::complex<double> s(0, 0);
                double area = 0;
                for (int i = 0; i < 10; ++i)
                    for (int j = 0; j < 16; ++j) {
                        const double r = 0.5 * dh * (i + 0.5) / 10, q = 2 * kPi * (j + 0.5) / 16;
                        const std::complex<double> p = wave(std::hypot(off + r * std::cos(q), r * std::sin(q)), zh, 40, 60);
                        s += r * p * p;
                        area += r;
                    }
                return std::abs(s) / area;
            };
            const double top = exact(0.0), mine = flatBottomHoleScan(D, dh, lam, 0, zh, 0);
            CHECK(near(mine, top * dh * dh / (D * D), 0.01));
            for (double off : { 0.003, 0.006, 0.009, 0.013 })
                CHECK(std::fabs(flatBottomHoleScan(D, dh, lam, 0, zh, off) / mine - exact(off) / top) < 0.012);
            CHECK(near(flatBottomHoleScan(D, dh, lam, 3.0, zh, 0.009) / flatBottomHoleScan(D, dh, lam, 0, zh, 0.009),
                       std::exp(-6.0 * std::hypot(zh, 0.009)), 2e-3));
        }
        // 広い裏面: 遠方で (穴の式と同じ基準の) π D²/(8 λ z)
        CHECK(near(backWallEcho(D, lam, 0.5, 2.0), kPi * D * D / (8 * lam * 2.0) * std::exp(-2.0), 1e-3));
        // 2 MPa、5 MHz、4 cm: 0.3·5·4 = 6 dB 弱めて √5 で割る。50 mW、開口 2 cm のうち 1 cm 分
        CHECK(near(mechanicalIndex(2.0e6, 5.0e6, 0.04), 2.0 * std::pow(10.0, -0.3) / std::sqrt(5.0), 1e-12));
        CHECK(near(softTissueThermalIndex(0.050, 0.02, 5.0e6), 25.0 * 5.0 / 210.0, 1e-12));
        CHECK(near(softTissueThermalIndex(0.050, 0.005, 5.0e6), 50.0 * 5.0 / 210.0, 1e-12));
        CHECK(near(wedgeAngle(60, 2730, 3230), std::asin(std::sin(kPi / 3) * 2730 / 3230) * 180 / kPi, 1e-12));
        CHECK(wedgeAngle(70, 5900, 3230) < 0);
        // 不感帯の深さの先端は、表面波のちょうど 1 パルスぶん後に届く
        const double tp = 0.4e-6, dz = tofdDeadZone(0.05, tp, 5900);
        CHECK(near(tofdTime(0.05, dz, 5900) - tofdTime(0.05, 0, 5900), tp, 1e-9));
    }
    // ── パラメトリックアレイ: 仮想音源の線積分を直接足したもの ───────────────
    {
        ParametricInput p;
        p.alphaDifference_NpPerM = 0.001;
        const ParametricResult r = parametricArray(p);
        CHECK(r.valid);
        const double at = 2 * p.alphaPrimary_NpPerM - p.alphaDifference_NpPerM;
        const double w = 2 * kPi * p.difference_Hz, k = w / p.c;
        const auto line = [&](double deg) {
            const double R = 20000, a = deg * kPi / 180, h = 0.002;
            std::complex<double> s(0, 0);
            for (double z = h / 2; z < 80; z += h) {
                const double d = std::sqrt(R * R + z * z - 2 * R * z * std::cos(a));
                s += std::polar(std::exp(-at * z) * h / d, -k * (z + d - R));
            }
            return std::abs(s) * R * p.beta * w * w * p.pressure_Pa * p.pressure_Pa * p.area_m2
                 / (4 * kPi * p.rho * std::pow(p.c, 4));
        };
        const double axis = line(0);
        CHECK(near(r.pressureAt1m_Pa, axis, 2e-3));
        CHECK(near(parametricDirectivity(p, r.halfPowerHalfAngle_deg), std::sqrt(0.5), 1e-9));
        for (double deg : { 5.0, 15.0, 60.0 })
            CHECK(near(line(deg) / axis, parametricDirectivity(p, deg), 0.01));
        p.difference_Hz = p.primary_Hz;
        CHECK(!parametricArray(p).valid);
    }
    return testutil::summary("ultrasound");
}
