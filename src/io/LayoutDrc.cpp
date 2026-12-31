// LayoutDrc.cpp — 仕様は LayoutDrc.h
#include "LayoutDrc.h"

#include <QHash>

#include <algorithm>
#include <cmath>
#include <numeric>

namespace ofd {

namespace {

constexpr double kEps = 1e-12;    // [m] 座標の同一視 (GdsGeometry と同じ)
constexpr double kRun = 1.2;      // 幅の何倍続けば「線」とみなすか
constexpr double kVary = 1.1;     // 続いているとみなす幅の変化

struct Sets {                     // 素集合 (つながったものをまとめる)
    QVector<int> p;
    explicit Sets(int n) : p(n) { std::iota(p.begin(), p.end(), 0); }
    int find(int i)
    {
        while (p[i] != i) i = p[i] = p[p[i]];
        return i;
    }
    void join(int a, int b) { p[find(a)] = find(b); }
};

struct Box { double x0, x1, y0, y1; };

// 距離が reach 以下の組を fn(i, j, 距離) へ渡す (触れている組は距離 0)
template <class T, class F>
void nearPairs(const QVector<T> &r, double reach, F fn)
{
    QVector<int> order(r.size());
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(),
              [&](int a, int b) { return r[a].x0 < r[b].x0; });
    QVector<int> active;
    for (int j : order) {
        int keep = 0;
        for (int i : active) {
            if (r[i].x1 + reach + kEps < r[j].x0) continue;
            active[keep++] = i;
            const double dy = std::max(r[i].y0 - r[j].y1, r[j].y0 - r[i].y1);
            if (dy > reach + kEps) continue;
            const double dx = r[j].x0 - r[i].x1;
            const double d = std::hypot(dx > kEps ? dx : 0.0, dy > kEps ? dy : 0.0);
            if (d <= reach + kEps) fn(i, j, d);
        }
        active.resize(keep);
        active.push_back(j);
    }
}

// reach 以内にある範囲を 1 件として数える (斜めの線の違反は段ごとに切れる)
int countPlaces(const QVector<Box> &b, double reach)
{
    Sets s(b.size());
    nearPairs(b, reach, [&](int i, int j, double) { s.join(i, j); });
    int n = 0;
    for (int i = 0; i < b.size(); ++i) n += s.find(i) == i;
    return n;
}

struct Span { double a, b; int first, last, fig; };  // first / last = 両端の矩形

// 1 つの層を v 方向に走査して、u 方向の幅 (gaps = false) か、同じ図形の中の
// すき間 (gaps = true) を測る
struct Scan {
    QVector<double>        v;       // 段の境目
    QVector<QVector<Span>> rows;    // 段ごとの区間 (u の昇順)

    double height(int i) const { return v[i + 1] - v[i]; }
    double mid(int i) const { return 0.5 * (v[i] + v[i + 1]); }

    Scan(const QVector<DrcRect> &r, const QVector<int> &ids, const QVector<int> &fig,
         bool alongX)
    {
        struct R { double u0, u1, v0, v1; int id; };
        QVector<R> q;
        for (int i : ids) {
            const DrcRect &s = r[i];
            if (alongX) q.push_back({ s.y0, s.y1, s.x0, s.x1, i });
            else        q.push_back({ s.x0, s.x1, s.y0, s.y1, i });
            v << q.last().v0 << q.last().v1;
        }
        std::sort(v.begin(), v.end());
        v.erase(std::unique(v.begin(), v.end(),
                            [](double a, double b) { return b - a <= kEps; }),
                v.end());
        std::sort(q.begin(), q.end(),
                  [](const R &a, const R &b) { return a.v0 < b.v0; });
        rows.resize(std::max(0, int(v.size()) - 1));
        QVector<R> active;                       // u0 の昇順に保つ
        int next = 0;
        for (int i = 0; i < rows.size(); ++i) {
            const double m = mid(i);
            active.erase(std::remove_if(active.begin(), active.end(),
                                        [m](const R &a) { return a.v1 < m; }),
                         active.end());
            for (; next < q.size() && q[next].v0 < m; ++next)
                if (q[next].v1 > m)
                    active.insert(std::upper_bound(active.begin(), active.end(), q[next],
                                                   [](const R &a, const R &b) {
                                                       return a.u0 < b.u0;
                                                   }),
                                  q[next]);
            QVector<Span> &row = rows[i];
            for (const R &a : active) {
                if (!row.isEmpty() && a.u0 <= row.last().b + kEps) {
                    if (a.u1 > row.last().b) {
                        row.last().b = a.u1;
                        row.last().last = a.id;
                    }
                } else {
                    row.push_back({ a.u0, a.u1, a.id, a.id, fig[a.id] });
                }
            }
        }
    }

    // 段 i で [a, b] と最も長く重なる区間 (gaps なら区間どうしの間)
    bool follow(int i, double a, double b, bool gaps, double *na, double *nb) const
    {
        const QVector<Span> &row = rows[i];
        int k = int(std::lower_bound(row.begin(), row.end(), a,
                                     [](const Span &s, double u) { return s.b < u; })
                    - row.begin());
        if (gaps) k = std::max(1, k);
        double best = kEps;
        for (; k < row.size(); ++k) {
            const double p = gaps ? row[k - 1].b : row[k].a;
            const double q = gaps ? row[k].a : row[k].b;
            if (p >= b) break;
            const double o = std::min(b, q) - std::max(a, p);
            if (o > best && (!gaps || row[k - 1].fig == row[k].fig)) {
                best = o;
                *na = p;
                *nb = q;
            }
        }
        return best > kEps;
    }

    void measure(bool gaps, double limit, bool alongX, DrcMeasure *out,
                 QVector<Box> *bad) const
    {
        for (int i = 0; i < rows.size(); ++i) {
            const QVector<Span> &row = rows[i];
            for (int k = gaps ? 1 : 0; k < row.size(); ++k) {
                if (gaps && row[k - 1].fig != row[k].fig) continue;
                const double a = gaps ? row[k - 1].b : row[k].a;
                const double b = gaps ? row[k].a : row[k].b;
                const double c = b - a;
                // 傾きの補正は最大で 1/√2。それでも関係のない幅は調べない
                if (c * 0.7 >= limit && out->valid && c * 0.7 >= out->min_m) continue;
                // 同じくらいの幅が続く長さ。短ければ角の先端か階段の段
                const double need = std::max(kRun * c, limit);
                double len = height(i), widest = c;   // 端の細りを拾わないよう最大を取る
                double end[2] = { mid(i), mid(i) }, ctr[2] = { 0.5 * (a + b), 0.5 * (a + b) };
                for (int side = 0; side < 2 && len < need - kEps; ++side) {
                    double p = a, q = b;
                    for (int j = side ? i + 1 : i - 1;
                         j >= 0 && j < rows.size() && len < need - kEps;
                         j += side ? 1 : -1) {
                        if (!follow(j, p, q, gaps, &p, &q) || q - p > kVary * c) break;
                        len += height(j);
                        widest = std::max(widest, q - p);
                        end[side] = mid(j);
                        ctr[side] = 0.5 * (p + q);
                    }
                }
                if (len < need - kEps) continue;
                const double dv = end[1] - end[0];
                const double t = dv > kEps
                    ? std::min(1.0, std::fabs(ctr[1] - ctr[0]) / dv) : 0.0;
                const double w = widest / std::sqrt(1.0 + t * t);
                if (!out->valid || w < out->min_m) {
                    out->valid = true;
                    out->min_m = w;
                    out->a = gaps ? row[k - 1].last : row[k].first;
                    out->b = gaps ? row[k].first : -1;
                }
                if (w < limit - kEps)
                    bad->push_back(alongX ? Box{ v[i], v[i + 1], a, b }
                                          : Box{ a, b, v[i], v[i + 1] });
            }
        }
    }
};

} // namespace

DrcResult layoutDrc(const QVector<DrcRect> &r, double minWidth_m, double minSpacing_m)
{
    DrcResult out;
    const int n = r.size();
    if (n == 0) return out;

    // 1) 層 (材料と z 範囲) に分け、同じ層で触れ合うものを 1 つの図形にする
    QVector<int> layer(n);
    QVector<int> rep;                            // 層の代表の矩形
    for (int i = 0; i < n; ++i) {
        int k = 0;
        while (k < rep.size()
               && !(r[rep[k]].materialId == r[i].materialId
                    && std::fabs(r[rep[k]].z0 - r[i].z0) <= kEps
                    && std::fabs(r[rep[k]].z1 - r[i].z1) <= kEps))
            ++k;
        if (k == rep.size()) rep.push_back(i);
        layer[i] = k;
    }
    Sets sets(n);
    nearPairs(r, 0.0, [&](int i, int j, double) {
        if (layer[i] == layer[j]) sets.join(i, j);
    });
    QVector<int> fig(n);
    QHash<int, Box> bbox;
    for (int i = 0; i < n; ++i) {
        fig[i] = sets.find(i);
        auto it = bbox.find(fig[i]);
        if (it == bbox.end()) {
            bbox.insert(fig[i], { r[i].x0, r[i].x1, r[i].y0, r[i].y1 });
        } else {
            it->x0 = std::min(it->x0, r[i].x0); it->x1 = std::max(it->x1, r[i].x1);
            it->y0 = std::min(it->y0, r[i].y0); it->y1 = std::max(it->y1, r[i].y1);
        }
    }
    out.figures = bbox.size();

    // 2) 別の図形との距離。高さ (z) が重なるものだけを比べ、どこかで重なって
    //    いる図形どうしは対象にしない。違反が無いときも最小値を出すため、
    //    見つかるまで探す範囲を広げる
    Box all = bbox.value(fig[0]);
    for (const Box &b : bbox)
        all = { std::min(all.x0, b.x0), std::max(all.x1, b.x1),
                std::min(all.y0, b.y0), std::max(all.y1, b.y1) };
    const double extent = std::hypot(all.x1 - all.x0, all.y1 - all.y0);
    struct Near { double d; int a, b; };
    for (double reach = minSpacing_m; out.figures > 1; reach *= 4.0) {
        QHash<QPair<int, int>, Near> near;
        nearPairs(r, reach, [&](int i, int j, double d) {
            if (fig[i] == fig[j]) return;
            if (std::min(r[i].z1, r[j].z1) - std::max(r[i].z0, r[j].z0) <= kEps) return;
            const QPair<int, int> key(std::min(fig[i], fig[j]), std::max(fig[i], fig[j]));
            const auto it = near.find(key);
            if (it == near.end()) near.insert(key, { d, i, j });
            else if (d < it->d) *it = { d, i, j };
        });
        for (const Near &p : near) {
            if (p.d <= kEps) continue;
            if (!out.spacing.valid || p.d < out.spacing.min_m) {
                out.spacing.valid = true;
                out.spacing.min_m = p.d;
                out.spacing.a = std::min(p.a, p.b);
                out.spacing.b = std::max(p.a, p.b);
            }
            if (p.d < minSpacing_m - kEps) ++out.spacing.violations;
        }
        if (out.spacing.valid || reach > extent) break;
    }

    // 3) 線幅と、同じ図形の中の切れ込み (層ごと)
    for (int k = 0; k < rep.size(); ++k) {
        QVector<int> ids;
        QVector<Box> thin, notch;
        for (int i = 0; i < n; ++i) {
            if (layer[i] != k) continue;
            ids.push_back(i);
            if (fig[i] != i) continue;           // 図形ごとに 1 回
            const Box &b = bbox[i];
            const double w = std::min(b.x1 - b.x0, b.y1 - b.y0);
            if (!out.width.valid || w < out.width.min_m) {
                out.width.valid = true;
                out.width.min_m = w;
                out.width.a = i;
            }
            if (w < minWidth_m - kEps) thin.push_back(b);
        }
        for (bool alongX : { false, true }) {
            const Scan s(r, ids, fig, alongX);
            s.measure(false, minWidth_m, alongX, &out.width, &thin);
            s.measure(true, minSpacing_m, alongX, &out.spacing, &notch);
        }
        out.width.violations += countPlaces(thin, minWidth_m);
        out.spacing.violations += countPlaces(notch, minSpacing_m);
    }
    return out;
}

} // namespace ofd
