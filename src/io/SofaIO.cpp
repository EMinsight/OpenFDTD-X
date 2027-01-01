// SofaIO.cpp — SOFA (AES69) の HRIR
#include "SofaIO.h"
#include "H5Lock.h"
#include "H5Reader.h"

#ifdef OFD_USE_HDF5
#include <hdf5.h>
#endif

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <utility>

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

#ifdef OFD_USE_HDF5
namespace {

// netCDF-4 の決まりに沿って書く。次元は「寸法の目盛り」のデータセットで、変数から参照する
// (HDF5 の高水準ライブラリ H5DS と同じ属性を、基本の関数だけで付ける)
class NetCdf {
public:
    explicit NetCdf(const QString &path)
    {
        const hid_t how = H5Pcreate(H5P_FILE_CREATE);
        H5Pset_link_creation_order(how, H5P_CRT_ORDER_TRACKED | H5P_CRT_ORDER_INDEXED);
        H5Pset_attr_creation_order(how, H5P_CRT_ORDER_TRACKED | H5P_CRT_ORDER_INDEXED);
        m_file = H5Fcreate(path.toLocal8Bit().constData(), H5F_ACC_TRUNC, how, H5P_DEFAULT);
        H5Pclose(how);
        m_ok = m_file >= 0;
    }
    ~NetCdf() { close(); }
    NetCdf(const NetCdf &) = delete;
    NetCdf &operator=(const NetCdf &) = delete;

    bool close()
    {
        if (m_file >= 0) {
            for (Dim &d : m_dims) {
                references(d);
                keep(H5Dclose(d.set));
            }
            m_dims.clear();
            keep(H5Fclose(m_file));
            m_file = -1;
        }
        return m_ok;
    }
    void dimension(char name, std::size_t length)
    {
        if (!m_ok) return;
        const hsize_t n[1] = { hsize_t(length) };
        Dim d;
        d.name = name;
        d.length = n[0];
        d.set = create(QByteArray(1, name), H5T_IEEE_F32BE, 1, n);
        if (d.set < 0) return;
        text(d.set, "CLASS", "DIMENSION_SCALE");
        text(d.set, "NAME", QByteArray("This is a netCDF dimension but not a netCDF variable. ") + QByteArray::number(qulonglong(length)).rightJustified(10));
        const int id = int(m_dims.size());
        const hid_t at = attribute(d.set, "_Netcdf4Dimid", H5T_STD_I32LE, H5S_SCALAR, 0);
        if (at >= 0) { keep(H5Awrite(at, H5T_NATIVE_INT, &id)); H5Aclose(at); }
        m_dims.push_back(d);
    }
    // dims は次元の名前を並べたもの。値は行の順。fill があれば v の代わりに、それが書く
    void variable(const char *name, const char *dims, const std::vector<double> &v, std::initializer_list<std::pair<const char *, const char *>> notes = {},
                  const std::function<bool(hid_t)> &fill = nullptr)
    {
        if (!m_ok) return;
        std::vector<hsize_t> n;
        std::vector<Dim *> use;
        hsize_t total = 1;
        for (const char *c = dims; *c; ++c)
            for (Dim &d : m_dims) if (d.name == *c) { use.push_back(&d); n.push_back(d.length); total *= d.length; }
        if (n.size() != std::strlen(dims) || (!fill && total != v.size())) { m_ok = false; return; }
        const hid_t set = create(name, H5T_IEEE_F64LE, int(n.size()), n.data());
        if (set < 0) return;
        if (!fill) keep(H5Dwrite(set, H5T_NATIVE_DOUBLE, H5S_ALL, H5S_ALL, H5P_DEFAULT, v.data()));
        else if (!fill(set)) m_ok = false;
        std::vector<hobj_ref_t> ref(n.size());
        std::vector<hvl_t> list(n.size());
        hobj_ref_t self;
        keep(H5Rcreate(&self, m_file, name, H5R_OBJECT, -1));
        for (std::size_t i = 0; i < n.size(); ++i) {
            const char scale[2] = { use[i]->name, 0 };
            keep(H5Rcreate(&ref[i], m_file, scale, H5R_OBJECT, -1));
            list[i].len = 1;
            list[i].p = &ref[i];
            use[i]->users.push_back({ self, int(i) });
        }
        const hid_t type = H5Tvlen_create(H5T_STD_REF_OBJ);
        const hid_t at = attribute(set, "DIMENSION_LIST", type, H5S_SIMPLE, n.size());
        if (at >= 0) { keep(H5Awrite(at, type, list.data())); H5Aclose(at); }
        H5Tclose(type);
        for (const auto &q : notes) text(set, q.first, q.second);
        keep(H5Dclose(set));
    }
    void note(const char *name, const QString &v) { if (m_ok) text(m_file, name, v.toUtf8()); }

private:
    struct User { hobj_ref_t set; int axis; };
    struct Dim { char name; hsize_t length; hid_t set; std::vector<User> users; };

    void keep(herr_t r) { if (r < 0) m_ok = false; }
    hid_t create(const QByteArray &name, hid_t type, int rank, const hsize_t *n)
    {
        const hid_t how = H5Pcreate(H5P_DATASET_CREATE), space = H5Screate_simple(rank, n, nullptr);
        H5Pset_attr_creation_order(how, H5P_CRT_ORDER_TRACKED | H5P_CRT_ORDER_INDEXED);
        const hid_t set = H5Dcreate2(m_file, name.constData(), type, space, H5P_DEFAULT, how, H5P_DEFAULT);
        H5Sclose(space);
        H5Pclose(how);
        if (set < 0) m_ok = false;
        return set;
    }
    hid_t attribute(hid_t to, const char *name, hid_t type, H5S_class_t shape, std::size_t length)
    {
        const hsize_t n[1] = { hsize_t(length) };
        const hid_t space = shape == H5S_SIMPLE ? H5Screate_simple(1, n, nullptr) : H5Screate(shape);
        const hid_t at = H5Acreate2(to, name, type, space, H5P_DEFAULT, H5P_DEFAULT);
        H5Sclose(space);
        if (at < 0) m_ok = false;
        return at;
    }
    void text(hid_t to, const char *name, const QByteArray &v)
    {
        const hid_t type = H5Tcopy(H5T_C_S1);
        H5Tset_size(type, std::size_t(v.size()) + 1);           // 終わりの 0 を含める。空の文字列も書ける
        H5Tset_cset(type, H5T_CSET_UTF8);
        const hid_t at = attribute(to, name, type, H5S_SCALAR, 0);
        if (at >= 0) { keep(H5Awrite(at, type, v.constData())); H5Aclose(at); }
        H5Tclose(type);
    }
    // 目盛りの側にも、どの変数のどの軸で使ったかを書く
    void references(const Dim &d)
    {
        if (d.users.empty() || !m_ok) return;
        const hid_t type = H5Tcreate(H5T_COMPOUND, sizeof(User));
        H5Tinsert(type, "dataset", HOFFSET(User, set), H5T_STD_REF_OBJ);
        H5Tinsert(type, "dimension", HOFFSET(User, axis), H5T_NATIVE_INT);
        const hid_t at = attribute(d.set, "REFERENCE_LIST", type, H5S_SIMPLE, d.users.size());
        if (at >= 0) { keep(H5Awrite(at, type, d.users.data())); H5Aclose(at); }
        H5Tclose(type);
    }

    hid_t m_file = -1;
    bool m_ok = false;
    std::vector<Dim> m_dims;
};

// 正面の向き (長さ 1) と、それに直角で最も上を向く向き
void axes(const double aim[3], double front[3], double up[3])
{
    const double n = std::sqrt(aim[0] * aim[0] + aim[1] * aim[1] + aim[2] * aim[2]);
    for (int k = 0; k < 3; ++k) front[k] = n > 0.0 ? aim[k] / n : k == 0 ? 1.0 : 0.0;
    const double flat = std::hypot(front[0], front[1]);
    if (flat > 1e-9) {
        up[0] = -front[2] * front[0] / flat;
        up[1] = -front[2] * front[1] / flat;
        up[2] = flat;
    } else {                                                   // 真上か真下を向く。上は決まらないので x の向き
        up[0] = 1.0; up[1] = up[2] = 0.0;
    }
}

} // namespace
#endif

bool writeSofaRoom(const QString &path, const SofaRoomSet &set, QString *err)
{
    const auto fail = [err](const QString &why) { if (err) *err = why; return false; };
#ifdef OFD_USE_HDF5
    const std::size_t m = set.takes.size(), r = m && set.takes[0].ir ? set.takes[0].ir->size() : 0;
    std::size_t n = 0;
    for (const SofaRoomTake &t : set.takes) {
        if (!t.ir || t.ir->size() != r) return fail(QStringLiteral("channels"));
        for (const std::vector<double> &c : *t.ir) n = std::max(n, c.size());
    }
    if (n == 0 || !(set.sampleRateHz > 0.0) || (set.receiver == SofaRoomSet::Ears && r != 2) || (set.receiver == SofaRoomSet::Omni && r != 1))
        return fail(QStringLiteral("empty"));
    const H5Lock lock(h5Mutex());
    // 書き終えてから置き換える
    const QString part = path + QStringLiteral(".part");
    {
        NetCdf f(part);
        const QString now = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
        const QString app = QStringLiteral("OpenFDTD-X"), version = QCoreApplication::applicationVersion();
        f.note("Conventions", QStringLiteral("SOFA"));
        f.note("Version", QStringLiteral("2.1"));
        f.note("SOFAConventions", QStringLiteral("SingleRoomSRIR"));
        f.note("SOFAConventionsVersion", QStringLiteral("1.0"));
        f.note("DataType", QStringLiteral("FIR"));
        f.note("RoomType", QStringLiteral("shoebox"));
        f.note("Title", set.title);
        f.note("DateCreated", now);
        f.note("DateModified", now);
        f.note("APIName", app);
        f.note("APIVersion", version);
        f.note("ApplicationName", app);
        f.note("ApplicationVersion", version);
        // 誰のものかは書かない。使う人が必要なら足す
        f.note("AuthorContact", QString());
        f.note("Organization", QString());
        f.note("License", QStringLiteral("No license provided, ask the author for permission"));
        f.note("DatabaseName", set.title);
        f.note("ListenerDescription", set.listener);
        f.note("Comment", set.comment);

        f.dimension('I', 1);
        f.dimension('C', 3);
        f.dimension('R', r);
        f.dimension('E', 1);
        f.dimension('N', n);
        f.dimension('M', m);

        std::vector<double> at, view, up, from, aim, top;
        for (const SofaRoomTake &t : set.takes) {
            const double a = t.facing_deg * 3.14159265358979323846 / 180.0, look[3] = { std::cos(a), std::sin(a), 0.0 };
            double x[3], z[3];
            at.insert(at.end(), t.listener, t.listener + 3);
            axes(look, x, z);
            view.insert(view.end(), x, x + 3);
            up.insert(up.end(), z, z + 3);
            from.insert(from.end(), t.source, t.source + 3);
            axes(t.aim, x, z);
            aim.insert(aim.end(), x, x + 3);
            top.insert(top.end(), z, z + 3);
        }
        // 受音の位置は、頭 (聞く人) から見た方位・仰角・距離。Ambisonics では球面調和関数の番号に意味があり、値は使わない
        std::vector<double> ears(3 * r, 0.0);
        if (set.receiver == SofaRoomSet::Ears) ears = { set.earAzimuth_deg, 0.0, set.earRadius_m, -set.earAzimuth_deg, 0.0, set.earRadius_m };
        const char *kind = set.receiver == SofaRoomSet::Ambisonics ? "spherical harmonics" : "spherical";
        f.variable("ListenerPosition", "MC", at, { { "Type", "cartesian" }, { "Units", "metre" } });
        f.variable("ListenerView", "MC", view, { { "Type", "cartesian" }, { "Units", "metre" } });
        f.variable("ListenerUp", "MC", up);
        f.variable("ReceiverPosition", "RCI", ears, { { "Type", kind }, { "Units", "degree, degree, metre" } });
        f.variable("SourcePosition", "MC", from, { { "Type", "cartesian" }, { "Units", "metre" } });
        f.variable("SourceView", "MC", aim, { { "Type", "cartesian" }, { "Units", "metre" } });
        f.variable("SourceUp", "MC", top);
        f.variable("EmitterPosition", "ECI", { 0.0, 0.0, 0.0 }, { { "Type", "spherical" }, { "Units", "degree, degree, metre" } });
        f.variable("RoomCornerA", "IC", std::vector<double>(set.corner[0], set.corner[0] + 3));
        f.variable("RoomCornerB", "IC", std::vector<double>(set.corner[1], set.corner[1] + 3));
        f.variable("RoomCorners", "I", { 0.0 }, { { "Type", "cartesian" }, { "Units", "metre" } });
        // 全部をもう 1 回写さずに、1 本ずつ書く
        f.variable("Data.IR", "MRN", {}, {}, [&](hid_t to) {
            const hsize_t row[3] = { 1, 1, hsize_t(n) };
            const hid_t here = H5Screate_simple(3, row, nullptr), all = H5Dget_space(to);
            bool ok = here >= 0 && all >= 0;
            std::vector<double> line;
            for (std::size_t i = 0; i < m; ++i)
                for (std::size_t c = 0; c < r && ok; ++c) {
                    line = (*set.takes[i].ir)[c];
                    line.resize(n, 0.0);
                    const hsize_t from3[3] = { hsize_t(i), hsize_t(c), 0 };
                    ok = H5Sselect_hyperslab(all, H5S_SELECT_SET, from3, nullptr, row, nullptr) >= 0
                         && H5Dwrite(to, H5T_NATIVE_DOUBLE, here, all, H5P_DEFAULT, line.data()) >= 0;
                }
            H5Sclose(here);
            H5Sclose(all);
            return ok;
        });
        f.variable("Data.SamplingRate", "I", { set.sampleRateHz }, { { "Units", "hertz" } });
        f.variable("Data.Delay", "IR", std::vector<double>(r, 0.0));
        if (!f.close()) {
            QFile::remove(part);
            return fail(path);
        }
    }
    if ((QFile::exists(path) && !QFile::remove(path)) || !QFile::rename(part, path)) {
        QFile::remove(part);
        return fail(path);
    }
    return true;
#else
    Q_UNUSED(path) Q_UNUSED(set)
    return fail(QStringLiteral("HDF5"));
#endif
}

} // namespace ofd
