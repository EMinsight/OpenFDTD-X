// CalibratorTone.cpp — 校正器の録音の測定。
#include "CalibratorTone.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <deque>

namespace ofd {
namespace acoustics {
namespace calibrator {
namespace {

const double kPi = 3.14159265358979323846;
typedef std::complex<double> Cplx;

// 周波数 f の成分を、長さ 2·hop のハン窓で hop ごとに取り出す (正弦波なら絶対値は振幅の半分)。
// 位相は先頭の標本を 0 とした時刻で測る。
std::vector<Cplx> track(const std::vector<double> &x, std::size_t first, std::size_t count, std::size_t hop, double f, double fs)
{
    std::vector<Cplx> z;
    const std::size_t size = 2 * hop;
    if (count < size) return z;
    std::vector<double> window(size);
    for (std::size_t i = 0; i < size; ++i) window[i] = 0.5 - 0.5 * std::cos(kPi * double(i) / double(hop));
    const double w = 2.0 * kPi * f / fs;
    const Cplx turn(std::cos(w), -std::sin(w));
    for (std::size_t at = 0; at + size <= count; at += hop) {
        const double start = std::fmod(w * double(at), 2.0 * kPi);
        Cplx phase(std::cos(start), -std::sin(start)), sum(0.0, 0.0);
        for (std::size_t i = 0; i < size; ++i) {
            sum += window[i] * x[first + at + i] * phase;
            phase *= turn;
        }
        z.push_back(sum / double(hop));              // 窓の和は hop
    }
    return z;
}

// |z| の最大と最小の比が limit に収まる一番長い連なり [from, to)
void steadiest(const std::vector<double> &a, double limit, std::size_t &from, std::size_t &to)
{
    from = to = 0;
    std::deque<std::size_t> high, low;
    std::size_t begin = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (!(a[i] > 0.0)) {                         // 無音で切る
            high.clear();
            low.clear();
            begin = i + 1;
            continue;
        }
        while (!high.empty() && a[high.back()] <= a[i]) high.pop_back();
        while (!low.empty() && a[low.back()] >= a[i]) low.pop_back();
        high.push_back(i);
        low.push_back(i);
        while (a[high.front()] > limit * a[low.front()]) {
            ++begin;
            if (high.front() < begin) high.pop_front();
            if (low.front() < begin) low.pop_front();
        }
        if (i + 1 - begin > to - from) {
            from = begin;
            to = i + 1;
        }
    }
}

} // namespace

Result measure(const std::vector<double> &x, double fs, double nominalLevelDb, double nominal_Hz)
{
    Result r;
    if (!(nominal_Hz > 0.0) || !(fs >= 4.0 * nominal_Hz) || !std::isfinite(fs) || !std::isfinite(nominalLevelDb)) return r;
    // 窓は 20 周期。隣の窓との位相の進みから、±5 % までの周波数のずれが一意に決まる
    const std::size_t hop = std::size_t(std::floor(10.0 * fs / nominal_Hz + 0.5));
    std::vector<Cplx> z = track(x, 0, x.size(), hop, nominal_Hz, fs);
    std::vector<double> size(z.size());
    for (std::size_t i = 0; i < z.size(); ++i) size[i] = std::abs(z[i]);
    std::size_t from = 0, to = 0;
    steadiest(size, std::pow(10.0, 0.5 / 20.0), from, to);
    // 揃った区間が無いのは、録音が短いか、そもそも校正器の周波数の音が主でないか
    double all = 0.0, near = 0.0;
    for (double v : x) all += v * v;
    for (double a : size) near += 2.0 * a * a * double(hop);
    const Problem absent = near < 0.1 * all && !z.empty() ? Problem::NoTone : Problem::TooShort;
    r.problem = absent;
    // 端の窓には立ち上がりや取り外しが少し入るので除く
    if (to - from < 6) return r;
    from += 2;
    to -= 2;
    const std::size_t first = from * hop, count = (to - from + 1) * hop;
    r.from_s = double(first) / fs;
    r.to_s = double(first + count) / fs;
    if (double(count) < fs) return r;

    Cplx advance(0.0, 0.0);
    for (std::size_t i = from; i + 1 < to; ++i) advance += z[i + 1] * std::conj(z[i]);
    r.frequency_Hz = nominal_Hz + std::arg(advance) / (2.0 * kPi * double(hop) / fs);

    // 測った周波数でやり直す (窓の感度が落ちない)
    z = track(x, first, count, hop, r.frequency_Hz, fs);
    // 雑音とひずみは全体から音を引いて出す。半端な周期が残らないよう、どちらも同じハン窓で重みを付ける
    const auto weight = [count](double at) { return 0.5 - 0.5 * std::cos(2.0 * kPi * at / double(count)); };
    double tone = 0.0, high = 0.0, low = 0.0, weighted = 0.0, sum = 0.0;
    for (std::size_t i = 0; i < z.size(); ++i) {
        const double p = 2.0 * std::norm(z[i]);      // 正弦波の 2 乗平均
        tone += p;
        const double w = weight(double((i + 1) * hop));
        weighted += w * p;
        sum += w;
        high = i ? std::max(high, p) : p;
        low = i ? std::min(low, p) : p;
    }
    tone /= double(z.size());
    weighted /= sum;
    double mean = 0.0, square = 0.0, peak = 0.0;
    for (std::size_t i = first; i < first + count; ++i) {
        const double w = weight(double(i - first));
        mean += w * x[i];
        square += w * x[i] * x[i];
        peak = std::max(peak, std::fabs(x[i]));
    }
    mean /= 0.5 * double(count);                     // 窓の和は count / 2
    square = square / (0.5 * double(count)) - mean * mean;
    const double rest = std::max(square - weighted, 1e-12 * weighted);
    r.levelDbfs = 10.0 * std::log10(tone);
    r.spreadDb = 10.0 * std::log10(high / low);
    r.residualDb = 10.0 * std::log10(rest / weighted);
    r.offsetDb = nominalLevelDb - r.levelDbfs;
    r.problem = Problem::NoTone;
    if (!(r.residualDb < -10.0) || std::fabs(r.frequency_Hz / nominal_Hz - 1.0) > 0.04) return r;
    r.problem = peak >= 0.999 ? Problem::FullScale : Problem::None;
    return r;
}

} // namespace calibrator
} // namespace acoustics
} // namespace ofd
