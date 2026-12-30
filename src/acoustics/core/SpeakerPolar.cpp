// SpeakerPolar.cpp — スピーカーの指向性
#include "SpeakerPolar.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <locale>
#include <map>
#include <sstream>

namespace ofd {
namespace acoustics {
namespace {

const double kPi = 3.14159265358979323846;
const double kDeg = kPi / 180.0;
const std::size_t kMaxAngles = 721, kMaxFreqs = 2000;

typedef AcousticResult<SpeakerPolar> Result;
Result fail(const std::string &m) { return Result::error(AcousticErrorCode::UnsupportedFormat, m); }

std::string trimmed(const std::string &s)
{
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

// セルの前後の空白と引用符を外す
std::string cellText(const std::string &s)
{
    const std::string t = trimmed(s);
    return t.size() >= 2 && t[0] == '"' && t[t.size() - 1] == '"' ? trimmed(t.substr(1, t.size() - 2)) : t;
}

std::string lowered(std::string s)
{
    for (char &c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// 全体が 1 つの数か。ロケールによらない
bool number(const std::string &s, double *out)
{
    std::istringstream in(s);
    in.imbue(std::locale::classic());
    std::string rest;
    return (in >> *out) && !(in >> rest) && std::isfinite(*out);
}

// "1k" "1.25 kHz" "500Hz" も読む
bool frequency(std::string s, double *out)
{
    s = lowered(trimmed(s));
    if (s.size() > 2 && s.compare(s.size() - 2, 2, "hz") == 0) s = trimmed(s.substr(0, s.size() - 2));
    double scale = 1.0;
    if (!s.empty() && s[s.size() - 1] == 'k') { scale = 1000.0; s = trimmed(s.substr(0, s.size() - 1)); }
    if (!number(s, out)) return false;
    *out *= scale;
    return *out > 0.0;
}

std::vector<std::string> lines(const std::string &text)
{
    std::vector<std::string> out;
    std::string cur;
    std::size_t i = text.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;    // BOM
    for (; i <= text.size(); ++i) {
        if (i < text.size() && text[i] != '\n' && text[i] != '\r') { cur += text[i]; continue; }
        const std::string t = trimmed(cur);
        cur.clear();
        if (t.empty() || t[0] == '#' || t[0] == '*' || t[0] == '!' || t.compare(0, 2, "//") == 0) continue;
        out.push_back(t);
    }
    return out;
}

// 区切りは、見出しの行にある文字で決める。セミコロン・タブ区切りでは小数点のカンマを許す
char separator(const std::string &head)
{
    for (char c : { ';', '\t', ',' }) if (head.find(c) != std::string::npos) return c;
    return ' ';
}

std::vector<std::string> cells(const std::string &line, char sep)
{
    std::vector<std::string> out;
    if (sep == ' ') {
        std::istringstream in(line);
        std::string w;
        while (in >> w) out.push_back(cellText(w));
        return out;
    }
    std::string cur;
    for (std::size_t i = 0; i <= line.size(); ++i) {
        if (i < line.size() && line[i] != sep) { cur += line[i] == ',' ? '.' : line[i]; continue; }
        out.push_back(cellText(cur));
        cur.clear();
    }
    while (!out.empty() && out.back().empty()) out.pop_back();
    return out;
}

// 角度の順に並べた面を作る。0° 以上しか無ければ折り返す
typedef std::map<double, std::vector<double>> Rows;
SpeakerPolar::Plane plane(Rows rows)
{
    if (!rows.empty() && rows.begin()->first >= 0.0) {
        const Rows half = rows;
        for (const Rows::value_type &r : half) if (r.first > 0.0) rows[-r.first] = r.second;
    }
    // ±180° は同じ向き
    if (rows.count(-180.0) && !rows.count(180.0)) rows[180.0] = rows[-180.0];
    if (rows.count(180.0) && !rows.count(-180.0)) rows[-180.0] = rows[180.0];
    SpeakerPolar::Plane p;
    for (const Rows::value_type &r : rows) {
        p.angle_deg.push_back(r.first);
        p.db.insert(p.db.end(), r.second.begin(), r.second.end());
    }
    return p;
}

double wrapped(double a)
{
    while (a > 180.0) a -= 360.0;
    while (a < -180.0) a += 360.0;
    return a;
}

// 角度 a・周波数の番号 k の位置 (小数) のレベル。測った範囲の外は端の値
double planeDb(const SpeakerPolar::Plane &p, std::size_t nf, double a, double k)
{
    const std::vector<double> &x = p.angle_deg;
    const std::size_t hi = std::size_t(std::lower_bound(x.begin(), x.end(), a) - x.begin());
    const std::size_t i1 = std::min(hi, x.size() - 1), i0 = hi == 0 ? 0 : std::min(hi - 1, i1);
    const double t = i1 > i0 ? std::min(std::max((a - x[i0]) / (x[i1] - x[i0]), 0.0), 1.0) : 0.0;
    const std::size_t k0 = std::min(std::size_t(k), nf - 1), k1 = std::min(k0 + 1, nf - 1);
    const double u = k - double(k0);
    const auto at = [&](std::size_t i) { return (1.0 - u) * p.db[i * nf + k0] + u * p.db[i * nf + k1]; };
    return (1.0 - t) * at(i0) + t * at(i1);
}

double freqPosition(const std::vector<double> &f, double hz)
{
    if (hz <= f.front()) return 0.0;
    if (hz >= f.back()) return double(f.size() - 1);
    const std::size_t i = std::size_t(std::upper_bound(f.begin(), f.end(), hz) - f.begin());
    return double(i - 1) + std::log(hz / f[i - 1]) / std::log(f[i] / f[i - 1]);
}

double circleDb(const std::vector<double> &c, double a)
{
    const double x = std::min(std::max(a + 180.0, 0.0), 360.0);
    const std::size_t i = std::min(std::size_t(x), std::size_t(359));
    return c[i] + (x - double(i)) * (c[i + 1] - c[i]);
}

// 指向係数 = 4π / ∫ 10^(L/10) dΩ
double directivityFactor(const SpeakerBand &b)
{
    const int nTheta = 360, nPhi = 72;
    double sum = 0.0, area = 0.0;
    for (int i = 0; i < nTheta; ++i) {
        const double th = (i + 0.5) * kPi / nTheta, w = std::sin(th);
        for (int j = 0; j < nPhi; ++j) {
            const double ph = 2.0 * kPi * j / nPhi;
            const double d[3] = { std::cos(th), w * std::cos(ph), w * std::sin(ph) };
            sum += w * std::pow(10.0, 0.1 * b.gainDb(d));
            area += w;
        }
    }
    return area / sum;
}

// J₁(x) = (1/π)∫₀^π cos(τ − x·sinτ) dτ。周期関数なので台形則が指数的に収束する
double besselJ1(double x)
{
    const int n = 40 + int(std::fabs(x));
    double sum = 0.0;
    for (int i = 0; i < n; ++i) sum += std::cos((i + 0.5) * kPi / n - x * std::sin((i + 0.5) * kPi / n));
    return sum / n;
}

const double kFloor = 1e-6;                        // −60 dB
double levelDb(double power) { return 10.0 * std::log10(std::max(power, kFloor)); }

// オクターブ帯域を等比に分けた周波数
std::vector<double> octave(double centreHz)
{
    const int m = 24;
    std::vector<double> f;
    for (int i = 0; i < m; ++i) f.push_back(centreHz * std::pow(2.0, (i + 0.5) / m - 0.5));
    return f;
}

} // namespace

std::string polarProblem(const SpeakerPolar &p)
{
    const std::size_t nf = p.freqHz.size();
    if (nf == 0 || nf > kMaxFreqs) return "no frequency columns";
    for (std::size_t k = 0; k < nf; ++k) {
        if (!(p.freqHz[k] > 0.0 && std::isfinite(p.freqHz[k]))) return "a frequency is not positive";
        if (k > 0 && !(p.freqHz[k] > p.freqHz[k - 1])) return "the frequencies do not increase";
    }
    for (int side = 0; side < 2; ++side) {
        const SpeakerPolar::Plane &q = side ? p.vertical : p.horizontal;
        const std::size_t n = q.angle_deg.size();
        if (side == 1 && n == 0 && q.db.empty()) break;
        if (n < 3 || n > kMaxAngles) return "fewer than 3 angles";
        if (q.db.size() != n * nf) return "a row has the wrong number of levels";
        for (std::size_t i = 0; i < n; ++i) {
            if (!(q.angle_deg[i] >= -180.0 && q.angle_deg[i] <= 180.0)) return "an angle is out of range";
            if (i > 0 && !(q.angle_deg[i] > q.angle_deg[i - 1])) return "the angles do not increase";
        }
        if (!std::binary_search(q.angle_deg.begin(), q.angle_deg.end(), 0.0)) return "there is no row at 0 degrees";
        if (q.angle_deg.back() < 90.0 || q.angle_deg.front() > -90.0) return "the angles do not reach 90 degrees";
        for (double v : q.db) if (!(std::fabs(v) <= 300.0)) return "a level is out of range";
    }
    return std::string();
}

AcousticResult<SpeakerPolar> parsePolarTable(const std::string &text)
{
    const std::vector<std::string> ls = lines(text);
    if (ls.size() < 2) return fail("no table");
    const char sep = separator(ls[0]);
    const std::vector<std::string> head = cells(ls[0], sep);
    double f = 0.0;
    std::size_t first = 0;                         // 周波数の最初の列
    while (first < head.size() && !frequency(head[first], &f)) ++first;
    if (first < 1 || first > 2 || first == head.size()) return fail("the first line must be: [plane,] angle, frequencies");
    SpeakerPolar p;
    for (std::size_t k = first; k < head.size(); ++k) {
        if (!frequency(head[k], &f)) return fail("a frequency in the first line cannot be read");
        p.freqHz.push_back(f);
    }
    Rows rows[2];
    for (std::size_t i = 1; i < ls.size(); ++i) {
        const std::vector<std::string> c = cells(ls[i], sep);
        const std::string where = "row " + std::to_string(i) + ": ";
        if (c.size() != head.size()) return fail(where + "the number of columns differs from the first line");
        int side = 0;
        if (first == 2) {
            const char s = c[0].empty() ? ' ' : char(std::tolower(static_cast<unsigned char>(c[0][0])));
            if (s != 'h' && s != 'v') return fail(where + "the plane must be H or V");
            side = s == 'v';
        }
        double a = 0.0;
        if (!number(c[first - 1], &a) || std::fabs(a) > 360.0) return fail(where + "the angle cannot be read");
        std::vector<double> v(p.freqHz.size());
        for (std::size_t k = 0; k < v.size(); ++k)
            if (!number(c[first + k], &v[k])) return fail(where + "a level cannot be read");
        a = wrapped(a) + 0.0;
        if (!rows[side].insert(std::make_pair(a, v)).second) return fail(where + "the same angle twice");
    }
    p.horizontal = plane(rows[0]);
    p.vertical = plane(rows[1]);
    const std::string bad = polarProblem(p);
    return bad.empty() ? Result::ok(p) : fail(bad);
}

bool polarAngleFromName(const std::string &path, bool *vertical, double *angle_deg)
{
    std::string s = path.substr(path.find_last_of("/\\") + 1);
    const std::size_t dot = s.find_last_of('.');
    if (dot != std::string::npos && dot + 1 < s.size() && !std::isdigit(static_cast<unsigned char>(s[dot + 1]))) s.resize(dot);
    s = lowered(s);
    const auto digit = [&](std::size_t i) { return i < s.size() && std::isdigit(static_cast<unsigned char>(s[i])) != 0; };
    const auto alpha = [&](std::size_t i) { return i < s.size() && std::isalpha(static_cast<unsigned char>(s[i])) != 0; };
    bool found = false, named = false;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (!digit(i) || (i > 0 && (digit(i - 1) || (s[i - 1] == '.' && i > 1 && digit(i - 2))))) continue;
        std::size_t end = i;
        while (digit(end) || (s[end] == '.' && digit(end + 1))) ++end;
        // 数の前の符号と区切りを戻り、その前の語が面の名前か
        std::size_t b = i;
        char sign = 0;
        if (b > 0 && (s[b - 1] == '-' || s[b - 1] == '+')) sign = s[--b];
        std::size_t w = b;
        while (w > 0 && !alpha(w - 1) && !digit(w - 1)) --w;
        std::size_t a = w;
        while (a > 0 && alpha(a - 1)) --a;
        const std::string word = s.substr(a, w - a);
        const bool h = word == "h" || word == "hor" || word == "horizontal", v = word == "v" || word == "ver" || word == "vertical";
        if (named && !h && !v) continue;           // 面の名前の付いた数を優先
        // 面の名前が無いとき、語のすぐ後ろの '-' は符号でなく区切り
        const bool minus = sign == '-' && (h || v || b == 0 || !(alpha(b - 1) || digit(b - 1)));
        double x = 0.0;
        if (!number(s.substr(i, end - i), &x) || x > 360.0) continue;
        *angle_deg = wrapped(minus ? -x : x) + 0.0;
        *vertical = v;
        found = true;
        named = h || v;
        i = end;
    }
    return found;
}

AcousticResult<SpeakerPolar> parsePolarResponses(const std::vector<ResponseFile> &files)
{
    struct Curve { bool vertical; double angle; std::vector<double> f, db; std::string name; };
    std::vector<Curve> curves;
    double lo = 20.0, hi = 20000.0;                // すべてのファイルに共通の範囲
    for (const ResponseFile &file : files) {
        Curve c;
        c.name = file.name;
        if (!polarAngleFromName(file.name, &c.vertical, &c.angle)) return fail(file.name + ": there is no angle in the name");
        for (const std::string &l : lines(file.text)) {
            std::string t = l;
            const bool comma = t.find(';') != std::string::npos || t.find('\t') != std::string::npos;
            for (char &ch : t) ch = ch == ';' || ch == '\t' ? ' ' : ch == ',' ? (comma ? '.' : ' ') : ch;
            std::istringstream in(t);
            in.imbue(std::locale::classic());
            double f = 0.0, db = 0.0;
            if (!(in >> f >> db)) { if (c.f.empty()) continue; return fail(file.name + ": a line cannot be read"); }
            if (!(f > 0.0)) continue;              // 直流
            if (!std::isfinite(db) || (!c.f.empty() && !(f > c.f.back()))) return fail(file.name + ": the frequencies do not increase");
            c.f.push_back(f);
            c.db.push_back(db);
        }
        if (c.f.size() < 2) return fail(file.name + ": no frequency response");
        lo = std::max(lo, c.f.front());
        hi = std::min(hi, c.f.back());
        curves.push_back(c);
    }
    SpeakerPolar p;
    for (int n = -17; n <= 13; ++n) {              // 20 Hz〜20 kHz の 1/3 オクターブ
        const double f = 1000.0 * std::pow(2.0, n / 3.0), edge = std::pow(2.0, 1.0 / 6.0);
        if (f / edge >= lo * (1.0 - 1e-9) && f * edge <= hi * (1.0 + 1e-9)) p.freqHz.push_back(f);
    }
    if (p.freqHz.empty()) return fail("the files have no frequency range in common");
    Rows rows[2];
    for (const Curve &c : curves) {
        std::vector<double> v;
        for (double f : p.freqHz) {
            double sum = 0.0;
            const int m = 24;
            for (int i = 0; i < m; ++i) {
                const double x = freqPosition(c.f, f * std::pow(2.0, ((i + 0.5) / m - 0.5) / 3.0));
                const std::size_t k = std::min(std::size_t(x), c.f.size() - 2);
                sum += std::pow(10.0, 0.1 * (c.db[k] + (x - double(k)) * (c.db[k + 1] - c.db[k])));
            }
            v.push_back(10.0 * std::log10(sum / m));
        }
        if (!rows[c.vertical ? 1 : 0].insert(std::make_pair(c.angle, v)).second) return fail(c.name + ": the same angle twice");
    }
    // 垂直だけに 0° が無いときは、水平の 0° (同じ向き) を使う
    if (!rows[1].empty() && !rows[1].count(0.0) && rows[0].count(0.0)) rows[1][0.0] = rows[0][0.0];
    p.horizontal = plane(rows[0]);
    p.vertical = plane(rows[1]);
    const std::string bad = polarProblem(p);
    return bad.empty() ? Result::ok(p) : fail(bad);
}

std::vector<double> polarOnAxis(const SpeakerPolar &p)
{
    std::vector<double> out;
    for (std::size_t k = 0; k < p.freqHz.size(); ++k) out.push_back(planeDb(p.horizontal, p.freqHz.size(), 0.0, double(k)));
    return out;
}

SpeakerBand::SpeakerBand() : h(), v(), q(1.0), separable(false) {}

double SpeakerBand::gainDb(const double d[3]) const
{
    const double r = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]), s = std::sqrt(d[1] * d[1] + d[2] * d[2]);
    if (h.empty() || !(r > 0.0)) return 0.0;
    if (separable)
        return circleDb(h, std::atan2(d[1], d[0]) / kDeg) + circleDb(v, std::atan2(d[2], std::sqrt(d[0] * d[0] + d[1] * d[1])) / kDeg);
    const double th = std::atan2(s, d[0]) / kDeg;
    const double c2 = s > 0.0 ? d[1] * d[1] / (s * s) : 1.0;
    return c2 * circleDb(h, d[1] < 0.0 ? -th : th) + (1.0 - c2) * circleDb(v, d[2] < 0.0 ? -th : th);
}

double SpeakerBand::coverage_deg(bool vertical, double drop) const
{
    const std::vector<double> &c = vertical ? v : h;
    if (c.empty()) return 360.0;
    double total = 0.0;
    for (int side = -1; side <= 1; side += 2) {
        double at = 180.0;
        for (int i = 1; i <= 180; ++i) {
            const double a = c[std::size_t(180 + side * (i - 1))], b = c[std::size_t(180 + side * i)];
            if (b > -drop) continue;
            at = i - 1 + (a + drop) / (a - b);
            break;
        }
        total += at;
    }
    return total;
}

SpeakerBand bandFromPolar(const SpeakerPolar &p, double centreHz)
{
    SpeakerBand out;
    if (!polarProblem(p).empty()) return out;
    const std::size_t nf = p.freqHz.size();
    const int m = 9;
    std::vector<double> at;
    for (int i = 0; i < m; ++i) at.push_back(freqPosition(p.freqHz, centreHz * std::pow(2.0, (i + 0.5) / m - 0.5)));
    const auto level = [&](const SpeakerPolar::Plane &q, double a) {
        double sum = 0.0;
        for (double k : at) sum += std::pow(10.0, 0.1 * planeDb(q, nf, a, k));
        return 10.0 * std::log10(sum / m);
    };
    const bool round = p.vertical.angle_deg.empty();
    const double h0 = level(p.horizontal, 0.0), v0 = round ? h0 : level(p.vertical, 0.0);
    for (int a = -180; a <= 180; ++a) {
        const double x = level(p.horizontal, a) - h0;
        out.h.push_back(x);
        out.v.push_back(round ? x : level(p.vertical, a) - v0);
    }
    out.q = directivityFactor(out);
    return out;
}

SpeakerBand bandFromCoverage(double horizontal_deg, double vertical_deg)
{
    SpeakerBand out;
    if (!(horizontal_deg > 0.0 && vertical_deg > 0.0)) return out;
    const auto db = [](double a, double w) { return std::max(-6.0 * (2.0 * a / w) * (2.0 * a / w), -20.0); };
    for (int a = -180; a <= 180; ++a) {
        out.h.push_back(db(a, horizontal_deg));
        out.v.push_back(db(a, vertical_deg));
    }
    out.q = directivityFactor(out);
    return out;
}

SpeakerBand bandFromFirstOrder(double a)
{
    SpeakerBand out;
    for (int d = -180; d <= 180; ++d) {
        const double r = a + (1.0 - a) * std::cos(d * kDeg);
        out.h.push_back(levelDb(r * r));
    }
    out.v = out.h;
    out.q = 1.0 / (a * a + (1.0 - a) * (1.0 - a) / 3.0);
    return out;
}

SpeakerBand bandFromPiston(double diameter_m, double centreHz, double soundSpeed)
{
    SpeakerBand out;
    if (!(diameter_m > 0.0 && centreHz > 0.0 && soundSpeed > 0.0)) return out;
    const std::vector<double> f = octave(centreHz);
    out.h.assign(361, levelDb(0.0));
    double inverse = 0.0;
    for (double hz : f) {
        const double ka = kPi * hz * diameter_m / soundSpeed;
        // ka が小さいところは差が桁落ちするので級数で
        inverse += ka < 0.05 ? 0.5 - ka * ka / 12.0 : (1.0 - besselJ1(2.0 * ka) / ka) / (ka * ka);
    }
    for (int d = 0; d <= 90; ++d) {
        double sum = 0.0;
        for (double hz : f) {
            const double x = kPi * hz * diameter_m / soundSpeed * std::sin(d * kDeg);
            const double r = x < 1e-6 ? 1.0 : 2.0 * besselJ1(x) / x;
            sum += r * r;
        }
        out.h[std::size_t(180 + d)] = out.h[std::size_t(180 - d)] = levelDb(sum / double(f.size()));
    }
    out.v = out.h;
    out.q = double(f.size()) / inverse;
    return out;
}

SpeakerBand bandFromLineElement(double height_m, double horizontal_deg, double centreHz, double soundSpeed)
{
    SpeakerBand out;
    if (!(height_m > 0.0 && horizontal_deg > 0.0 && centreHz > 0.0 && soundSpeed > 0.0)) return out;
    const std::vector<double> f = octave(centreHz);
    const auto vertical = [&](double s) {          // s = sin(仰角)
        double sum = 0.0;
        for (double hz : f) {
            const double x = kPi * hz * height_m * s / soundSpeed, r = std::fabs(x) < 1e-6 ? 1.0 : std::sin(x) / x;
            sum += r * r;
        }
        return sum / double(f.size());
    };
    out.h = bandFromCoverage(horizontal_deg, horizontal_deg).h;
    double around = 0.0, up = 0.0;
    for (int i = 0; i < 360; ++i) around += std::pow(10.0, 0.1 * out.h[std::size_t(i)]) / 360.0;
    const int n = 4000;                            // ∫ v dΩ の仰角の部分。s = sin(仰角) は一様
    for (int i = 0; i < n; ++i) up += vertical((i + 0.5) / n) / n;
    for (int d = -180; d <= 180; ++d) {
        const double level = levelDb(vertical(std::sin(d * kDeg)));
        out.v.push_back(std::max(level + (std::abs(d) > 90 ? out.h[0] : 0.0), levelDb(0.0)));
    }
    out.separable = true;
    out.q = 1.0 / (around * up);
    return out;
}

std::string polarTableText(const std::vector<double> &centreHz, const std::vector<SpeakerBand> &bands)
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "plane,angle";
    for (double f : centreHz) out << ',' << f;
    out << '\n';
    for (int side = 0; side < 2; ++side)
        for (int d = -180; d <= 180; ++d) {
            out << (side ? 'V' : 'H') << ',' << d;
            for (const SpeakerBand &b : bands) {
                const std::vector<double> &c = side ? b.v : b.h;
                out << ',' << (c.empty() ? 0.0 : std::round(100.0 * c[std::size_t(180 + d)]) / 100.0);
            }
            out << '\n';
        }
    return out.str();
}

} // namespace acoustics
} // namespace ofd
