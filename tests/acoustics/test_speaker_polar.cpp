// test_speaker_polar.cpp — スピーカーの指向性 (SpeakerPolar)。
//
// 期待値は閉形式と手計算:
//   カーディオイドと 8 の字の指向係数はどちらも 3、無指向は 1
//   丸いガウス形のビームは、立体角の積分が閉形式
//   読み込みは、同じ中身を別の書き方にしたものが一致すること
#include "../../src/acoustics/core/SpeakerPolar.h"
#include "test_common.h"

#include <cmath>
#include <cstdio>
#include <functional>
#include <string>

using namespace ofd::acoustics;

namespace {

const double kPi = 3.14159265358979323846;

SpeakerPolar polar(const std::function<double(double)> &h, const std::function<double(double)> &v, int step = 5)
{
    SpeakerPolar p;
    p.freqHz.push_back(1000);
    for (int a = -180; a <= 180; a += step) {
        p.horizontal.angle_deg.push_back(a);
        p.horizontal.db.push_back(h(a));
        if (!v) continue;
        p.vertical.angle_deg.push_back(a);
        p.vertical.db.push_back(v(a));
    }
    return p;
}

double at(const SpeakerBand &b, double az, double el)
{
    const double c = std::cos(el * kPi / 180), d[3] = { 2 * c * std::cos(az * kPi / 180), 2 * c * std::sin(az * kPi / 180), 2 * std::sin(el * kPi / 180) };
    return b.gainDb(d);
}

std::string table(char sep, const char *head, const std::vector<int> &angles, const char *plane = nullptr)
{
    std::string s = head;
    for (int a : angles) {
        s += '\n';
        if (plane) { s += plane; s += sep; }
        s += std::to_string(a) + sep + std::to_string(-a * a / 800) + sep + std::to_string(-a * a / 400);
    }
    return s;
}

// J₁ のべき級数 (本体の積分表示とは別の求め方)。x < 25 で使う
double j1(double x)
{
    double term = x / 2, sum = term;
    for (int k = 1; k < 80; ++k) { term *= -x * x / 4 / (k * (k + 1.0)); sum += term; }
    return sum;
}
// f(θ) をオクターブ帯域で平均する
double octaveMean(double hz, const std::function<double(double)> &power)
{
    double sum = 0;
    const int m = 400;
    for (int i = 0; i < m; ++i) sum += power(hz * std::pow(2.0, (i + 0.5) / m - 0.5)) / m;
    return sum;
}
double pistonPower(double hz, double diameter, double deg)
{
    const double x = kPi * hz * diameter / 343 * std::sin(deg * kPi / 180), r = std::fabs(x) < 1e-9 ? 1 : 2 * j1(x) / x;
    return r * r;
}
double linePower(double hz, double height, double s)
{
    const double x = kPi * hz * height * s / 343, r = std::fabs(x) < 1e-9 ? 1 : std::sin(x) / x;
    return r * r;
}

std::string message(const std::string &text) { return parsePolarTable(text).message(); }

} // namespace

int main()
{
    // ── 指向係数 ──
    CHECK(SpeakerBand().q == 1.0);
    CHECK_NEAR(at(SpeakerBand(), 70, 20), 0.0, 0.0);
    CHECK_NEAR(bandFromPolar(polar([](double) { return 3.0; }, nullptr), 1000).q, 1.0, 1e-12);
    const auto card = [](double a) { return 20 * std::log10(std::max(0.5 + 0.5 * std::cos(a * kPi / 180), 1e-4)); };
    const auto eight = [](double a) { return 20 * std::log10(std::max(std::fabs(std::cos(a * kPi / 180)), 1e-4)); };
    const SpeakerBand c = bandFromPolar(polar(card, nullptr, 1), 1000);
    CHECK_NEAR(c.q, 3.0, 0.003);
    CHECK_NEAR(bandFromPolar(polar(eight, nullptr, 1), 1000).q, 3.0, 0.01);
    // −6 dB の全幅: カーディオイドは 180°
    CHECK_NEAR(c.coverage_deg(false), 180.0, 0.3);
    CHECK_NEAR(c.coverage_deg(true, 3.0), 2 * std::acos(2 * std::pow(10.0, -0.15) - 1) * 180 / kPi, 0.1);
    CHECK(SpeakerBand().coverage_deg(false) == 360.0);

    // ── 向き ──
    // 左 (y > 0) と右、上と下で値を変える
    const SpeakerPolar skew = polar([](double a) { return a > 0 ? -a / 10 : a / 20; }, [](double a) { return a > 0 ? -a / 5 : a / 30; }, 10);
    const SpeakerBand s = bandFromPolar(skew, 1000);
    CHECK_NEAR(at(s, 40, 0), -4.0, 1e-9);
    CHECK_NEAR(at(s, -40, 0), -2.0, 1e-9);
    CHECK_NEAR(at(s, 0, 45), -9.0, 1e-9);
    CHECK_NEAR(at(s, 0, -45), -1.5, 1e-9);
    CHECK_NEAR(at(s, 0, 0), 0.0, 1e-12);
    // 面の間は dB の重み付き平均 (正面のまわりの角 φ が 30° のとき 3/4 と 1/4)
    const double th = 50 * kPi / 180, d[3] = { std::cos(th), std::sin(th) * std::cos(kPi / 6), std::sin(th) * 0.5 };
    CHECK_NEAR(s.gainDb(d), -(0.75 * 5.0 + 0.25 * 10.0), 1e-9);
    CHECK_NEAR(s.coverage_deg(false), 60 + 120, 1e-9);
    CHECK_NEAR(s.coverage_deg(true), 30 + 180, 1e-9);        // 下は 6 dB 下がる手前で 180° に届く

    // ── 公称の指向角 ──
    const SpeakerBand n = bandFromCoverage(90, 40);
    CHECK_NEAR(n.coverage_deg(false), 90.0, 1e-9);
    CHECK_NEAR(n.coverage_deg(true), 40.0, 1e-9);
    CHECK_NEAR(at(n, 22.5, 0), -1.5, 0.02);
    CHECK_NEAR(at(n, 180, 0), -20.0, 1e-9);
    CHECK_NEAR(at(n, 0, 80), -20.0, 1e-9);
    CHECK(bandFromCoverage(0, 40).h.empty() && bandFromCoverage(40, 0).q == 1.0);
    // 丸いビーム: L = −6 (θ/θ₆)²、−20 dB で一定。小さい角では平面とみなして積分できる
    const double t6 = 15 * kPi / 180, k = 0.6 * std::log(10.0), inside = kPi * t6 * t6 * 20 / 6;
    const double omega = kPi * t6 * t6 / k * (1 - 0.01) + 0.01 * (4 * kPi - inside);
    CHECK_NEAR(bandFromCoverage(30, 30).q / (4 * kPi / omega), 1.0, 0.01);
    // 横長のビームは Q も中間
    CHECK(n.q > bandFromCoverage(90, 90).q && n.q < bandFromCoverage(40, 40).q);

    // ── 帯域の平均 ──
    SpeakerPolar two = polar([](double) { return 0.0; }, nullptr, 90);
    two.freqHz = { 500, 1000, 2000 };
    two.horizontal.db = { 0, 0, 0, 5, 10, 15, 80, 90, 100, 5, 10, 15, 0, 0, 0 };    // −180, −90, 0, 90, 180°
    // ±90° は、どの周波数でも正面と 75 / 80 / 85 dB の差。正面の特性の凹凸は消えない (帯域の平均の比)
    const SpeakerBand b = bandFromPolar(two, 1000);
    double num = 0, den = 0;
    for (int i = 0; i < 9; ++i) {
        const double o = (i + 0.5) / 9 - 0.5;                // オクターブ
        num += std::pow(10.0, 0.1 * (10 + 5 * o));
        den += std::pow(10.0, 0.1 * (90 + 10 * o));
    }
    CHECK_NEAR(at(b, 90, 0), 10 * std::log10(num / den), 1e-9);
    // 測った範囲の外は端の値
    CHECK_NEAR(at(bandFromPolar(two, 63), 90, 0), 5.0 - 80.0, 1e-9);
    CHECK_NEAR(at(bandFromPolar(two, 16000), 90, 0), 15.0 - 100.0, 1e-9);
    CHECK_NEAR(polarOnAxis(two)[2], 100.0, 1e-12);

    // ── 表の読み込み ──
    const std::vector<int> full = { -180, -90, -30, 0, 30, 90, 180 }, half = { 0, 30, 90, 180 }, turn = { 0, 30, 90, 180, 270, 330 };
    const AcousticResult<SpeakerPolar> r = parsePolarTable(table(',', "angle,500,2k", full));
    CHECK(r.success() && r.value().freqHz == std::vector<double>({ 500, 2000 }) && r.value().horizontal.angle_deg.size() == 7);
    CHECK(r.success() && r.value().vertical.angle_deg.empty() && r.value().horizontal.db[4] == -1 && r.value().horizontal.db[5] == -2);
    CHECK(parsePolarTable(table(';', "angle;500 Hz;2 kHz", full)).value() == r.value());
    CHECK(parsePolarTable(table('\t', "deg\t500\t2000", full)).value() == r.value());
    CHECK(parsePolarTable(table(' ', "angle 500 2000", full) + "\r\n\r\n").value() == r.value());
    CHECK(parsePolarTable("\xEF\xBB\xBF# speaker\n* note\n" + table(',', "\"angle\",\"500\",\"2k\"", full)).value() == r.value());
    CHECK(parsePolarTable(table(',', "angle,500,2k", half)).value() == r.value());
    const AcousticResult<SpeakerPolar> full360 = parsePolarTable(table(',', "angle,500,2k", turn));
    CHECK(full360.success() && full360.value().horizontal.angle_deg == r.value().horizontal.angle_deg);
    CHECK(full360.success() && full360.value().horizontal.db[4] == -330 * 330 / 800 && full360.value().horizontal.db[8] == -1);
    // 小数点のカンマ
    const AcousticResult<SpeakerPolar> comma = parsePolarTable("angle;500\n-90;-10,5\n0;0,25\n90;-10,5\n");
    CHECK(comma.success() && comma.value().horizontal.db[0] == -10.5 && comma.value().horizontal.db[1] == 0.25);
    const AcousticResult<SpeakerPolar> both = parsePolarTable(table(',', "plane,angle,500,2k", full, "H") + table(',', "", { 0, 45, 90 }, "vertical"));
    CHECK(both.success() && both.value().horizontal.db == r.value().horizontal.db);
    CHECK(both.success() && both.value().vertical.angle_deg == std::vector<double>({ -90, -45, 0, 45, 90 }));

    // 読めないもの
    CHECK(message("") == "no table" && message("angle,500") == "no table");
    CHECK(message("angle,level\n0,1\n").find("first line") != std::string::npos);
    CHECK(message("500,1000\n0,1\n").find("first line") != std::string::npos);
    CHECK(message("angle,500,x\n0,1,2\n") == "a frequency in the first line cannot be read");
    CHECK(message("angle,500\n0,1,2\n").find("row 1: the number of columns") == 0);
    CHECK(message("angle,500\n0,1\nx,2\n") == "row 2: the angle cannot be read");
    CHECK(message("angle,500\n0,1\n400,2\n") == "row 2: the angle cannot be read");
    CHECK(message("angle,500\n0,1\n90,-\n") == "row 2: a level cannot be read");
    CHECK(message("angle,500\n0,1\n360,2\n") == "row 2: the same angle twice");
    CHECK(message("p,angle,500\nX,0,1\n") == "row 1: the plane must be H or V");
    CHECK(message("angle,500\n10,1\n45,1\n90,1\n") == "there is no row at 0 degrees");
    CHECK(message("angle,500\n0,1\n45,1\n80,1\n") == "the angles do not reach 90 degrees");
    CHECK(message("angle,500,400\n0,1,1\n45,1,1\n90,1,1\n") == "the frequencies do not increase");
    CHECK(message("angle,500\n0,1\n45,1\n90,1e6\n") == "a level is out of range");
    CHECK(message("p,angle,500\nV,0,1\nV,45,1\nV,90,1\n") == "fewer than 3 angles");
    SpeakerPolar broken = r.value();
    broken.horizontal.db.pop_back();
    CHECK(polarProblem(broken) == "a row has the wrong number of levels" && bandFromPolar(broken, 1000).h.empty());
    broken = r.value();
    broken.horizontal.angle_deg[1] = -190;
    CHECK(polarProblem(broken) == "an angle is out of range");
    broken.horizontal.angle_deg[1] = 170;
    CHECK(polarProblem(broken) == "the angles do not increase");

    // ── ファイル名の角度 ──
    struct { const char *name; bool v; double a; } names[] = {
        { "speaker hor 30.txt", false, 30 }, { "/data/x/speaker ver -10.frd", true, -10 }, { "KF730_H_45.frd", false, 45 },
        { "KF730_V-7.5.frd", true, -7.5 }, { "box-60.frd", false, 60 }, { "box 350.txt", false, -10 }, { "box_-15.txt", false, -15 },
        { "mk2 hor 20 1m.txt", false, 20 }, { "C:\\polar\\vertical+5.frd", true, 5 }, { "h0", false, 0 }, { "-90.frd", false, -90 },
        { "dev 12.txt", false, 12 },
    };
    for (const auto &q : names) {
        bool v = !q.v;
        double a = 999;
        if (!(polarAngleFromName(q.name, &v, &a) && v == q.v && a == q.a)) { std::printf("%s: %d %g\n", q.name, int(v), a); CHECK(false); }
    }
    bool v = false;
    double a = 0;
    CHECK(!polarAngleFromName("speaker.frd", &v, &a) && !polarAngleFromName("model 900.txt", &v, &a));

    // ── 角度ごとの特性 ──
    // 1/12 オクターブ刻みで、レベルが log f に比例する特性。帯域のエネルギー平均は閉形式
    const auto response = [](double level, double slope, double lo, double hi, const char *head) {
        std::string t = head;
        for (double f = lo; f <= hi * 1.0001; f *= std::pow(2.0, 1.0 / 12))
            t += std::to_string(f) + " " + std::to_string(level + slope * std::log2(f / 1000)) + " 12.5\n";
        return t;
    };
    std::vector<ResponseFile> files = {
        { "x hor 0.frd", response(90, 3, 100, 12800, "* comment\nfreq dB phase\n") }, { "x hor 90.frd", response(70, 9, 50, 12800, "") },
        { "x hor 45.frd", response(85, 3, 100, 6400, "0 80 0\n") }, { "x ver 90.frd", response(60, 0, 100, 12800, "") },
        { "x ver 45.frd", response(80, 0, 100, 12800, "") } };
    const AcousticResult<SpeakerPolar> f = parsePolarResponses(files);
    CHECK(f.success());
    if (f.success()) {
        const SpeakerPolar &p = f.value();
        // 帯域の全体が 100〜6400 Hz に入る 1/3 オクターブ: 125〜5120 Hz
        CHECK_NEAR(p.freqHz.front(), 125.0, 1e-9);
        CHECK_NEAR(p.freqHz.back(), 1000 * std::pow(2.0, 7.0 / 3), 1e-6);
        CHECK(p.freqHz.size() == 17 && p.horizontal.angle_deg == std::vector<double>({ -90, -45, 0, 45, 90 }));
        CHECK(p.vertical.angle_deg == p.horizontal.angle_deg);
        const std::size_t kHz = 9;
        const double w = 0.9 / 3 * std::log(10.0) / 2, rise = 10 * std::log10(std::sinh(w) / w);    // 9 dB/oct の 1/3 オクターブ平均
        CHECK_NEAR(p.horizontal.db[4 * 17 + kHz], 70 + rise, 1e-3);
        CHECK_NEAR(p.vertical.db[2 * 17 + kHz], p.horizontal.db[2 * 17 + kHz], 0.0);
        CHECK_NEAR(p.vertical.db[3 * 17 + kHz], 80.0, 1e-9);
    }
    files.push_back(files[0]);
    CHECK(parsePolarResponses(files).message() == "x hor 0.frd: the same angle twice");
    CHECK(parsePolarResponses({ { "none.frd", "1 2\n2 3\n" } }).message() == "none.frd: there is no angle in the name");
    CHECK(parsePolarResponses({ { "a 0.frd", "text\n" } }).message() == "a 0.frd: no frequency response");
    CHECK(parsePolarResponses({ { "a 0.frd", "100 1\n50 2\n" } }).message() == "a 0.frd: the frequencies do not increase");
    CHECK(parsePolarResponses({ { "a 0.frd", "100 1\n200 2\nend\n" } }).message() == "a 0.frd: a line cannot be read");
    CHECK(parsePolarResponses({ { "a 0.frd", "100 1\n200 2\n" }, { "a 90.frd", "1000 1\n2000 2\n" } }).message()
          == "the files have no frequency range in common");

    // ── 寸法から計算する指向性 ──
    CHECK_NEAR(bandFromFirstOrder(0.5).q, 3.0, 1e-12);
    CHECK_NEAR(bandFromFirstOrder(1.0).q, 1.0, 1e-12);
    CHECK_NEAR(at(bandFromFirstOrder(1.0), 137, 20), 0.0, 1e-12);
    CHECK_NEAR(at(bandFromFirstOrder(0.25), 60, 0), 20 * std::log10(0.25 + 0.75 * 0.5), 1e-9);
    CHECK_NEAR(at(bandFromFirstOrder(0.0), 90, 0), -60.0, 1e-9);            // ヌルは下限で止める
    CHECK_NEAR(at(bandFromFirstOrder(0.0), 0, 180), 0.0, 1e-9);              // 8 の字は後ろも同じ
    const double kDia = 0.30;
    for (double hz : { 250.0, 1000.0, 4000.0 }) {
        const SpeakerBand b = bandFromPiston(kDia, hz);
        for (double deg : { 0.0, 20.0, 45.0, 90.0 })
            CHECK_NEAR(at(b, deg, 0), 10 * std::log10(octaveMean(hz, [&](double f) { return pistonPower(f, kDia, deg); })), 0.05);
        // 球面の積分。壁の後ろは 0
        const int n = 1800;
        double sum = 0;
        for (int i = 0; i < n; ++i) {
            const double th = (i + 0.5) * 90 / n;
            sum += octaveMean(hz, [&](double f) { return pistonPower(f, kDia, th); }) * std::sin(th * kPi / 180) * (kPi / 2 / n);
        }
        CHECK_NEAR(b.q / (2 / sum), 1.0, 2e-3);
        CHECK_NEAR(at(b, 0, 30), at(b, 30, 0), 1e-9);
        CHECK_NEAR(at(b, -30, 0), at(b, 30, 0), 1e-9);
        CHECK_NEAR(at(b, 120, 0), -60.0, 1e-9);
    }
    // 小さければ半球へ一様。広がりの 1 次の補正 (放射抵抗の展開) は 2 (1 + (ka)²/6)
    const double ka2 = octaveMean(63, [](double f) { return std::pow(kPi * f * 0.05 / 343, 2); });
    CHECK_NEAR(bandFromPiston(0.05, 63).q, 2.0 * (1.0 + ka2 / 6.0), 5e-6);
    CHECK_NEAR(bandFromPiston(0.05, 63, 686).h[180 + 90], bandFromPiston(0.025, 63).h[180 + 90], 1e-12);    // 決まるのは d/λ だけ
    CHECK(bandFromPiston(0.0, 1000).q == 1.0 && bandFromPiston(0.0, 1000).h.empty());
    for (double hz : { 500.0, 4000.0 }) {
        const double kHeight = 0.35;
        const SpeakerBand b = bandFromLineElement(kHeight, 90, hz);
        for (double el : { 0.0, 15.0, 40.0, -40.0 })
            CHECK_NEAR(at(b, 0, el), 10 * std::log10(octaveMean(hz, [&](double f) { return linePower(f, kHeight, std::sin(el * kPi / 180)); })), 0.05);
        CHECK_NEAR(at(b, 45, 0), -6.0, 1e-9);
        CHECK_NEAR(at(b, 45, 30), at(b, 45, 0) + at(b, 0, 30), 1e-9);         // 方位と仰角の積
        CHECK_NEAR(at(b, 180, 30), -20.0 + at(b, 0, 30), 1e-9);
        CHECK_NEAR(b.v[180 + 150], at(b, 180, 30), 1e-9);                     // 垂直面の後ろ側
        // 指向係数は、同じ形を球面で積分したもの
        double sum = 0;
        const int n = 720, m = 720;
        for (int i = 0; i < n; ++i) {
            const double el = -90 + (i + 0.5) * 180 / n, w = std::cos(el * kPi / 180) * (kPi / n) * (2 * kPi / m);
            for (int j = 0; j < m; ++j) sum += w * std::pow(10.0, 0.1 * at(b, -180 + (j + 0.5) * 360 / m, el));
        }
        CHECK_NEAR(b.q / (4 * kPi / sum), 1.0, 5e-3);
    }
    CHECK(bandFromLineElement(0.35, 0, 1000).h.empty() && !bandFromLineElement(0.35, 0, 1000).separable);
    // 積の形でも、左右と上下を取り違えない
    SpeakerBand product;
    product.separable = true;
    for (int d = -180; d <= 180; ++d) {
        product.h.push_back(d > 0 ? -0.1 * d : 0.05 * d);
        product.v.push_back(d > 0 ? -0.2 * d : 0.02 * d);
    }
    CHECK_NEAR(at(product, 40, 30), -4.0 - 6.0, 1e-9);
    CHECK_NEAR(at(product, -40, -30), -2.0 - 0.6, 1e-9);
    // 表に書いて読み戻す
    const std::vector<double> centres = { 500, 1000, 4000 };
    std::vector<SpeakerBand> made;
    for (double hz : centres) made.push_back(bandFromLineElement(0.35, 90, hz));
    made.push_back(SpeakerBand());
    const AcousticResult<SpeakerPolar> back = parsePolarTable(polarTableText({ 500, 1000, 4000, 8000 }, made));
    CHECK(back.success());
    if (back.success()) {
        const SpeakerPolar &p = back.value();
        CHECK(p.freqHz == std::vector<double>({ 500, 1000, 4000, 8000 }) && p.horizontal.angle_deg.size() == 361 && p.vertical.angle_deg.size() == 361);
        for (int d : { -100, 0, 25 }) {
            CHECK_NEAR(p.horizontal.db[std::size_t(180 + d) * 4 + 1], made[1].h[std::size_t(180 + d)], 0.0051);
            CHECK_NEAR(p.vertical.db[std::size_t(180 + d) * 4 + 2], made[2].v[std::size_t(180 + d)], 0.0051);
            CHECK_NEAR(p.vertical.db[std::size_t(180 + d) * 4 + 3], 0.0, 0.0);
        }
    }

    return testutil::summary("speaker_polar");
}
