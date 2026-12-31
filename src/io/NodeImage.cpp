// NodeImage.cpp
#include "NodeImage.h"

#include <algorithm>
#include <cmath>

namespace ofd {

bool nodeAxisValid(const QVector<double> &nodes)
{
    if (nodes.size() < 2) return false;
    for (qsizetype i = 0; i < nodes.size(); ++i) {
        if (!std::isfinite(nodes[i])) return false;
        if (i > 0 && !(nodes[i] > nodes[i - 1])) return false;
    }
    return true;
}

QVector<int> nodeOfPixel(const QVector<double> &nodes, int px)
{
    QVector<int> out;
    if (px <= 0 || !nodeAxisValid(nodes)) return out;
    out.resize(px);
    const double x0 = nodes.first(), len = nodes.last() - x0;
    int n = 0;
    for (int i = 0; i < px; ++i) {
        const double x = x0 + len * (i + 0.5) / px;
        while (n + 1 < int(nodes.size())
               && std::fabs(nodes[n + 1] - x) <= std::fabs(nodes[n] - x))
            ++n;
        out[i] = n;
    }
    return out;
}

int nodePixels(const QVector<double> &nodes, int maxPx)
{
    if (!nodeAxisValid(nodes)) return 0;
    double dmin = nodes.last() - nodes.first();
    for (qsizetype i = 1; i < nodes.size(); ++i)
        dmin = std::min(dmin, nodes[i] - nodes[i - 1]);
    const double want = 2.0 * (nodes.last() - nodes.first()) / dmin;
    return int(std::lround(std::min(double(std::max(2, maxPx)), want)));
}

QImage nodeImage(const QImage &cells, const QVector<double> &u,
                 const QVector<double> &v, const QSize &size, int step)
{
    step = std::max(1, step);
    if (cells.isNull() || size.width() <= 0 || size.height() <= 0
        || cells.width() != (int(u.size()) + step - 1) / step
        || cells.height() != (int(v.size()) + step - 1) / step)
        return cells;
    const QVector<int> cu = nodeOfPixel(u, size.width());
    const QVector<int> cv = nodeOfPixel(v, size.height());
    if (cu.isEmpty() || cv.isEmpty()) return cells;

    const QImage src = (cells.depth() == 32)
                           ? cells : cells.convertToFormat(QImage::Format_ARGB32);
    QImage out(size, src.format());
    if (out.isNull()) return cells;
    const int nv = int(v.size());
    for (int y = 0; y < size.height(); ++y) {
        // 画像の上 = v の + 側。行列の行 r は節点 nv-1-r
        const int row = nv - 1 - cv[size.height() - 1 - y];
        const QRgb *from =
            reinterpret_cast<const QRgb *>(src.constScanLine(row / step));
        QRgb *to = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < size.width(); ++x) to[x] = from[cu[x] / step];
    }
    return out;
}

QSize aspectFit(double width, double height, const QSize &box, int minPx)
{
    if (!(width > 0.0) || !(height > 0.0) || box.width() <= 0
        || box.height() <= 0)
        return box;
    const double k = std::min(box.width() / width, box.height() / height);
    const auto side = [minPx](double want, int limit) {
        return std::min(limit, std::max(std::min(minPx, limit),
                                        int(std::lround(want))));
    };
    return QSize(side(width * k, box.width()), side(height * k, box.height()));
}

} // namespace ofd
