// SofaIO.cpp — SOFA (AES69) の HRIR
#include "SofaIO.h"
#include "H5Reader.h"

#include <QFileInfo>
#include <algorithm>
#include <cmath>
#include <functional>
#include <iterator>

namespace ofd {

namespace {

struct Table {
    QVector<double> v;
    QVector<qlonglong> dims;
    bool spherical = false;
};

// 位置と向き。[行][3]
bool readPlaces(const QString &path, const char *name, Table *t)
{
    const QString d = QLatin1Char('/') + QLatin1String(name);
    if (!H5Reader::readAll(path, d, t->v, t->dims) || t->dims.size() < 2 || t->dims[1] != 3 || t->v.isEmpty()) return false;
    QString type;
    if (H5Reader::readStringAttribute(path, d, QStringLiteral("Type"), &type))
        t->spherical = type.trimmed().compare(QLatin1String("spherical"), Qt::CaseInsensitive) == 0;
    return true;
}

// 直交座標にする (方位は反時計回り、角度は度)
void cartesian(bool spherical, const double q[3], double out[3])
{
    if (!spherical) { std::copy(q, q + 3, out); return; }
    const double az = q[0] * 3.14159265358979323846 / 180.0, el = q[1] * 3.14159265358979323846 / 180.0;
    out[0] = q[2] * std::cos(el) * std::cos(az);
    out[1] = q[2] * std::cos(el) * std::sin(az);
    out[2] = q[2] * std::sin(el);
}

// 行が 1 つだけなら、どの向きでもその値
void place(const Table &t, int row, double out[3])
{
    const int r = t.dims[0] == 1 ? 0 : row;
    const double q[3] = { t.v[3 * r], t.v[3 * r + 1], t.v[3 * r + 2] };
    cartesian(t.spherical, q, out);
}

} // namespace

SofaProblem readSofaHead(const QString &path, SofaHead *out)
{
    typedef SofaProblem P;
    *out = SofaHead();
    if (!H5Reader::available()) return P::NoHdf5;
    if (!QFileInfo(path).isFile()) return P::Unreadable;
    if (!H5Reader::isHdf5(path)) return P::NotSofa;
    QString about;
    if (!H5Reader::readStringAttribute(path, QStringLiteral("/"), QStringLiteral("Conventions"), &about) || about.trimmed() != QLatin1String("SOFA"))
        return P::NotSofa;
    QString kind, data;
    H5Reader::readStringAttribute(path, QStringLiteral("/"), QStringLiteral("SOFAConventions"), &kind);
    H5Reader::readStringAttribute(path, QStringLiteral("/"), QStringLiteral("DataType"), &data);
    if (kind.trimmed() != QLatin1String("SimpleFreeFieldHRIR") || (!data.isEmpty() && data.trimmed() != QLatin1String("FIR"))) return P::NotHeadResponse;

    // 展開する前に大きさを確かめる
    QVector<H5DatasetInfo> list;
    if (!H5Reader::listDatasets(path, list)) return P::Unreadable;
    QVector<qlonglong> dims;
    for (const H5DatasetInfo &d : list) if (d.path == QLatin1String("/Data.IR")) dims = d.dims;
    if (dims.size() != 3 || dims[1] != 2 || dims[0] < 1 || dims[2] < 1) return P::Layout;
    if (double(dims[0]) * double(dims[2]) > 2.5e7) return P::TooLarge;
    const int m = int(dims[0]), taps = int(dims[2]);

    Table source, listener, view, up, ears;
    if (!readPlaces(path, "SourcePosition", &source) || (source.dims[0] != m && source.dims[0] != 1)) return P::Layout;
    const auto optional = [&](const char *name, Table *t, double x, double y, double z) {
        if (!readPlaces(path, name, t)) { t->v = { x, y, z }; t->dims = { 1, 3 }; t->spherical = false; }
        return t->dims.size() == 2 && (t->dims[0] == 1 || t->dims[0] == m);
    };
    if (!optional("ListenerPosition", &listener, 0, 0, 0) || !optional("ListenerView", &view, 1, 0, 0) || !optional("ListenerUp", &up, 0, 0, 1)) return P::Layout;
    // 左の耳は、頭から見て y が正の側。書かれていなければ、規約の順 (左、右)
    bool swapped = false;
    if (readPlaces(path, "ReceiverPosition", &ears) && ears.dims[0] == 2) {
        const int per = ears.dims.size() > 2 ? int(ears.dims[2]) : 1;
        double y[2];
        for (int e = 0; e < 2; ++e) {
            double q[3], p[3];
            for (int k = 0; k < 3; ++k) q[k] = ears.v[(e * 3 + k) * per];
            cartesian(ears.spherical, q, p);
            y[e] = p[1];
        }
        swapped = y[0] < y[1] - 1e-6;
    }
    QVector<double> rate, delay, ir;
    QVector<qlonglong> shape;
    if (!H5Reader::readAll(path, QStringLiteral("/Data.SamplingRate"), rate, shape) || rate.isEmpty()) return P::Layout;
    for (double r : rate) if (r != rate[0]) return P::Layout;
    if (H5Reader::readAll(path, QStringLiteral("/Data.Delay"), delay, shape)) {
        if (shape.size() != 2 || shape[1] != 2 || (shape[0] != 1 && shape[0] != m)) return P::Layout;
    } else {
        delay.clear();
    }
    if (!H5Reader::readAll(path, QStringLiteral("/Data.IR"), ir, shape) || ir.size() != m * 2 * taps) return P::Unreadable;

    std::vector<double> direction, distance;
    for (int i = 0; i < m; ++i) {
        double s[3], l[3], x[3], z[3], y[3];
        place(source, i, s);
        place(listener, i, l);
        place(view, i, x);
        place(up, i, z);
        const double nx = std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]), nz = std::sqrt(z[0] * z[0] + z[1] * z[1] + z[2] * z[2]);
        double skew = 0.0;
        for (int k = 0; k < 3; ++k) { s[k] -= l[k]; x[k] /= nx; z[k] /= nz; skew += x[k] * z[k]; }
        if (!(std::fabs(skew) < 1e-3)) return P::Layout;               // 長さ 0 もここで落ちる
        y[0] = z[1] * x[2] - z[2] * x[1];
        y[1] = z[2] * x[0] - z[0] * x[2];
        y[2] = z[0] * x[1] - z[1] * x[0];
        for (const double *axis : { x, y, z }) direction.push_back(s[0] * axis[0] + s[1] * axis[1] + s[2] * axis[2]);
        distance.push_back(std::sqrt(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]));
        if (!(distance.back() > 1e-6) || !std::isfinite(distance.back())) return P::Layout;
    }
    out->distance_m = *std::max_element(distance.begin(), distance.end());
    // 遠い順に、2 % までの幅で組にする
    std::vector<double> group, sorted(distance);
    std::sort(sorted.begin(), sorted.end(), std::greater<double>());
    for (double r : sorted) if (group.empty() || r < 0.98 * group.back()) group.push_back(r);
    std::vector<acoustics::HeadImpulses> all(group.size());
    for (std::size_t g = 0; g < group.size(); ++g) {
        all[g].distance_m = group[g];
        all[g].sampleRateHz = rate[0];
        all[g].taps = std::size_t(taps);
    }
    for (int i = 0; i < m; ++i) {
        std::size_t g = 0;
        while (distance[std::size_t(i)] < 0.98 * group[g]) ++g;
        acoustics::HeadImpulses &h = all[g];
        for (int k = 0; k < 3; ++k) h.direction.push_back(direction[std::size_t(3 * i + k)]);
        for (int e = 0; e < 2; ++e) {
            const int at = swapped ? 1 - e : e;
            for (int k = 0; k < taps; ++k) h.impulse.push_back(float(ir[(i * 2 + at) * taps + k]));
            if (!delay.isEmpty()) h.delaySamples.push_back(delay[(delay.size() == 2 ? 0 : 2 * i) + at]);
        }
    }
    out->impulses = std::move(all[0]);
    out->nearer.assign(std::make_move_iterator(all.begin() + 1), std::make_move_iterator(all.end()));
    return P::None;
}

} // namespace ofd
