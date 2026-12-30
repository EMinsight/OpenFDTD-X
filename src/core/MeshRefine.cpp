// MeshRefine.cpp — 仕様は MeshRefine.h
#include "MeshRefine.h"

#include <QString>
#include <algorithm>
#include <cmath>

namespace ofd {

namespace {

// 節点として同一とみなす距離。格子は m 単位で、実用上の最小セルは µm 級
// なので、その 1/1000 なら丸め誤差だけを吸収する。
constexpr double kEps = 1e-12;

// x を含む元の区間の添字 (区間 [nodes[i], nodes[i+1]))。範囲外は端に寄せる。
int segmentAt(const MeshAxis &a, double x)
{
    for (int i = 0; i + 1 < a.nodes.size(); ++i)
        if (x < a.nodes[i + 1] - kEps) return i;
    return a.divs.size() - 1;
}

double cellOf(const MeshAxis &m, int i)
{
    return (m.nodes[i + 1] - m.nodes[i]) / m.divs[i];
}

double maxStep(const MeshAxis &m)
{
    double step = 1.0;
    for (int i = 0; i + 1 < m.divs.size(); ++i) {
        const double a = cellOf(m, i), b = cellOf(m, i + 1);
        if (a > 0.0 && b > 0.0) step = std::max(step, std::max(a / b, b / a));
    }
    return step;
}

// 粗い区間の、細かい隣に接した側を等比のセルで埋める
MeshAxis gradeAxis(const MeshAxis &m, int n)
{
    MeshAxis out;
    out.nodes.push_back(m.nodes.first());
    for (int i = 0; i < m.divs.size(); ++i) {
        const double x0 = m.nodes[i], x1 = m.nodes[i + 1], len = x1 - x0;
        const double cell = cellOf(m, i);
        // 隣が 1 割以上細かければ、その側に幅 a·q, a·q², … (a < … < cell)
        const auto ramp = [&](int j) {
            QVector<double> w;
            if (j < 0 || j >= m.divs.size()) return w;
            const double a = cellOf(m, j);
            if (!(cell > 1.1 * a)) return w;
            const double q = std::pow(cell / a, 1.0 / (n + 1));
            double d = a;
            for (int k = 0; k < n; ++k) w.push_back(d *= q);
            return w;
        };
        QVector<double> left = ramp(i - 1), right = ramp(i + 1);
        if (left.isEmpty() && right.isEmpty()) {
            out.nodes.push_back(x1);
            out.divs.push_back(m.divs[i]);
            continue;
        }
        double sum = 0.0;
        for (double w : left)  sum += w;
        for (double w : right) sum += w;
        // 収まらなければ大きいセルから外し、残りを最後の 1 セルで埋める
        double fill = cell;
        while (sum > len) {
            const bool fromLeft = right.isEmpty()
                || (!left.isEmpty() && left.last() >= right.last());
            QVector<double> &w = fromLeft ? left : right;
            fill = w.takeLast();
            sum -= fill;
        }
        // 中央は fill 以下の等分。合計が区間の長さを少し越えるぶんは全体を縮める
        const int mid = std::max(0, int(std::ceil((len - sum) / fill - 1e-9)));
        const double scale = len / (sum + mid * fill);
        double x = x0;
        for (double w : left) {
            x += w * scale;
            out.nodes.push_back(x);
            out.divs.push_back(1);
        }
        if (mid > 0) {
            x += mid * fill * scale;
            out.nodes.push_back(x);
            out.divs.push_back(mid);
        }
        for (int k = right.size() - 1; k >= 0; --k) {
            x += right[k] * scale;
            out.nodes.push_back(x);
            out.divs.push_back(1);
        }
        out.nodes.last() = x1;               // 元の節点は 1 ビットも動かさない
    }
    return out;
}

} // namespace

MeshRefineResult refineAxis(const MeshAxis &axis,
                            const QVector<RefineSpan> &spans,
                            int transitionCells)
{
    MeshRefineResult out;
    if (!axis.isValid()) return out;

    out.valid = true;
    out.axis = axis;
    out.cellsBefore = axis.totalCells();
    out.cellsAfter = out.cellsBefore;
    out.minSpacingBefore = axis.minSpacing();
    out.minSpacingAfter = out.minSpacingBefore;

    // 効く区間だけ残す (無効・比率 1・範囲外・逆順は落とす)
    const double lo0 = axis.nodes.first(), hi0 = axis.nodes.last();
    QVector<RefineSpan> use;
    for (const RefineSpan &s : spans) {
        if (!(s.ratio > 0.0) || std::fabs(s.ratio - 1.0) < 1e-12) continue;
        const double lo = std::max(s.lo, lo0);
        const double hi = std::min(s.hi, hi0);
        if (!(hi > lo + kEps)) continue;      // 範囲外 / 幅 0
        RefineSpan c = s;
        c.lo = lo;
        c.hi = hi;
        use.push_back(c);
    }
    out.spansApplied = use.size();
    if (use.isEmpty()) {
        // 何も変えない — 入力をそのまま返す (ビット等価)
        out.maxStepRatio = maxStep(axis);
        return out;
    }

    // 1) 節点の集合 = 元の節点 + 区間の端
    QVector<double> nodes = axis.nodes;
    for (const RefineSpan &s : use) { nodes.push_back(s.lo); nodes.push_back(s.hi); }
    std::sort(nodes.begin(), nodes.end());
    QVector<double> uniq;
    for (double v : nodes)
        if (uniq.isEmpty() || v - uniq.last() > kEps) uniq.push_back(v);
    if (uniq.size() < 2) return out;

    // 2) 各区間の分割数 — 元のセル幅を保ち、領域内なら ratio 倍する
    MeshAxis res;
    res.nodes = uniq;
    for (int i = 0; i + 1 < uniq.size(); ++i) {
        const double a = uniq[i], b = uniq[i + 1];
        const double mid = 0.5 * (a + b);
        const int seg = segmentAt(axis, mid);
        const double baseCell =
            (axis.nodes[seg + 1] - axis.nodes[seg]) / double(axis.divs[seg]);
        // 元のセル幅で何分割になるか (最低 1)
        int d = (baseCell > 0.0) ? int(std::llround((b - a) / baseCell)) : 1;
        if (d < 1) d = 1;
        // この区間を覆う領域のうち最も細かいものを採る (重なりは細かい方勝ち)
        double ratio = 1.0;
        for (const RefineSpan &s : use)
            if (mid > s.lo + kEps && mid < s.hi - kEps)
                ratio = std::max(ratio, s.ratio);
        if (ratio > 1.0) {
            const int scaled = int(std::llround(d * ratio));
            d = std::max(d, scaled);
        }
        res.divs.push_back(d);
    }
    if (!res.isValid()) return out;      // 作れなかったら元のまま返す

    if (transitionCells > 0) {
        const MeshAxis graded = gradeAxis(res, transitionCells);
        if (graded.isValid()) res = graded;
    }

    out.axis = res;
    out.cellsAfter = res.totalCells();
    out.minSpacingAfter = res.minSpacing();
    out.maxStepRatio = maxStep(res);
    return out;
}

int meshLineLength(const MeshAxis &axis)
{
    // OfdIO と同じ書式 ("xmesh = x0 d1 x1 …"、有効 10 桁)
    int n = 8 + int(QString::number(axis.nodes.value(0), 'g', 10).size());
    for (int i = 0; i < axis.divs.size(); ++i)
        n += 2 + int(QString::number(axis.divs[i]).size())
               + int(QString::number(axis.nodes.value(i + 1), 'g', 10).size());
    return n;
}

MeshRefineResult refineToMaxSpacing(const MeshAxis &axis, double maxSpacing)
{
    MeshRefineResult out;
    if (!axis.isValid() || !(maxSpacing > 0.0) || !std::isfinite(maxSpacing))
        return out;
    out.valid = true;
    out.axis = axis;
    out.cellsBefore = axis.totalCells();
    out.minSpacingBefore = axis.minSpacing();
    for (int i = 0; i < axis.divs.size(); ++i) {
        const double len = axis.nodes[i + 1] - axis.nodes[i];
        // 丸め誤差でちょうど割り切れる区間が 1 つ増えないよう、相対 1e-9 を引く
        const double need = std::ceil(len / maxSpacing * (1.0 - 1e-9));
        const int d = int(std::min(need, 1.0e9));
        if (d > out.axis.divs[i]) {
            out.axis.divs[i] = d;
            ++out.spansApplied;
        }
    }
    out.cellsAfter = out.axis.totalCells();
    out.minSpacingAfter = out.axis.minSpacing();
    double step = 1.0;
    const MeshAxis &r = out.axis;
    for (int i = 0; i + 1 < r.divs.size(); ++i) {
        const double a = (r.nodes[i + 1] - r.nodes[i]) / r.divs[i];
        const double b = (r.nodes[i + 2] - r.nodes[i + 1]) / r.divs[i + 1];
        if (a > 0.0 && b > 0.0) step = std::max(step, std::max(a / b, b / a));
    }
    out.maxStepRatio = step;
    return out;
}

} // namespace ofd
