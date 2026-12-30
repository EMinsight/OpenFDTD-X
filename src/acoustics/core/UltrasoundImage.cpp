// UltrasoundImage.cpp
#include "UltrasoundImage.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <thread>

namespace ofd {
namespace acoustics {
namespace ultrasound {

namespace {

const double kPi = 3.14159265358979323846;
const double kLn2 = 0.69314718055994530942;

typedef ArrayBeam::Element Element;

// 0〜n−1 を手分けする。i ごとに書く場所が別なので、本数によらず同じ結果になる
void parallelFor(int n, int threads, const std::function<void(int)> &f)
{
    if (threads <= 0) threads = int(std::thread::hardware_concurrency());
    threads = std::max(1, std::min(threads, std::min(n, 64)));
    std::atomic<int> next(0);
    const auto work = [&] { for (int i = next++; i < n; i = next++) f(i); };
    std::vector<std::thread> pool;
    for (int t = 1; t < threads; ++t) pool.push_back(std::thread(work));
    work();
    for (std::thread &t : pool) t.join();
}

// 4 点の 3 次補間の重み (点 −1, 0, 1, 2、位置 u ∈ [0, 1))
void cubic(double u, float w[4])
{
    w[0] = float(-u * (u - 1.0) * (u - 2.0) / 6.0);
    w[1] = float((u + 1.0) * (u - 1.0) * (u - 2.0) / 2.0);
    w[2] = float(-(u + 1.0) * u * (u - 2.0) / 2.0);
    w[3] = float((u + 1.0) * u * (u - 1.0) / 6.0);
}

// 波形 x を 4 点で補間し、(cr, ci) を掛けて y へ足す。計算の大半がここなので、
// 配列が重ならないことを伝えて、まとめて計算できるようにする
void addDelayed(const float *__restrict xr, const float *__restrict xi, const float *w, float cr, float ci,
                int n, float *__restrict yr, float *__restrict yi)
{
    const float w0 = w[0], w1 = w[1], w2 = w[2], w3 = w[3];
    for (int k = 0; k < n; ++k) {
        const float vr = w0 * xr[k] + w1 * xr[k + 1] + w2 * xr[k + 2] + w3 * xr[k + 3];
        const float vi = w0 * xi[k] + w1 * xi[k + 1] + w2 * xi[k + 2] + w3 * xi[k + 3];
        yr[k] += cr * vr - ci * vi;
        yi[k] += cr * vi + ci * vr;
    }
}

// 中心周波数を引いた波形 (実部と虚部)。時刻 t0 + i dt
struct Channels {
    double t0 = 0.0;
    int count = 0;
    std::vector<float> re, im;     // [受信 × count]
    void resize(int receivers, double from, double to, double dt)
    {
        t0 = from - 3.0 * dt;
        count = int(std::ceil((to - from) / dt)) + 7;
        re.assign(size_t(receivers) * count, 0.0f);
        im.assign(size_t(receivers) * count, 0.0f);
    }
};

struct Setup {
    std::vector<Element> el;
    double c, f0, half, dt, reach, alpha, slope, width;

    // 素子 e から点 (x, z) への距離と、振幅の係数 (裏側は 0)
    double gain(const Element &e, double x, double z, double *distance) const
    {
        const double dx = x - e.x, dz = z - e.z, d = std::sqrt(dx * dx + dz * dz);
        *distance = d;
        const double cosB = d > 0.0 ? (dx * e.nx + dz * e.nz) / d : 0.0;
        if (!(cosB > 0.0)) return 0.0;
        const double v = kPi * f0 / c * width * std::sqrt(std::max(0.0, 1.0 - cosB * cosB));
        return cosB * (v > 1e-6 ? std::sin(v) / v : 1.0) * std::exp(-alpha * d) / d;
    }
};

// 1 回の送信を素子 begin〜end−1 で受けた波形を out へ足す。送るのもこの範囲の素子だけで、
// delay [s] が NaN の素子は送らない
void receive(const Setup &s, const std::vector<double> &delay, const std::vector<Scatterer> &points,
             int begin, int end, Channels *out)
{
    const int n = int(s.el.size());
    const double a = kPi * kPi * s.half * s.half / kLn2;       // 包絡線 e^{−a t²}
    std::vector<double> dist(n), gain(n);
    std::vector<float> ur, ui;
    for (const Scatterer &p : points) {
        double first = 1e300, last = -1e300;
        for (int i = begin; i < end; ++i) {
            gain[i] = s.gain(s.el[i], p.x_m, p.z_m, &dist[i]);
            if (std::isnan(delay[i]) || gain[i] * s.el[i].w == 0.0) continue;
            const double t = delay[i] + dist[i] / s.c;
            first = std::min(first, t);
            last = std::max(last, t);
        }
        if (first > last) continue;
        // 吸収が周波数に比例する分: 中心周波数が下がり、その分だけ減り方がゆるむ
        const double path = 2.0 * std::sqrt(p.x_m * p.x_m + p.z_m * p.z_m), drop = s.slope * path;
        const double shift = -drop * s.half * s.half / (2.0 * kLn2);
        const double lift = std::exp(drop * drop * s.half * s.half / (4.0 * kLn2)) * p.amp;

        // 散乱体に届く送信の波形 (前後に 3 点ずつ 0 を置く)
        const double from = first - s.reach;
        const int m = int(std::ceil((last - first + 2.0 * s.reach) / s.dt)) + 1;
        ur.assign(m + 6, 0.0f);
        ui.assign(m + 6, 0.0f);
        for (int i = begin; i < end; ++i) {
            if (std::isnan(delay[i]) || gain[i] * s.el[i].w == 0.0) continue;
            const double t = delay[i] + dist[i] / s.c;
            const int k0 = std::max(0, int(std::ceil((t - s.reach - from) / s.dt)));
            const int k1 = std::min(m - 1, int(std::floor((t + s.reach - from) / s.dt)));
            // e^{−a u²} と位相を漸化式で進める
            const double u = from + k0 * s.dt - t;
            double g = gain[i] * s.el[i].w * lift * std::exp(-a * u * u);
            double q = std::exp(-a * s.dt * (2.0 * u + s.dt));
            const double r = std::exp(-2.0 * a * s.dt * s.dt);
            const double ph = 2.0 * kPi * (shift * u - s.f0 * t), st = 2.0 * kPi * shift * s.dt;
            double cr = std::cos(ph), ci = std::sin(ph);
            const double sr = std::cos(st), si = std::sin(st);
            for (int k = k0; k <= k1; ++k) {
                ur[k + 3] += float(g * cr);
                ui[k + 3] += float(g * ci);
                g *= q;
                q *= r;
                const double x = cr * sr - ci * si;
                ci = cr * si + ci * sr;
                cr = x;
            }
        }
        // 各素子へ、距離の分だけ遅らせて足す
        for (int j = begin; j < end; ++j) {
            if (gain[j] == 0.0) continue;
            const double t = dist[j] / s.c, at = (from + t - out->t0) / s.dt, base = std::ceil(at);
            if (base + m < 0.0 || base - 2.0 >= out->count) continue;       // 画像の外
            float w[4];
            cubic(base - at, w);                       // 出力の点 base + k は、波形の点 k と k + 1 の間
            const double ph = -2.0 * kPi * s.f0 * t;
            const float cr = float(gain[j] * std::cos(ph)), ci = float(gain[j] * std::sin(ph));
            const int b = int(base), k0 = std::max(-2, -b), k1 = std::min(m, out->count - 1 - b);
            if (k1 < k0) continue;
            const size_t row = size_t(j - begin) * out->count + size_t(b + k0);
            addDelayed(&ur[k0 + 2], &ui[k0 + 2], w, cr, ci, k1 - k0 + 1, &out->re[row], &out->im[row]);
        }
    }
}

// 受信 ch の時刻 t の値に (cr, ci) を掛けて (sr, si) へ足す。(cr, ci) は中心周波数の位相と重み
inline void sample(const Channels &ch, int receiver, double t, double dt, float cr, float ci,
                   float *sr, float *si)
{
    const double at = (t - ch.t0) / dt;
    if (!(at >= 1.0) || at + 3.0 > ch.count) return;
    const int k = int(at);
    float w[4];
    cubic(at - k, w);
    const float *re = &ch.re[size_t(receiver) * ch.count + k - 1];
    const float *im = &ch.im[size_t(receiver) * ch.count + k - 1];
    const float vr = w[0] * re[0] + w[1] * re[1] + w[2] * re[2] + w[3] * re[3];
    const float vi = w[0] * im[0] + w[1] * im[1] + w[2] * im[2] + w[3] * im[3];
    *sr += cr * vr - ci * vi;
    *si += cr * vi + ci * vr;
}

bool stopped(const ImageControl *c) { return c && c->cancel.load(); }

// 走査線ごとに送信の焦点を作る画像。素子 i で送り素子 j で受けた波形 s_ij を 1 回だけ作り
// (送受を入れ替えても同じなので j ≥ i だけ)、走査線ごとに遅延を付けて足す。
// 走査線の座標で画像を作ってから、縦横の画像へ直す
bool scanLines(const ImageInput &in, Setup s, const std::vector<Scatterer> &points,
               ImageControl *control, UltrasoundImage *out)
{
    const ArrayBeamInput &a = in.array;
    const int n = int(s.el.size());                    // 1 本の走査線に使う素子の数
    const double R = in.sector ? 0.0 : a.radius_m;     // 走査線が集まる点までの距離
    const bool fan = in.sector || R > 0.0;
    // 開口を 1 素子ずつずらす。画像の中央に走査線が 1 本来る数にする
    const int lines = in.sector ? in.lines : 2 * int(in.halfWidth_m / a.pitch_m + 1e-9) + 1;
    const double half = in.sector ? in.halfSector_deg * kPi / 180.0
                                  : 0.5 * (lines - 1) * a.pitch_m / (R > 0.0 ? R : 1.0);
    const double span = in.depth1_m - in.depth0_m;
    const int rows = std::max(in.rows, int(std::ceil(span / (0.5 * s.c * s.dt))) + 1);
    const double dr = span / (rows - 1), dl = 2.0 * half / (lines - 1);

    const std::vector<Element> aperture = s.el;
    if (!in.sector) {                                  // 走査の全体に要るアレイ
        s.el.clear();
        for (int i = 0; i < n + lines - 1; ++i) {
            const double at = (i - 0.5 * (n + lines - 2)) * a.pitch_m, q = R > 0.0 ? at / R : 0.0;
            Element e;
            e.nx = std::sin(q);
            e.nz = std::cos(q);
            e.x = R > 0.0 ? R * e.nx : at;
            e.z = R > 0.0 ? R * (e.nz - 1.0) : 0.0;
            e.w = 1.0;
            s.el.push_back(e);
        }
    }
    for (Element &e : s.el) e.w = 1.0;                 // 重みは走査線を作るときに掛ける
    const int all = int(s.el.size());
    out->elements = all;

    // 開口の素子 k の、深さの点 r での送信の時刻 (遅延を引いた値) と受信の時刻、その位相
    struct Delays { std::vector<double> tx, rx; std::vector<float> tr, ti, rr, ri; };
    const auto delays = [&](double steer, Delays *d) {
        const size_t size = size_t(rows) * n;
        d->tx.resize(size); d->rx.resize(size);
        d->tr.resize(size); d->ti.resize(size); d->rr.resize(size); d->ri.resize(size);
        const double ux = std::sin(steer), uz = std::cos(steer);
        for (int k = 0; k < n; ++k) {
            const Element &e = aperture[k];
            const double late = a.txFocus ? a.focus_m - std::hypot(a.focus_m * ux - e.x, a.focus_m * uz - e.z)
                                          : e.x * ux + e.z * uz;
            for (int r = 0; r < rows; ++r) {
                const double z = in.depth0_m + r * dr, f = a.rxDynamic ? z : a.focus_m;
                const size_t q = size_t(r) * n + k;
                d->tx[q] = (z - late) / s.c;
                d->rx[q] = (std::hypot(f * ux - e.x, f * uz - e.z) + (z - f)) / s.c;
                const double p = 2.0 * kPi * s.f0 * d->tx[q], v = 2.0 * kPi * s.f0 * d->rx[q];
                d->tr[q] = float(e.w * std::cos(p));
                d->ti[q] = float(e.w * std::sin(p));
                d->rr[q] = float(e.w * std::cos(v));
                d->ri[q] = float(e.w * std::sin(v));
            }
        }
    };
    const auto steerOf = [&](int l) { return in.sector ? -half + l * dl : a.steer_deg * kPi / 180.0; };
    Delays shared;
    delays(steerOf(0), &shared);
    // 要る時刻の範囲。どの素子の時刻も向きについて単調で、素子は左右対称なので、いちばん端の
    // 走査線 (steerOf(0)) の範囲が全部の走査線を含む
    const auto range = [](const std::vector<double> &v) { return std::minmax_element(v.begin(), v.end()); };
    const double from = *range(shared.tx).first + *range(shared.rx).first;
    const double to = *range(shared.tx).second + *range(shared.rx).second;

    const double bytes = ((to - from) / s.dt + 7.0) * n * 8.0;
    const int batch = std::max(1, std::min(all, int(std::min(32.0, 2.56e8 / bytes))));
    if (control) control->total = all + (all + batch - 1) / batch * lines;
    std::vector<float> re(size_t(lines) * rows, 0.0f), im(size_t(lines) * rows, 0.0f);
    std::vector<Channels> data(batch);
    for (int first = 0; first < all; first += batch) {
        const int count = std::min(batch, all - first);
        parallelFor(count, in.threads, [&](int b) {
            if (stopped(control)) return;
            const int i = first + b, end = std::min(all, i + n);
            std::vector<double> delay(all, std::numeric_limits<double>::quiet_NaN());
            delay[i] = 0.0;
            data[b].resize(end - i, from, to, s.dt);
            receive(s, delay, points, i, end, &data[b]);
            if (control) ++control->done;
        });
        parallelFor(lines, in.threads, [&](int l) {
            if (stopped(control)) return;
            Delays own;
            if (in.sector) delays(steerOf(l), &own);
            const Delays &d = in.sector ? own : shared;
            const int left = in.sector ? 0 : l;        // 開口の最初の素子
            for (int b = 0; b < count; ++b) {
                const int i = first + b - left;
                if (i < 0 || i >= n) continue;
                for (int r = 0; r < rows; ++r) {
                    const size_t q = size_t(r) * n;
                    // 素子 i で送った分と、素子 i で受けた分 (送った素子は j)
                    float ar = 0.0f, ai = 0.0f, br = 0.0f, bi = 0.0f;
                    for (int j = i; j < n; ++j) {
                        sample(data[b], j - i, d.tx[q + i] + d.rx[q + j], s.dt, d.rr[q + j], d.ri[q + j], &ar, &ai);
                        if (j > i)
                            sample(data[b], j - i, d.tx[q + j] + d.rx[q + i], s.dt, d.tr[q + j], d.ti[q + j], &br, &bi);
                    }
                    re[size_t(l) * rows + r] += d.tr[q + i] * ar - d.ti[q + i] * ai + d.rr[q + i] * br - d.ri[q + i] * bi;
                    im[size_t(l) * rows + r] += d.tr[q + i] * ai + d.ti[q + i] * ar + d.rr[q + i] * bi + d.ri[q + i] * br;
                }
            }
            if (control) ++control->done;
        });
        if (stopped(control)) return false;
    }
    std::vector<float> polar(re.size());
    for (int r = 0; r < rows; ++r) {
        const double g = in.tgc ? std::exp(2.0 * s.alpha * (in.depth0_m + r * dr)) : 1.0;
        for (int l = 0; l < lines; ++l) {
            const size_t q = size_t(l) * rows + r;
            polar[q] = float(g * std::hypot(double(re[q]), double(im[q])));
        }
    }

    const double tilt = fan ? 0.0 : a.steer_deg * kPi / 180.0;
    double x0, x1, z0, z1;
    if (fan) {
        x1 = (R + in.depth1_m) * std::sin(half);
        x0 = -x1;
        z0 = (R + in.depth0_m) * std::cos(half) - R;
        z1 = in.depth1_m;
    } else {
        const double e0 = in.depth0_m * std::sin(tilt), e1 = in.depth1_m * std::sin(tilt);
        x0 = -half + std::min(e0, e1);
        x1 = half + std::max(e0, e1);
        z0 = in.depth0_m * std::cos(tilt);
        z1 = in.depth1_m * std::cos(tilt);
    }
    out->x0_m = x0;
    out->z0_m = z0;
    out->dx_m = (x1 - x0) / (in.cols - 1);
    out->dz_m = (z1 - z0) / (in.rows - 1);
    for (int r = 0; r < in.rows; ++r)
        for (int c = 0; c < in.cols; ++c) {
            const double x = x0 + c * out->dx_m, z = z0 + r * out->dz_m;
            const double at = fan ? std::atan2(x, z + R) : x - z * std::tan(tilt);
            const double d = fan ? std::hypot(x, z + R) - R : z / std::cos(tilt);
            // 端の丸めで外れないよう、1e-6 だけ広げて見る
            const double l = (at + half) / dl, k = (d - in.depth0_m) / dr;
            float &v = out->amp[size_t(r) * in.cols + c];
            if (l < -1e-6 || l > lines - 1 + 1e-6 || k < -1e-6 || k > rows - 1 + 1e-6) { v = -1.0f; continue; }
            const int li = std::max(0, std::min(lines - 2, int(l))), ki = std::max(0, std::min(rows - 2, int(k)));
            const float p = float(l - li), q = float(k - ki);
            const float *f0 = &polar[size_t(li) * rows + ki], *f1 = f0 + rows;
            v = (1.0f - p) * ((1.0f - q) * f0[0] + q * f0[1]) + p * ((1.0f - q) * f1[0] + q * f1[1]);
        }
    return true;
}

// 平面波、開口合成、全素子の組: 送信を重ねて、画像の点ごとに整相加算する
bool scanEvents(const ImageInput &in, const Setup &s, const std::vector<Scatterer> &points,
                ImageControl *control, UltrasoundImage *out)
{
    const int n = int(s.el.size()), cols = in.cols, rows = in.rows;
    const bool plane = in.mode == ImagePlaneWave, mono = in.mode == ImageSaft;
    out->elements = n;
    const int events = plane ? in.angles : n, receivers = mono ? 1 : n;
    out->x0_m = -in.halfWidth_m;
    out->z0_m = in.depth0_m;
    out->dx_m = 2.0 * in.halfWidth_m / (cols - 1);
    out->dz_m = (in.depth1_m - in.depth0_m) / (rows - 1);

    std::vector<double> dirX(events), dirZ(events);
    for (int e = 0; plane && e < events; ++e) {
        const double q = (in.array.steer_deg + (events > 1 ? in.array.planeMax_deg * (2.0 * e / (events - 1) - 1.0)
                                                           : 0.0)) * kPi / 180.0;
        dirX[e] = std::sin(q);
        dirZ[e] = std::cos(q);
    }
    // 画像の四隅と素子から、要る時刻の範囲を決める
    double near = 1e300, far = 0.0, txLo = 1e300, txHi = -1e300;
    for (const Element &e : s.el) {
        const double inside = std::max(-in.halfWidth_m, std::min(in.halfWidth_m, e.x));
        near = std::min(near, std::hypot(inside - e.x, std::max(0.0, in.depth0_m - e.z)));
        for (double x : { -in.halfWidth_m, in.halfWidth_m })
            far = std::max(far, std::hypot(x - e.x, in.depth1_m - e.z));
    }
    if (plane) {
        for (int e = 0; e < events; ++e)
            for (double x : { -in.halfWidth_m, in.halfWidth_m })
                for (double z : { in.depth0_m, in.depth1_m }) {
                    txLo = std::min(txLo, x * dirX[e] + z * dirZ[e]);
                    txHi = std::max(txHi, x * dirX[e] + z * dirZ[e]);
                }
    } else {
        txLo = near;
        txHi = far;
    }
    const double from = (txLo + near) / s.c, to = (txHi + far) / s.c;
    const double bytes = ((to - from) / s.dt + 7.0) * receivers * 8.0;
    const int batch = std::max(1, std::min(events, int(std::min(32.0, 2.56e8 / bytes))));
    if (control) control->total = events + (events + batch - 1) / batch * rows;

    std::vector<float> re(out->amp.size(), 0.0f), im(out->amp.size(), 0.0f);
    std::vector<Channels> data(batch);
    for (int first = 0; first < events; first += batch) {
        const int count = std::min(batch, events - first);
        parallelFor(count, in.threads, [&](int b) {
            if (stopped(control)) return;
            const int e = first + b;
            std::vector<double> delay(n, std::numeric_limits<double>::quiet_NaN());
            if (plane) for (int i = 0; i < n; ++i) delay[i] = (s.el[i].x * dirX[e] + s.el[i].z * dirZ[e]) / s.c;
            else delay[e] = 0.0;
            data[b].resize(receivers, from, to, s.dt);
            receive(s, delay, points, mono ? e : 0, mono ? e + 1 : n, &data[b]);
            if (control) ++control->done;
        });
        parallelFor(rows, in.threads, [&](int r) {
            if (stopped(control)) return;
            const double z = in.depth0_m + r * out->dz_m;
            std::vector<double> t(n);
            std::vector<float> cr(n), ci(n), ur(n), ui(n);     // 受信 (重みつき) と送信の位相
            for (int c = 0; c < cols; ++c) {
                const double x = out->x0_m + c * out->dx_m;
                for (int i = 0; i < n; ++i) {
                    t[i] = std::hypot(x - s.el[i].x, z - s.el[i].z) / s.c;
                    const double ph = 2.0 * kPi * s.f0 * t[i];
                    cr[i] = float(s.el[i].w * std::cos(ph));
                    ci[i] = float(s.el[i].w * std::sin(ph));
                    ur[i] = float(std::cos(ph));
                    ui[i] = float(std::sin(ph));
                }
                float &ar = re[size_t(r) * cols + c], &ai = im[size_t(r) * cols + c];
                for (int b = 0; b < count; ++b) {
                    const int e = first + b;
                    double tx;
                    float pr, pi;
                    if (plane) {
                        tx = (x * dirX[e] + z * dirZ[e]) / s.c;
                        const double ph = 2.0 * kPi * s.f0 * tx;
                        pr = float(std::cos(ph));
                        pi = float(std::sin(ph));
                    } else {
                        tx = t[e];
                        pr = ur[e];
                        pi = ui[e];
                    }
                    float sr = 0.0f, si = 0.0f;
                    if (mono) sample(data[b], 0, tx + t[e], s.dt, cr[e], ci[e], &sr, &si);
                    else for (int i = 0; i < n; ++i)
                        sample(data[b], i, tx + t[i], s.dt, cr[i], ci[i], &sr, &si);
                    ar += pr * sr - pi * si;
                    ai += pr * si + pi * sr;
                }
            }
            if (control) ++control->done;
        });
        if (stopped(control)) return false;
    }
    for (int r = 0; r < rows; ++r) {
        const double g = in.tgc ? std::exp(2.0 * s.alpha * (in.depth0_m + r * out->dz_m)) : 1.0;
        for (int c = 0; c < cols; ++c) {
            const size_t i = size_t(r) * cols + c;
            out->amp[i] = float(g * std::hypot(double(re[i]), double(im[i])));
        }
    }
    return true;
}

// どの環境でも同じ並びになる乱数 (SplitMix64)
struct Random {
    std::uint64_t s;
    double uniform()
    {
        std::uint64_t z = (s += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return double((z ^ (z >> 31)) >> 11) * (1.0 / 9007199254740992.0);
    }
};

} // namespace

UltrasoundImage formImage(const ImageInput &in, const std::vector<Scatterer> &scatterers,
                          ImageControl *control)
{
    UltrasoundImage out;
    const auto within = [](double v, double lo, double hi) { return v >= lo && v <= hi; };
    const bool lines = in.mode == ImageLines;
    ArrayBeamInput a = in.array;
    a.planeWaves = 0;
    if (lines && in.sector) a.steer_deg = 0.0;
    const ArrayBeam beam(a);
    if (!beam.valid() || !within(in.depth0_m, 0.0, 10.0) || !within(in.depth1_m, in.depth0_m, 10.0)
        || !(in.depth1_m > in.depth0_m) || !within(in.cols, 2, 2000) || !within(in.rows, 2, 2000))
        return out;
    if (lines && ((in.sector && (!within(in.lines, 2, 1024) || !within(in.halfSector_deg, 1.0, 60.0) || a.radius_m > 0.0))
                  || (!in.sector && !within(in.halfWidth_m, a.pitch_m, 512.0 * a.pitch_m))
                  || (a.radius_m > 0.0 && (a.steer_deg != 0.0 || in.halfWidth_m > 0.5 * kPi * a.radius_m))))
        return out;
    if (!(lines && in.sector) && !within(in.halfWidth_m, 1e-6, 10.0)) return out;
    if (in.mode == ImagePlaneWave && (!within(in.angles, 1, 201) || !within(a.planeMax_deg, 0.0, 45.0)))
        return out;

    Setup s;
    s.el = beam.elements();
    s.c = a.medium.c;
    s.f0 = a.frequency_Hz;
    s.half = 0.5 * a.bandwidth * a.frequency_Hz;
    s.dt = 1.0 / (16.0 * s.half);                      // 3 次補間の誤差が 1e-3 に収まる間隔
    s.reach = 0.9 / s.half;                            // 包絡線が 1e-5 になる所まで
    s.alpha = a.absorption ? attenuation_Np_per_m(a.medium, s.f0) : 0.0;
    s.slope = a.absorption ? (attenuation_Np_per_m(a.medium, 1.001 * s.f0)
                              - attenuation_Np_per_m(a.medium, 0.999 * s.f0)) / (0.002 * s.f0) : 0.0;
    s.width = a.pitch_m;

    out.cols = in.cols;
    out.rows = in.rows;
    out.amp.assign(size_t(in.cols) * in.rows, 0.0f);
    if (control) { control->done = 0; control->total = 0; }
    out.ok = lines ? scanLines(in, s, scatterers, control, &out) : scanEvents(in, s, scatterers, control, &out);
    for (float v : out.amp) out.peak = std::max(out.peak, double(v));
    return out;
}

std::vector<Scatterer> speckle(const SpeckleInput &in)
{
    std::vector<Scatterer> out;
    const double area = (in.x1_m - in.x0_m) * (in.z1_m - in.z0_m), count = area * in.perArea_m2;
    if (!(in.x1_m > in.x0_m) || !(in.z1_m > in.z0_m) || !(count >= 1.0) || count > 5.0e6) return out;
    Random rnd{ in.seed };
    out.reserve(size_t(count));
    for (long i = 0; i < long(count); ++i) {
        Scatterer p;
        p.x_m = in.x0_m + (in.x1_m - in.x0_m) * rnd.uniform();
        p.z_m = in.z0_m + (in.z1_m - in.z0_m) * rnd.uniform();
        const double r = std::sqrt(-2.0 * std::log(1.0 - rnd.uniform()));
        p.amp = r * std::cos(2.0 * kPi * rnd.uniform());
        for (const Cyst &c : in.cysts)
            if (std::hypot(p.x_m - c.x_m, p.z_m - c.z_m) < c.radius_m) p.amp *= c.gain;
        if (p.amp != 0.0) out.push_back(p);
    }
    return out;
}

std::vector<Scatterer> lineReflector(double x0, double z0, double x1, double z1, double step, double amp)
{
    std::vector<Scatterer> out;
    const double len = std::hypot(x1 - x0, z1 - z0);
    if (!(len > 0.0) || !(step > 0.0) || len / step > 1.0e6) return out;
    const int n = int(std::ceil(len / step));
    for (int i = 0; i < n; ++i) {
        const double u = (i + 0.5) / n;
        out.push_back({ x0 + u * (x1 - x0), z0 + u * (z1 - z0), amp * len / n });
    }
    return out;
}

PointSpread measurePoint(const UltrasoundImage &im, double x, double z, double search)
{
    PointSpread out;
    if (!im.ok) return out;
    int bc = -1, br = -1;
    double best = 0.0;
    for (int r = 0; r < im.rows; ++r)
        for (int c = 0; c < im.cols; ++c)
            if (std::hypot(im.x0_m + c * im.dx_m - x, im.z0_m + r * im.dz_m - z) <= search && im.value(c, r) > best) {
                best = im.value(c, r);
                bc = c;
                br = r;
            }
    if (bc < 0) return out;
    out.ok = true;
    out.x_m = im.x0_m + bc * im.dx_m;
    out.z_m = im.z0_m + br * im.dz_m;
    out.amp = best;
    // 最大の点から両側へ、半分を切る所まで (間は直線で補う)
    const auto width = [&](int dc, int dr) {
        double sum = 0.0;
        for (int sign : { -1, 1 }) {
            double prev = best;
            for (int k = 1;; ++k) {
                const int c = bc + sign * k * dc, r = br + sign * k * dr;
                if (c < 0 || c >= im.cols || r < 0 || r >= im.rows || im.value(c, r) < 0.0) return 0.0;
                const double v = im.value(c, r);
                if (v < 0.5 * best) { sum += k - 1 + (prev - 0.5 * best) / (prev - v); break; }
                prev = v;
            }
        }
        return sum;
    };
    out.lateral_m = width(1, 0) * im.dx_m;
    out.axial_m = width(0, 1) * im.dz_m;
    return out;
}

RegionStats regionStats(const UltrasoundImage &im, double x, double z, double r0, double r1, double height)
{
    RegionStats out;
    double sum = 0.0, sq = 0.0;
    for (int r = 0; r < im.rows; ++r)
        for (int c = 0; c < im.cols; ++c) {
            const double d = std::hypot(im.x0_m + c * im.dx_m - x, im.z0_m + r * im.dz_m - z), v = im.value(c, r);
            if (d < r0 || d > r1 || v < 0.0 || std::fabs(im.z0_m + r * im.dz_m - z) > height) continue;
            ++out.count;
            sum += v;
            sq += v * v;
        }
    if (out.count == 0) return out;
    out.mean = sum / out.count;
    out.power = sq / out.count;
    out.deviation = std::sqrt(std::max(0.0, out.power - out.mean * out.mean));
    return out;
}

} // namespace ultrasound
} // namespace acoustics
} // namespace ofd
