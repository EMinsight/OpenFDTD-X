// ImageSource.cpp — 直方体の室の鏡像法
#include "ImageSource.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>

namespace ofd {
namespace acoustics {

const double kIsmBandHz[kIsmBands] = { 125, 250, 500, 1000, 2000, 4000, 8000, 16000 };

namespace {

const double kPi = 3.14159265358979323846;
const double kZetaPeak = 1.5671;       // α が最大 (0.951) になる ζ

bool finite3(const double v[3]) { return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]); }

} // namespace

ShoeboxRoom::ShoeboxRoom() : angleDependent(false), soundSpeed(343.0)
{
    for (int k = 0; k < 3; ++k) size[k] = 1.0;
    for (int b = 0; b < kIsmBands; ++b) {
        airDbPerM[b] = 0.0;
        for (int w = 0; w < 6; ++w) alpha[w][b] = scatter[w][b] = 0.0;
    }
}

void ShoeboxRoom::setScatter(int band, double s)
{
    for (int w = 0; w < 6; ++w) scatter[w][band] = s;
}

IsmSource::IsmSource() : gain(1.0), delaySeconds(0.0)
{
    for (int k = 0; k < 3; ++k) pos[k] = aim[k] = 0.0;
    for (int b = 0; b < kIsmBands; ++b) a[b] = 1.0;
}

double randomIncidenceAbsorption(double z)
{
    if (!(z > 0.0)) return 0.0;
    return 8.0 / (z * z) * (z + 1.0 - 2.0 * std::log(1.0 + z) - 1.0 / (1.0 + z));
}

double zetaFromRandomIncidence(double alpha)
{
    if (!(alpha > 0.0)) return 0.0;
    if (alpha >= randomIncidenceAbsorption(kZetaPeak)) return kZetaPeak;
    double lo = kZetaPeak, hi = 2.0 * kZetaPeak;
    while (randomIncidenceAbsorption(hi) > alpha && hi < 1e12) hi *= 2.0;
    for (int i = 0; i < 80; ++i) {
        const double mid = 0.5 * (lo + hi);
        (randomIncidenceAbsorption(mid) > alpha ? lo : hi) = mid;
    }
    return 0.5 * (lo + hi);
}

double expectedImageCount(const ShoeboxRoom &r, double d)
{
    const double v = r.size[0] * r.size[1] * r.size[2];
    return v > 0.0 && d > 0.0 ? 4.0 * kPi * d * d * d / (3.0 * v) : 0.0;
}

bool forEachImage(const ShoeboxRoom &room, const IsmSource &src, const double rcv[3],
                  int maxOrder, double maxD, const std::function<bool(const ImagePath &)> &visit)
{
    if (!finite3(src.pos) || !finite3(rcv) || !finite3(src.aim) || !(room.soundSpeed > 0.0)
        || !std::isfinite(maxD) || !std::isfinite(src.gain) || !std::isfinite(src.delaySeconds)) return false;
    for (int k = 0; k < 3; ++k) {
        if (!(room.size[k] > 0.0) || !std::isfinite(room.size[k])) return false;
        if (src.pos[k] < 0.0 || src.pos[k] > room.size[k] || rcv[k] < 0.0 || rcv[k] > room.size[k]) return false;
    }
    bool directional = false;
    for (int b = 0; b < kIsmBands; ++b) {
        if (!(src.a[b] >= 0.0 && src.a[b] <= 1.0) || !std::isfinite(room.airDbPerM[b])) return false;
        directional = directional || src.a[b] < 1.0;
        for (int w = 0; w < 6; ++w) {
            if (!(room.alpha[w][b] >= 0.0 && room.alpha[w][b] <= 1.0)
                || !(room.scatter[w][b] >= 0.0 && room.scatter[w][b] <= 1.0)) return false;
        }
    }
    const double aimLen = std::sqrt(src.aim[0] * src.aim[0] + src.aim[1] * src.aim[1] + src.aim[2] * src.aim[2]);
    if (directional && !(aimLen > 0.0)) return false;

    // 軸ごとの鏡像。位置の差 (鏡像 − 受音点) と、2 つの壁での反射の回数
    struct Axis { double d; int hit[2]; bool flipped; };
    std::vector<Axis> ax[3];
    int most = 0;
    for (int k = 0; k < 3; ++k) {
        const int n = int(std::floor(maxD / (2.0 * room.size[k]))) + 2;
        for (int m = -n; m <= n; ++m) {
            for (int p = 0; p < 2; ++p) {
                Axis a;
                a.d = (1 - 2 * p) * src.pos[k] + 2.0 * m * room.size[k] - rcv[k];
                a.hit[0] = std::abs(m - p);
                a.hit[1] = std::abs(m);
                a.flipped = p == 1;
                if (std::fabs(a.d) > maxD || (maxOrder >= 0 && a.hit[0] + a.hit[1] > maxOrder)) continue;
                most = std::max(most, std::max(a.hit[0], a.hit[1]));
                ax[k].push_back(a);
            }
        }
    }
    // 角度に依らないときは R の累乗を表にする。角度依存なら ζ
    std::vector<double> power(std::size_t(6 * kIsmBands) * std::size_t(most + 1), 1.0);
    double zeta[6][kIsmBands];
    for (int w = 0; w < 6; ++w) {
        for (int b = 0; b < kIsmBands; ++b) {
            zeta[w][b] = zetaFromRandomIncidence(room.alpha[w][b]);
            const double r = std::sqrt(1.0 - room.alpha[w][b]);
            double *t = &power[std::size_t(w * kIsmBands + b) * std::size_t(most + 1)];
            for (int i = 1; i <= most; ++i) t[i] = t[i - 1] * r;
        }
    }
    double air[kIsmBands];
    for (int b = 0; b < kIsmBands; ++b) air[b] = room.airDbPerM[b] * std::log(10.0) / 20.0;

    ImagePath o;
    for (const Axis &x : ax[0]) {
        for (const Axis &y : ax[1]) {
            const double xy = x.d * x.d + y.d * y.d;
            if (xy > maxD * maxD) continue;
            const int hxy = x.hit[0] + x.hit[1] + y.hit[0] + y.hit[1];
            if (maxOrder >= 0 && hxy > maxOrder) continue;
            for (const Axis &z : ax[2]) {
                const double r = std::sqrt(xy + z.d * z.d);
                if (r > maxD) continue;
                o.order = hxy + z.hit[0] + z.hit[1];
                if (maxOrder >= 0 && o.order > maxOrder) continue;
                const Axis *const part[3] = { &x, &y, &z };
                o.distance = r;
                o.delaySeconds = r / room.soundSpeed + src.delaySeconds;
                const double rr = std::max(r, 1e-6);
                double cosAim = 0.0;
                for (int k = 0; k < 3; ++k) {
                    o.hit[2 * k] = part[k]->hit[0];
                    o.hit[2 * k + 1] = part[k]->hit[1];
                    o.from[k] = part[k]->d / rr;
                    // 音源を出るときの向き。奇数回の反射で、その軸の成分が裏返る
                    if (directional) cosAim += (part[k]->flipped ? 1.0 : -1.0) * o.from[k] * src.aim[k] / aimLen;
                }
                for (int b = 0; b < kIsmBands; ++b) {
                    double g = src.gain / rr * std::exp(-air[b] * r);
                    if (directional) g *= src.a[b] + (1.0 - src.a[b]) * cosAim;
                    for (int k = 0; k < 3; ++k) {
                        for (int s = 0; s < 2; ++s) {
                            const int n = part[k]->hit[s], w = 2 * k + s;
                            if (n == 0) continue;
                            if (!room.angleDependent) {
                                g *= power[std::size_t(w * kIsmBands + b) * std::size_t(most + 1) + std::size_t(n)];
                            } else if (zeta[w][b] > 0.0) {
                                const double q = zeta[w][b] * std::fabs(o.from[k]);
                                g *= std::pow((q - 1.0) / (q + 1.0), n);
                            }
                        }
                    }
                    o.gain[b] = g;
                }
                if (!visit(o)) return true;
            }
        }
    }
    return true;
}

} // namespace acoustics
} // namespace ofd
