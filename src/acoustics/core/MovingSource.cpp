// MovingSource.cpp — 動く音源
#include "MovingSource.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <thread>

#include "ConvolutionEngine.h"
#include "Fft.h"

namespace ofd {
namespace acoustics {

namespace {
const double kPi = 3.14159265358979323846;
const int kPerKernel = 5;                  // 耳の応答を計算し直す間隔 (位置の間隔 1 ms の何倍か)
const int kKernelsPerBlock = 100;
const int kGroups = 8;                     // 経路の組。組ごとに足してから順に合わせるので、スレッドの数で結果は変わらない

double dist(const double a[3], const double b[3])
{
    return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

// 正面の方位が angle の頭から見た向きへ。c, s = cos, sin
void turn(double *v, double c, double s)
{
    const double x = v[0];
    v[0] = c * x + s * v[1];
    v[1] = -s * x + c * v[1];
}

struct Tick { double v[3]; double gain[kIsmBands]; double front; };        // 受音点から見た鏡像の位置、強さ (1/r を含む)、届く時の正面 [rad]

// 1 本の経路の、頭の応答の途中の値。位置がほとんど変わらなければ使い回す
struct EarState {
    bool ready = false, near = false;
    double d[3] = { 0, 0, 0 }, r = 0.0;
    double extra[2] = { 0.0, 0.0 };
    std::vector<double> fir[2];
};
} // namespace

MotionCheck checkMotion(const ShoeboxRoom &room, const double receiver[3], const Trajectory &where, double seconds, double headRadius)
{
    MotionCheck m;
    double was[3] = { 0, 0, 0 };
    const long long n = (long long)std::ceil(std::max(seconds, 0.0) * 1000.0);
    for (long long i = 0; i <= n; ++i) {
        const double t = double(i) * 1e-3;
        double p[3];
        where(t, p);
        const auto bad = [&](MotionProblem q) { m.problem = q; m.seconds = t; return m; };
        for (int k = 0; k < 3; ++k) if (!std::isfinite(p[k])) return bad(MotionProblem::NotFinite);
        for (int k = 0; k < 3; ++k) if (p[k] < 0.0 || p[k] > room.size[k]) return bad(MotionProblem::OutsideRoom);
        const double r = dist(p, receiver);
        m.nearest = std::min(m.nearest, r);
        if (headRadius > 0.0 && r <= headRadius * kNearestRadii) return bad(MotionProblem::InsideHead);
        if (i > 0) {
            const double v = dist(p, was) * 1000.0;
            m.fastest = std::max(m.fastest, v);
            if (v > kFastestSource) return bad(MotionProblem::TooFast);
        }
        std::copy(p, p + 3, was);
    }
    return m;
}

AcousticResult<MovingAudio> renderMovingSource(const ShoeboxRoom &room, const IsmSource &source, const Trajectory &where,
                                               const double receiver[3], const std::vector<double> &dry, const MovingConfig &c,
                                               const std::function<bool(double)> &progress)
{
    typedef AcousticResult<MovingAudio> R;
    typedef std::complex<double> C;
    const auto bad = [](const char *why) { return R::error(AcousticErrorCode::InvalidArgument, why); };
    const double fs = c.rir.sampleRateHz;
    if (dry.empty() || dry.size() > kMovingMaxSamples || !where || !(fs >= 32000.0) || !(fs <= 400000.0) || c.movingOrder < 0
        || c.movingOrder > 6 || !(c.spacing_m > 0.0) || c.maxPoints < 1)
        return bad("moving source: bad settings");
    for (double v : dry) if (!std::isfinite(v)) return bad("moving source: not finite");
    const bool ears = c.rir.format == SpatialFormat::Binaural;
    const double seconds = double(dry.size()) / fs;
    MovingAudio out;
    out.motion = checkMotion(room, receiver, where, seconds, ears ? c.rir.head.radius : 0.0);
    if (out.motion.problem != MotionProblem::None) return bad("moving source: path");
    const int nch = int(spatialChannelNames(c.rir.format).size());
    // 音源が止まっている始めと終わりの余白 (帯域に分けた波形の裾)
    const long long pad = (long long)std::ceil(0.05 * fs), count = (long long)dry.size() + 2 * pad;
    const auto position = [&](long long n, double p[3]) { where(std::min(std::max(double(n - pad) / fs, 0.0), seconds), p); };

    const bool turns = bool(c.facing);
    const auto facing = [&](double t) { return turns ? c.facing(std::max(t, 0.0)) : c.rir.facing_deg; };
    if (turns) for (double t = 0.0; t <= seconds + 0.5; t += 0.001) if (!std::isfinite(facing(t))) return bad("moving source: facing");
    const auto aim = [&](IsmSource *s) { if (c.aimAtReceiver) for (int k = 0; k < 3; ++k) s->aim[k] = receiver[k] - s->pos[k]; };

    // ── 残りの響き: 止まった RIR を何点かで ──
    // 位置と正面の向きの組。30° の違いを、位置の間隔 1 つ分とみなす
    typedef std::array<double, 4> Node;
    std::vector<Node> node;
    double spacing = c.spacing_m;
    const auto apart = [&](const Node &a, const Node &b) {
        const double d = dist(a.data(), b.data());
        if (!turns) return d;
        const double q = std::remainder(a[3] - b[3], 360.0) / 30.0 * c.spacing_m;
        return std::sqrt(d * d + q * q);
    };
    const auto state4 = [&](double t) {
        Node p;
        where(std::min(t, seconds), p.data());
        p[3] = facing(t);
        return p;
    };
    for (;;) {
        node.clear();
        for (double t = 0.0; t <= seconds; t += 0.01) {
            const Node p = state4(t);
            double near = 1e300;
            for (const Node &q : node) near = std::min(near, apart(p, q));
            if (near > spacing) node.push_back(p);
        }
        if (node.size() <= std::size_t(turns ? 2 * c.maxPoints : c.maxPoints)) break;
        spacing *= 1.25;
    }
    out.points = int(node.size());
    const int step = int(fs * 1e-3 + 0.5);                                         // 位置を計算する間隔 [標本]
    const std::size_t dryTicks = dry.size() / std::size_t(step) + 2;
    std::vector<std::vector<double>> share(node.size(), std::vector<double>(dryTicks, 1.0));
    if (node.size() > 1) for (std::size_t i = 0; i < dryTicks; ++i) {
        const Node p = state4(double(i) * step / fs);
        double sum = 0.0;
        for (std::size_t k = 0; k < node.size(); ++k) {
            const double q = std::max(1.25 * spacing - apart(p, node[k]), 0.0);
            share[k][i] = q * q;
            sum += q * q;
        }
        for (std::size_t k = 0; k < node.size(); ++k) share[k][i] = sum > 0.0 ? std::sqrt(share[k][i] / sum) : 0.0;
    }
    out.audio.sampleRateHz = fs;
    out.audio.channels.assign(std::size_t(nch), std::vector<double>());
    const double tailWork = 0.4;
    for (std::size_t k = 0; k < node.size(); ++k) {
        SpatialRirConfig rc = c.rir;
        rc.skipOrder = c.movingOrder;
        IsmSource s = source;
        std::copy(node[k].begin(), node[k].begin() + 3, s.pos);
        aim(&s);
        rc.facing_deg = node[k][3];
        const AcousticResult<SpatialRir> h = renderSpatialRir(room, { s }, receiver, rc, [&](double q) {
            return !progress || progress(tailWork * (double(k) + 0.8 * q) / double(node.size()));
        });
        if (!h.success()) return R::error(h.errorCode(), h.message());
        if (k == 0 || h.value().rir.sampleCount() > out.tail.rir.sampleCount()) out.tail = h.value();
        out.tail.shortened = out.tail.shortened || h.value().shortened;
        AudioBuffer in;
        in.sampleRateHz = fs;
        in.channels.assign(1, dry);
        for (std::size_t i = 0; i < dry.size(); ++i) {
            const std::size_t q = i / std::size_t(step);
            const double u = double(i % std::size_t(step)) / step;
            in.channels[0][i] *= share[k][q] + u * (share[k][q + 1] - share[k][q]);
        }
        const AcousticResult<ConvolvedAudio> y = ConvolutionEngine().convolve(in, h.value().rir);
        if (!y.success()) return R::error(y.errorCode(), y.message());
        for (int ch = 0; ch < nch; ++ch) {
            const std::vector<double> &from = y.value().audio.channels[std::size_t(ch)];
            std::vector<double> &to = out.audio.channels[std::size_t(ch)];
            if (to.size() < from.size()) to.resize(from.size(), 0.0);
            for (std::size_t i = 0; i < from.size(); ++i) to[i] += from[i];
        }
    }

    // ── 帯域に分ける (和は元の波形)。0〜pad の前と後ろに裾が入る ──
    std::vector<std::vector<float>> band(std::size_t(kIsmBands), std::vector<float>(std::size_t(count), 0.0f));
    {
        // 長い音でも記憶域が増えないよう、区切って変換して足す (裾の長さは前後とも pad)
        const std::size_t n = nextPowerOfTwo(std::max<std::size_t>(std::size_t(8 * pad), 65536)), piece = n - std::size_t(2 * pad);
        std::vector<double> weight(n * std::size_t(kIsmBands));
        for (std::size_t i = 0; i < n; ++i) spatialBandWeights(double(std::min(i, n - i)) * fs / double(n), &weight[i * std::size_t(kIsmBands)]);
        for (std::size_t at = 0; at < dry.size(); at += piece) {
            std::vector<C> x(n, C(0.0, 0.0)), y(n);
            for (std::size_t i = 0; i < std::min(piece, dry.size() - at); ++i) x[i + std::size_t(pad)] = dry[at + i];
            fftForward(x);
            for (int b = 0; b < kIsmBands; b += 2) {
                for (std::size_t i = 0; i < n; ++i) {
                    const double *w = &weight[i * std::size_t(kIsmBands) + std::size_t(b)];
                    y[i] = x[i] * C(w[0], w[1]);
                }
                fftInverse(y);
                for (std::size_t i = 0; i < std::min(n, std::size_t(count) - at); ++i) {
                    band[std::size_t(b)][at + i] += float(y[i].real());
                    band[std::size_t(b + 1)][at + i] += float(y[i].imag());
                }
            }
        }
    }

    // ── 動く経路 ──
    const int order = c.rir.maxOrder < 0 ? c.movingOrder : std::min(c.movingOrder, c.rir.maxOrder);
    const double reach = 2.0 * (order + 2) * (room.size[0] + room.size[1] + room.size[2]);
    const EarModel model(c.rir.head, ears ? c.rir.measured : nullptr, room.soundSpeed, fs, turns ? 0.0 : c.rir.facing_deg);
    const ChannelPanner panner(c.rir.format, turns ? 0.0 : c.rir.facing_deg);
    const FractionalDelay delay;
    const int span = kPerKernel * step;                                             // 耳の応答の間隔 [標本]
    const long long blockSamples = (long long)span * kKernelsPerBlock;
    std::vector<std::vector<Tick>> tick(std::size_t(kKernelsPerBlock * kPerKernel + 1));      // [時刻][経路]
    std::vector<EarState> state;                                                    // ブロックの始めの値
    std::vector<std::vector<double>> part[kGroups];
    const int hands = int(std::min<unsigned>(std::max(1u, std::thread::hardware_concurrency()), unsigned(kGroups)));
    for (long long from = 0; from < count; from += blockSamples) {
        double far = 0.0;
        for (std::size_t i = 0; i < tick.size(); ++i) {
            IsmSource s = source;
            s.delaySeconds = 0.0;
            position(from + (long long)i * step, s.pos);
            aim(&s);
            const double sent = double(from + (long long)i * step - pad) / fs + source.delaySeconds;
            tick[i].clear();
            const bool ok = forEachImage(room, s, receiver, order, reach, [&](const ImagePath &p) {
                Tick t;
                for (int k = 0; k < 3; ++k) t.v[k] = p.from[k] * p.distance;
                for (int b = 0; b < kIsmBands; ++b) {
                    double stay = 1.0;
                    for (int w = 0; w < 6; ++w) if (p.hit[w] > 0) stay *= std::pow(1.0 - room.scatter[w][b], p.hit[w]);
                    t.gain[b] = p.gain[b] * std::sqrt(stay);
                }
                t.front = turns ? facing(sent + p.distance / room.soundSpeed) * kPi / 180.0 : 0.0;
                far = std::max(far, p.distance);
                tick[i].push_back(t);
                return true;
            });
            if (!ok || tick[i].size() != tick[0].size()) return bad("moving source: room");
        }
        const std::size_t paths = tick[0].size();
        state.resize(paths);
        const std::size_t length = std::size_t(blockSamples) + std::size_t((far / room.soundSpeed + 0.003) * fs) + std::size_t(model.taps() + 128);
        const long long origin = -(long long)(64 + model.pre() + std::ceil(0.002 * fs));      // part の 0 番目の、ブロックの頭からの位置
        const long long last = std::min(blockSamples, count - from);
        const std::size_t space = length + std::size_t(source.delaySeconds * fs) + 64;

        // tick[i] の経路 p の、頭から見た位置
        const auto seen = [&](std::size_t i, std::size_t p, double v[3]) {
            std::copy(tick[i][p].v, tick[i][p].v + 3, v);
            if (turns) turn(v, std::cos(tick[i][p].front), std::sin(tick[i][p].front));
        };
        const auto one = [&](std::size_t p, std::vector<std::vector<double>> &sum) {
            std::vector<double> s(std::size_t(last), 0.0), r(s), d(std::size_t(3 * last), 0.0), z;
            for (long long n = 0; n < last; ++n) {
                const std::size_t q = std::size_t(n / step);
                const double u = double(n % step) / step;
                const Tick &a = tick[q][p], &b = tick[q + 1][p];
                double y = 0.0, v[3], r2 = 0.0;
                for (int k = 0; k < kIsmBands; ++k) y += (a.gain[k] + u * (b.gain[k] - a.gain[k])) * band[std::size_t(k)][std::size_t(from + n)];
                for (int k = 0; k < 3; ++k) { v[k] = a.v[k] + u * (b.v[k] - a.v[k]); r2 += v[k] * v[k]; }
                s[std::size_t(n)] = y;
                r[std::size_t(n)] = std::sqrt(r2);
                if (turns) {
                    const double front = a.front + u * (b.front - a.front);
                    turn(v, std::cos(front), std::sin(front));
                }
                for (int k = 0; k < 3; ++k) d[std::size_t(3 * n + k)] = v[k] / std::max(r[std::size_t(n)], 1e-9);
            }
            const double wait = source.delaySeconds;
            double bit[FractionalDelay::kTaps];
            if (!ears) {
                std::vector<double> g0(std::size_t(nch), 1.0), g1(g0);
                for (long long n = 0; n < last; ++n) {
                    if (n % step == 0) {
                        const std::size_t q = std::size_t(n / step);
                        for (int e = 0; e < 2; ++e) {
                            double u[3], a[3] = { 0, 0, 0 };
                            seen(q + std::size_t(e), p, a);
                            const double len = std::max(std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]), 1e-9);
                            for (int k = 0; k < 3; ++k) u[k] = a[k] / len;
                            panner.gains(u, (e ? g1 : g0).data());
                        }
                    }
                    const double u = double(n % step) / step, at = double(n) + (r[std::size_t(n)] / room.soundSpeed + wait) * fs;
                    const long long start = delay.weights(at, bit) - origin;
                    for (int ch = 0; ch < nch; ++ch) {
                        const double g = (g0[std::size_t(ch)] + u * (g1[std::size_t(ch)] - g0[std::size_t(ch)])) * s[std::size_t(n)];
                        if (g == 0.0) continue;
                        double *o = &sum[std::size_t(ch)][std::size_t(start)];
                        for (int i = 0; i < FractionalDelay::kTaps; ++i) o[i] += g * bit[i];
                    }
                }
                return;
            }
            // j 番目の応答が受け持つのは、前後の区間の三角の重み
            EarState now = state[p], next;
            const auto compute = [&](int j, const EarState &was, EarState *e) {
                double a[3] = { 0, 0, 0 };
                seen(std::size_t(j * kPerKernel), p, a);
                const double len = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
                double u[3], bend = 0.0;
                for (int k = 0; k < 3; ++k) { u[k] = a[k] / std::max(len, 1e-9); bend += (u[k] - was.d[k]) * (u[k] - was.d[k]); }
                if (was.ready && bend < 1e-5 && std::fabs(len - was.r) < 2e-3 * was.r && model.isNear(len) == was.near) { *e = was; return; }
                e->ready = true;
                e->r = len;
                std::copy(u, u + 3, e->d);
                e->near = model.isNear(len);
                for (int k = 0; k < 2; ++k) {
                    e->extra[k] = model.measuredDelay(k, u, len);
                    e->fir[k].resize(std::size_t(model.taps()));
                    model.fir(k, u, len, e->fir[k].data());
                }
            };
            if (!now.ready) compute(0, EarState(), &now);
            EarState before = now;
            for (int j = 0; j <= kKernelsPerBlock && (long long)(j - 1) * span < last; ++j) {
                if (j < kKernelsPerBlock) compute(j + 1, now, &next);
                else next = now;
                const long long lo = std::max<long long>((long long)(j - 1) * span, 0), hi = std::min<long long>((long long)(j + 1) * span, last);
                for (int e = 0; e < 2 && lo < hi; ++e) {
                    const auto arrives = [&](long long n) {
                        const double u = std::fabs(double(n - (long long)j * span)) / span;
                        const EarState &other = n < (long long)j * span ? before : next;
                        return double(n) + (r[std::size_t(n)] / room.soundSpeed + wait
                                            + model.sphereArrival(now.near, e, &d[std::size_t(3 * n)], r[std::size_t(n)])
                                            + now.extra[e] + u * (other.extra[e] - now.extra[e])) * fs;
                    };
                    const double t0 = arrives(lo), t1 = arrives(hi - 1);
                    const long long base = (long long)std::floor(std::min(t0, t1)) - 64;
                    z.assign(std::size_t(std::fabs(t1 - t0)) + 192, 0.0);
                    std::size_t used = 0;
                    for (long long n = lo; n < hi; ++n) {
                        const double w = 1.0 - std::fabs(double(n - (long long)j * span)) / span;
                        const long long start = delay.weights(arrives(n), bit) - base;
                        if (start < 0) continue;
                        if (std::size_t(start) + FractionalDelay::kTaps > z.size()) z.resize(std::size_t(start) + 64, 0.0);
                        const double g = w * s[std::size_t(n)];
                        for (int i = 0; i < FractionalDelay::kTaps; ++i) z[std::size_t(start + i)] += g * bit[i];
                        used = std::max(used, std::size_t(start) + FractionalDelay::kTaps);
                    }
                    const std::vector<double> &h = now.fir[e];
                    const long long shift = base - model.pre() - origin;
                    double *o = sum[std::size_t(e)].data();
                    for (std::size_t i = 0; i < used; ++i) {
                        const long long to = shift + (long long)i;
                        if (z[i] == 0.0 || to < 0 || std::size_t(to) + h.size() > space) continue;
                        const double g = z[i];
                        for (std::size_t k = 0; k < h.size(); ++k) o[std::size_t(to) + k] += g * h[k];
                    }
                }
                if (j < kKernelsPerBlock) { before = now; now = next; }
            }
            state[p] = now;                                                      // 次のブロックの 0 番目
        };
        std::vector<std::thread> crew;
        std::atomic<bool> broken(false);
        const auto work = [&](int hand) {
            try {                                                                   // メモリ不足をスレッドの外へ漏らさない
                for (int g = hand; g < kGroups; g += hands) {
                    part[g].assign(std::size_t(nch), std::vector<double>(space, 0.0));
                    for (std::size_t p = std::size_t(g); p < paths; p += std::size_t(kGroups)) one(p, part[g]);
                }
            } catch (...) { broken = true; }
        };
        for (int h = 1; h < hands; ++h) crew.emplace_back(work, h);
        work(0);
        for (std::thread &t : crew) t.join();
        if (broken) return bad("moving source: no memory");
        const long long begin = from - pad + origin;
        for (int g = 0; g < kGroups; ++g) for (int ch = 0; ch < nch; ++ch) {
            const std::vector<double> &a = part[g][std::size_t(ch)];
            std::vector<double> &to = out.audio.channels[std::size_t(ch)];
            for (std::size_t i = 0; i < a.size(); ++i) {
                const long long k = begin + (long long)i;
                if (k >= 0 && std::size_t(k) < to.size()) to[std::size_t(k)] += a[i];
            }
        }
        if (progress && !progress(tailWork + (1.0 - tailWork) * std::min(double(from + blockSamples) / double(count), 1.0)))
            return bad("moving source: cancelled");
    }
    return R::ok(std::move(out));
}

} // namespace acoustics
} // namespace ofd
