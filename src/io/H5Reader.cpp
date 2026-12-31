// H5Reader.cpp
#include "H5Reader.h"
#include "H5Lock.h"

#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStringList>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

#ifdef OFD_USE_HDF5
#include <hdf5.h>
#endif

using namespace ofd;

bool H5Reader::available()
{
#ifdef OFD_USE_HDF5
    return true;
#else
    return false;
#endif
}

// HDF5 の署名 (先頭 8 バイト)。ユーザーブロックがある場合は 512 バイトの
// べき乗倍のオフセットに置かれる仕様なので、そこまで見る。
// これは HDF5 ライブラリを使わないので、無効ビルドでも同じ判定ができる。
bool H5Reader::isHdf5(const QString &path)
{
    static const char kSig[8] = { '\x89', 'H', 'D', 'F', '\r', '\n', '\x1a', '\n' };
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    const qint64 size = f.size();
    for (qint64 off = 0; off == 0 || off < size; off = off ? off * 2 : 512) {
        if (!f.seek(off)) break;
        char buf[8];
        if (f.read(buf, 8) != 8) break;
        if (memcmp(buf, kSig, 8) == 0) return true;
    }
    return false;
}

#ifdef OFD_USE_HDF5

namespace {

void setErr(QString *err, const QString &msg)
{
    if (err) *err = msg;
}

// HDF5 ライブラリの自動エラー出力を止める (初回の open で 1 度だけ)。
// 失敗は戻り値と err 文字列で呼び出し側へ伝えているので、ライブラリが
// stderr へ吐く 7 行のスタックは二重報告のうえ利用者には読めない。
void silenceHdf5Diagnostics()
{
    static const bool done = [] {
        H5Eset_auto2(H5E_DEFAULT, nullptr, nullptr);
        return true;
    }();
    (void)done;
}

// 読み取り用に開く共通口。署名を先に見るので、HDF5 でないファイルには
// ライブラリを一切呼ばない (同じファイルに何度もデータセットを試す
// 呼び出し側でも、出力が繰り返されない)。
hid_t openRead(const QString &path, QString *err)
{
    silenceHdf5Diagnostics();
    if (!QFileInfo::exists(path)) {
        setErr(err, QStringLiteral("cannot open %1 (no such file)").arg(path));
        return -1;
    }
    if (!H5Reader::isHdf5(path)) {
        setErr(err, QStringLiteral("cannot open %1 (not an HDF5 file)").arg(path));
        return -1;
    }
    const hid_t f = H5Fopen(path.toLocal8Bit().constData(), H5F_ACC_RDONLY,
                            H5P_DEFAULT);
    if (f < 0) setErr(err, QStringLiteral("cannot open %1").arg(path));
    return f;
}

QString typeNameOf(hid_t dset)
{
    const hid_t t = H5Dget_type(dset);
    QString name = QStringLiteral("other");
    const H5T_class_t cls = H5Tget_class(t);
    const size_t sz = H5Tget_size(t);
    if (cls == H5T_FLOAT)
        name = (sz == 4) ? QStringLiteral("float32") : QStringLiteral("float64");
    else if (cls == H5T_INTEGER)
        name = QStringLiteral("int%1").arg(qulonglong(sz * 8));
    else if (cls == H5T_STRING)
        name = QStringLiteral("string");
    else if (cls == H5T_COMPOUND)
        name = QStringLiteral("compound");
    H5Tclose(t);
    return name;
}

// H5Ovisit のコールバック: データセットだけを収集する
herr_t visitCb(hid_t obj, const char *name, const H5O_info_t *info, void *op)
{
    if (info->type != H5O_TYPE_DATASET) return 0;
    auto *out = static_cast<QVector<H5DatasetInfo> *>(op);

    // ルートからの絶対パスに正規化 (visit は "." を返すことがある)
    QString path = QString::fromUtf8(name);
    if (path == QLatin1String(".")) return 0;
    if (!path.startsWith(QLatin1Char('/'))) path.prepend(QLatin1Char('/'));

    const hid_t dset = H5Dopen2(obj, name, H5P_DEFAULT);
    if (dset < 0) return 0;
    H5DatasetInfo di;
    di.path = path;
    di.typeName = typeNameOf(dset);
    const hid_t space = H5Dget_space(dset);
    const int nd = H5Sget_simple_extent_ndims(space);
    if (nd > 0) {
        QVector<hsize_t> dims(nd);
        H5Sget_simple_extent_dims(space, dims.data(), nullptr);
        for (const hsize_t d : dims) di.dims.push_back(qlonglong(d));
    }
    H5Sclose(space);
    H5Dclose(dset);
    out->push_back(di);
    return 0;
}

// 開いた HDF5 の id をスコープ終了時にまとめて閉じる (エラー経路の後始末)
struct Ids {
    hid_t file = -1, dset = -1, space = -1, mem = -1;
    ~Ids()
    {
        if (mem >= 0) H5Sclose(mem);
        if (space >= 0) H5Sclose(space);
        if (dset >= 0) H5Dclose(dset);
        if (file >= 0) H5Fclose(file);
    }
};

} // namespace

bool H5Reader::listDatasets(const QString &path, QVector<H5DatasetInfo> &out,
                            QString *err)
{
    const H5Lock lock(h5Mutex());
    out.clear();
    const hid_t file = openRead(path, err);
    if (file < 0) return false;
#if H5_VERSION_GE(1, 12, 0)
    H5Ovisit3(file, H5_INDEX_NAME, H5_ITER_NATIVE, visitCb, &out,
              H5O_INFO_BASIC);
#else
    H5Ovisit(file, H5_INDEX_NAME, H5_ITER_NATIVE, visitCb, &out);
#endif
    H5Fclose(file);
    return true;
}

bool H5Reader::read2D(const QString &path, const QString &dset,
                      QVector<double> &out, int &rows, int &cols, QString *err)
{
    const H5Lock lock(h5Mutex());
    Ids id;
    id.file = openRead(path, err);
    if (id.file < 0) return false;
    id.dset = H5Dopen2(id.file, dset.toUtf8().constData(), H5P_DEFAULT);
    if (id.dset < 0) { setErr(err, QStringLiteral("no dataset %1").arg(dset)); return false; }
    id.space = H5Dget_space(id.dset);
    if (H5Sget_simple_extent_ndims(id.space) != 2) {
        setErr(err, QStringLiteral("%1 is not 2-D").arg(dset));
        return false;
    }
    hsize_t dims[2];
    H5Sget_simple_extent_dims(id.space, dims, nullptr);
    rows = int(dims[0]);
    cols = int(dims[1]);
    out.resize(rows * cols);
    // 型は HDF5 側が double へ変換してくれる (float32 でも可)
    if (H5Dread(id.dset, H5T_NATIVE_DOUBLE, H5S_ALL, H5S_ALL, H5P_DEFAULT,
                out.data()) < 0) {
        setErr(err, QStringLiteral("read failed: %1").arg(dset));
        return false;
    }
    return true;
}

bool H5Reader::read2DWindow(const QString &path, const QString &dset,
                            qlonglong row0, qlonglong col0,
                            int &rows, int &cols, QVector<double> &out,
                            QString *err)
{
    const H5Lock lock(h5Mutex());
    Ids id;
    id.file = openRead(path, err);
    if (id.file < 0) return false;
    id.dset = H5Dopen2(id.file, dset.toUtf8().constData(), H5P_DEFAULT);
    if (id.dset < 0) { setErr(err, QStringLiteral("no dataset %1").arg(dset)); return false; }
    id.space = H5Dget_space(id.dset);
    if (H5Sget_simple_extent_ndims(id.space) != 2) {
        setErr(err, QStringLiteral("%1 is not 2-D").arg(dset));
        return false;
    }
    hsize_t dims[2];
    H5Sget_simple_extent_dims(id.space, dims, nullptr);
    // 要求窓をデータセット内へクランプ (端の海域でも落ちないように)
    row0 = qBound(qlonglong(0), row0, qlonglong(dims[0]) - 1);
    col0 = qBound(qlonglong(0), col0, qlonglong(dims[1]) - 1);
    rows = int(qMin(qlonglong(rows), qlonglong(dims[0]) - row0));
    cols = int(qMin(qlonglong(cols), qlonglong(dims[1]) - col0));
    if (rows <= 0 || cols <= 0) {
        setErr(err, QStringLiteral("empty window in %1").arg(dset));
        return false;
    }
    out.resize(qsizetype(rows) * cols);

    const hsize_t start[2] = { hsize_t(row0), hsize_t(col0) };
    const hsize_t count[2] = { hsize_t(rows), hsize_t(cols) };
    H5Sselect_hyperslab(id.space, H5S_SELECT_SET, start, nullptr, count,
                        nullptr);
    id.mem = H5Screate_simple(2, count, nullptr);
    if (H5Dread(id.dset, H5T_NATIVE_DOUBLE, id.mem, id.space, H5P_DEFAULT,
                out.data()) < 0) {
        setErr(err, QStringLiteral("read failed: %1").arg(dset));
        return false;
    }
    return true;
}

bool H5Reader::read1DWindow(const QString &path, const QString &dset,
                            qlonglong i0, int &count, QVector<double> &out,
                            QString *err)
{
    const H5Lock lock(h5Mutex());
    Ids id;
    id.file = openRead(path, err);
    if (id.file < 0) return false;
    id.dset = H5Dopen2(id.file, dset.toUtf8().constData(), H5P_DEFAULT);
    if (id.dset < 0) { setErr(err, QStringLiteral("no dataset %1").arg(dset)); return false; }
    id.space = H5Dget_space(id.dset);
    if (H5Sget_simple_extent_ndims(id.space) != 1) {
        setErr(err, QStringLiteral("%1 is not 1-D").arg(dset));
        return false;
    }
    hsize_t dims[1];
    H5Sget_simple_extent_dims(id.space, dims, nullptr);
    i0 = qBound(qlonglong(0), i0, qlonglong(dims[0]) - 1);
    count = int(qMin(qlonglong(count), qlonglong(dims[0]) - i0));
    if (count <= 0) {
        setErr(err, QStringLiteral("empty window in %1").arg(dset));
        return false;
    }
    out.resize(count);
    const hsize_t start[1] = { hsize_t(i0) };
    const hsize_t cnt[1] = { hsize_t(count) };
    H5Sselect_hyperslab(id.space, H5S_SELECT_SET, start, nullptr, cnt, nullptr);
    id.mem = H5Screate_simple(1, cnt, nullptr);
    if (H5Dread(id.dset, H5T_NATIVE_DOUBLE, id.mem, id.space, H5P_DEFAULT,
                out.data()) < 0) {
        setErr(err, QStringLiteral("read failed: %1").arg(dset));
        return false;
    }
    return true;
}

bool H5Reader::readFrame(const QString &path, const QString &dset, int frame,
                         QVector<double> &out, int &rows, int &cols,
                         QString *err)
{
    const H5Lock lock(h5Mutex());
    Ids id;
    id.file = openRead(path, err);
    if (id.file < 0) return false;
    id.dset = H5Dopen2(id.file, dset.toUtf8().constData(), H5P_DEFAULT);
    if (id.dset < 0) { setErr(err, QStringLiteral("no dataset %1").arg(dset)); return false; }
    id.space = H5Dget_space(id.dset);
    if (H5Sget_simple_extent_ndims(id.space) != 3) {
        setErr(err, QStringLiteral("%1 is not 3-D").arg(dset));
        return false;
    }
    hsize_t dims[3];
    H5Sget_simple_extent_dims(id.space, dims, nullptr);
    if (frame < 0 || hsize_t(frame) >= dims[0]) {
        setErr(err, QStringLiteral("frame %1 out of range").arg(frame));
        return false;
    }
    rows = int(dims[1]);
    cols = int(dims[2]);
    out.resize(rows * cols);

    const hsize_t start[3] = { hsize_t(frame), 0, 0 };
    const hsize_t count[3] = { 1, dims[1], dims[2] };
    H5Sselect_hyperslab(id.space, H5S_SELECT_SET, start, nullptr, count,
                        nullptr);
    const hsize_t memDims[2] = { dims[1], dims[2] };
    id.mem = H5Screate_simple(2, memDims, nullptr);
    if (H5Dread(id.dset, H5T_NATIVE_DOUBLE, id.mem, id.space, H5P_DEFAULT,
                out.data()) < 0) {
        setErr(err, QStringLiteral("read failed: %1").arg(dset));
        return false;
    }
    return true;
}

bool H5Reader::readOuter(const QString &path, const QString &dset, int index,
                         std::vector<float> &out, QVector<qlonglong> &dims,
                         QString *err)
{
    const H5Lock lock(h5Mutex());
    out.clear();
    dims.clear();
    Ids id;
    id.file = openRead(path, err);
    if (id.file < 0) return false;
    id.dset = H5Dopen2(id.file, dset.toUtf8().constData(), H5P_DEFAULT);
    if (id.dset < 0) { setErr(err, QStringLiteral("no dataset %1").arg(dset)); return false; }
    id.space = H5Dget_space(id.dset);
    const int nd = H5Sget_simple_extent_ndims(id.space);
    if (nd < 1) { setErr(err, QStringLiteral("%1 is a scalar").arg(dset)); return false; }
    std::vector<hsize_t> count(static_cast<std::size_t>(nd)), start(count.size(), 0);
    H5Sget_simple_extent_dims(id.space, count.data(), nullptr);
    if (index < 0 || hsize_t(index) >= count[0]) {
        setErr(err, QStringLiteral("%1: no entry %2").arg(dset).arg(index));
        return false;
    }
    start[0] = hsize_t(index);
    count[0] = 1;
    hsize_t total = 1;
    for (int d = 1; d < nd; ++d) {
        dims.push_back(qlonglong(count[std::size_t(d)]));
        total *= count[std::size_t(d)];
    }
    out.resize(std::size_t(total));
    if (total == 0) return true;
    H5Sselect_hyperslab(id.space, H5S_SELECT_SET, start.data(), nullptr, count.data(), nullptr);
    id.mem = H5Screate_simple(1, &total, nullptr);
    if (H5Dread(id.dset, H5T_NATIVE_FLOAT, id.mem, id.space, H5P_DEFAULT, out.data()) < 0) {
        out.clear();
        setErr(err, QStringLiteral("read failed: %1").arg(dset));
        return false;
    }
    return true;
}

bool H5Reader::readStringAttribute(const QString &path, const QString &object,
                                   const QString &name, QString *out)
{
    const H5Lock lock(h5Mutex());
    Ids id;
    id.file = openRead(path, nullptr);
    if (id.file < 0) return false;
    const QByteArray at = object.toUtf8(), key = name.toUtf8();
    if (H5Aexists_by_name(id.file, at.constData(), key.constData(), H5P_DEFAULT) <= 0) return false;
    const hid_t attr = H5Aopen_by_name(id.file, at.constData(), key.constData(), H5P_DEFAULT, H5P_DEFAULT);
    if (attr < 0) return false;
    const hid_t type = H5Aget_type(attr);
    id.space = H5Aget_space(attr);
    bool ok = false;
    if (H5Tget_class(type) == H5T_STRING && H5Sget_simple_extent_npoints(id.space) == 1) {
        if (H5Tis_variable_str(type) > 0) {
            char *text = nullptr;
            const hid_t mem = H5Tcopy(H5T_C_S1);
            H5Tset_size(mem, H5T_VARIABLE);
            H5Tset_cset(mem, H5Tget_cset(type));
            if (H5Aread(attr, mem, &text) >= 0 && text) {
                *out = QString::fromUtf8(text);
                ok = true;
            }
            if (text) H5free_memory(text);
            H5Tclose(mem);
        } else {
            QByteArray text(int(H5Tget_size(type)) + 1, '\0');
            if (H5Aread(attr, type, text.data()) >= 0) {
                *out = QString::fromUtf8(text.constData());
                ok = true;
            }
        }
    }
    H5Tclose(type);
    H5Aclose(attr);
    return ok;
}

bool H5Reader::readAll(const QString &path, const QString &dset,
                       QVector<double> &out, QVector<qlonglong> &dims,
                       QString *err)
{
    const H5Lock lock(h5Mutex());
    out.clear();
    dims.clear();
    Ids id;
    id.file = openRead(path, err);
    if (id.file < 0) return false;
    id.dset = H5Dopen2(id.file, dset.toUtf8().constData(), H5P_DEFAULT);
    if (id.dset < 0) { setErr(err, QStringLiteral("no dataset %1").arg(dset)); return false; }
    id.space = H5Dget_space(id.dset);
    const int nd = H5Sget_simple_extent_ndims(id.space);
    if (nd < 0 || nd > 4) {
        setErr(err, QStringLiteral("%1: unsupported rank %2").arg(dset).arg(nd));
        return false;
    }
    qlonglong total = 1;
    if (nd > 0) {
        QVector<hsize_t> hdims(nd);
        H5Sget_simple_extent_dims(id.space, hdims.data(), nullptr);
        for (const hsize_t d : hdims) {
            dims.push_back(qlonglong(d));
            total *= qlonglong(d);
        }
    }
    if (total <= 0) return true;    // 空データセット (dims は返す)
    out.resize(int(total));
    if (H5Dread(id.dset, H5T_NATIVE_DOUBLE, H5S_ALL, H5S_ALL, H5P_DEFAULT,
                out.data()) < 0) {
        setErr(err, QStringLiteral("read failed: %1").arg(dset));
        return false;
    }
    return true;
}

namespace {

// ── 旧レイアウト (/data%06d + /metadata) の共通処理 ─────────────────────────
struct OldGrid {
    qlonglong nx = 0, ny = 0, nz = 0, ni = 0, nj = 0, nk = 0, n0 = 0, nn = 0;
};

bool readOldGrid(const QString &path, OldGrid &g)
{
    auto scalarInt = [&](const char *name, qlonglong *out) {
        QVector<double> v;
        QVector<qlonglong> d;
        if (!H5Reader::readAll(path,
                QStringLiteral("/metadata/%1").arg(QLatin1String(name)), v, d)
            || v.size() != 1)
            return false;
        *out = qlonglong(v[0]);
        return true;
    };
    return scalarInt("Nx", &g.nx) && scalarInt("Ny", &g.ny) &&
           scalarInt("Nz", &g.nz) && scalarInt("Ni", &g.ni) &&
           scalarInt("Nj", &g.nj) && scalarInt("Nk", &g.nk) &&
           scalarInt("N0", &g.n0) && scalarInt("NN", &g.nn) &&
           g.nx > 0 && g.ny > 0 && g.nz > 0 && g.nn > 0;
}

// /data%06d/<comp> を反復番号の昇順で列挙する
QStringList oldGroupSeries(const QString &path, const QString &comp)
{
    QVector<H5DatasetInfo> infos;
    if (!H5Reader::listDatasets(path, infos)) return QStringList();
    const QRegularExpression re(
        QStringLiteral("^/data(\\d+)/%1$").arg(comp));
    QVector<QPair<qlonglong, QString>> hits;
    for (const H5DatasetInfo &di : infos) {
        const QRegularExpressionMatch m = re.match(di.path);
        if (m.hasMatch() && di.dims.size() == 4)
            hits.append({ m.captured(1).toLongLong(), di.path });
    }
    std::sort(hits.begin(), hits.end());
    QStringList out;
    for (const auto &h : hits) out << h.second;
    return out;
}

// 断面軸 axis (0=X, 1=Y, 2=Z) と位置 index (-1 = 中央) を [0, n-1] に丸める
qlonglong clampSliceIndex(int index, qlonglong nNodes)
{
    if (index < 0) return (nNodes - 1) / 2;
    return qBound<qlonglong>(0, qlonglong(index), nNodes - 1);
}

// 1 ノードの値。v は成分ごとの実部 3 つ (+ 虚部 3 つ = nc 6)
template <typename T>
double nodeValue(const T *v, int nc, int part)
{
    if (part >= 0 && nc == 3) return double(v[part]);       // 符号つきの瞬時値
    double s = 0.0;
    for (int c = 0; c < nc; ++c)
        if (part < 0 || c % 3 == part) s += double(v[c]) * double(v[c]);
    return std::sqrt(s);
}

// {1,F,NN,6} のうち 1 周波数ぶんだけを読む (全周波数を展開しない)
bool readOldField(const QString &path, const QString &dset, const OldGrid &g,
                  int freq, std::vector<double> &e, QString *err)
{
    Ids id;
    id.file = openRead(path, err);
    if (id.file < 0) return false;
    id.dset = H5Dopen2(id.file, dset.toUtf8().constData(), H5P_DEFAULT);
    if (id.dset < 0) {
        setErr(err, QStringLiteral("cannot open %1").arg(dset));
        return false;
    }
    id.space = H5Dget_space(id.dset);
    hsize_t d[4];
    if (H5Sget_simple_extent_ndims(id.space) != 4 ||
        H5Sget_simple_extent_dims(id.space, d, nullptr) != 4 ||
        d[0] < 1 || qlonglong(d[2]) != g.nn || d[3] != 6) {
        setErr(err, QStringLiteral("%1: unexpected shape").arg(dset));
        return false;
    }
    if (freq < 0 || hsize_t(freq) >= d[1]) {
        setErr(err, QStringLiteral("frequency %1 out of range").arg(freq));
        return false;
    }
    const hsize_t start[4] = { 0, hsize_t(freq), 0, 0 };
    const hsize_t count[4] = { 1, 1, d[2], 6 };
    H5Sselect_hyperslab(id.space, H5S_SELECT_SET, start, nullptr, count,
                        nullptr);
    const hsize_t md[1] = { d[2] * 6 };
    id.mem = H5Screate_simple(1, md, nullptr);
    e.assign(std::size_t(md[0]), 0.0);
    if (H5Dread(id.dset, H5T_NATIVE_DOUBLE, id.mem, id.space, H5P_DEFAULT,
                e.data()) < 0) {
        setErr(err, QStringLiteral("read failed: %1").arg(dset));
        return false;
    }
    return true;
}

// {1,F,NN,6} のノード場 → axis/index の断面。行 0 = 上側
bool oldSliceFrom(const QString &path, const QString &dset, const OldGrid &g,
                  int axis, int index, QVector<double> &cells,
                  int &rows, int &cols, QString *err,
                  int part = -1, int freq = 0)
{
    std::vector<double> e;
    if (!readOldField(path, dset, g, freq, e, err)) return false;
    // 断面の 2 軸 (列方向 u, 行方向 v) と固定軸のノード位置
    const qlonglong nNodes[3] = { g.nx + 1, g.ny + 1, g.nz + 1 };
    int uAxis = 0, vAxis = 1;
    H5Reader::seriesSliceAxes(axis, &uAxis, &vAxis);
    const qlonglong fixed = clampSliceIndex(index, nNodes[axis]);
    cols = int(nNodes[uAxis]);
    rows = int(nNodes[vAxis]);
    cells.resize(qsizetype(cols) * rows);
    for (qlonglong v = 0; v < nNodes[vAxis]; ++v) {
        for (qlonglong u = 0; u < nNodes[uAxis]; ++u) {
            qlonglong ijk[3];
            ijk[axis] = fixed;
            ijk[uAxis] = u;
            ijk[vAxis] = v;
            const qlonglong node = g.ni * ijk[0] + g.nj * ijk[1]
                                 + g.nk * ijk[2] + g.n0;
            if (node < 0 || node >= g.nn) {
                setErr(err, QStringLiteral("node index out of range"));
                cells.clear();
                rows = cols = 0;
                return false;
            }
            // 行 0 = 行方向軸の + 側 (画面上側)
            cells[qsizetype((nNodes[vAxis] - 1 - v) * nNodes[uAxis] + u)] =
                nodeValue(e.data() + node * 6, 6, part);
        }
    }
    return true;
}

} // namespace

bool H5Reader::readOfdMidSlice(const QString &path, QVector<double> &cells,
                               int &rows, int &cols, QString *groupName,
                               QString *err)
{
    const H5Lock lock(h5Mutex());
    cells.clear();
    rows = cols = 0;

    // ── (a) 新レイアウト: /freqdomain/E {F, Nx+1, Ny+1, Nz+1, 3, 2} ────────
    // 既に (i,j,k) の空間形状なので k 中央断面だけをハイパースラブで読む
    // (大規模格子で全体を読まない)
    {
        Ids id;
        id.file = openRead(path, err);
        if (id.file < 0) return false;
        if (H5Lexists(id.file, "/freqdomain", H5P_DEFAULT) > 0 &&
            H5Lexists(id.file, "/freqdomain/E", H5P_DEFAULT) > 0) {
            id.dset = H5Dopen2(id.file, "/freqdomain/E", H5P_DEFAULT);
            if (id.dset >= 0) {
                id.space = H5Dget_space(id.dset);
                hsize_t d[6];
                if (H5Sget_simple_extent_ndims(id.space) == 6 &&
                    H5Sget_simple_extent_dims(id.space, d, nullptr) == 6 &&
                    d[0] >= 1 && d[4] == 3 && d[5] == 2) {
                    const hsize_t nx1 = d[1], ny1 = d[2], nz1 = d[3];
                    const hsize_t kmid = (nz1 > 0) ? (nz1 - 1) / 2 : 0;
                    const hsize_t start[6] = { 0, 0, 0, kmid, 0, 0 };
                    const hsize_t count[6] = { 1, nx1, ny1, 1, 3, 2 };
                    H5Sselect_hyperslab(id.space, H5S_SELECT_SET, start,
                                        nullptr, count, nullptr);
                    const hsize_t mdims[3] = { nx1, ny1, 6 };
                    id.mem = H5Screate_simple(3, mdims, nullptr);
                    QVector<double> buf(int(nx1 * ny1 * 6));
                    if (H5Dread(id.dset, H5T_NATIVE_DOUBLE, id.mem, id.space,
                                H5P_DEFAULT, buf.data()) < 0) {
                        setErr(err,
                               QStringLiteral("read failed: /freqdomain/E"));
                        return false;
                    }
                    cols = int(nx1);
                    rows = int(ny1);
                    cells.resize(cols * rows);
                    for (hsize_t i = 0; i < nx1; ++i) {
                        for (hsize_t j = 0; j < ny1; ++j) {
                            const qlonglong base =
                                (qlonglong(i) * qlonglong(ny1) +
                                 qlonglong(j)) * 6;
                            double s = 0.0;
                            for (int c = 0; c < 6; ++c) {
                                const double v = buf[int(base + c)];
                                s += v * v;
                            }
                            // 行 0 = +y 側 (ヒートマップは行順で描画)
                            cells[int((ny1 - 1 - j) * nx1 + i)] =
                                std::sqrt(s);
                        }
                    }
                    if (groupName)
                        *groupName = QStringLiteral("freqdomain");
                    return true;
                }
            }
        }
    }

    // ── (b) 旧レイアウト: 最終 /data%06d/E + /metadata 格子定数 ─────────────
    const QStringList groups = oldGroupSeries(path, QStringLiteral("E"));
    if (groups.isEmpty()) {
        setErr(err, QStringLiteral("no /data%06d/E dataset"));
        return false;
    }
    OldGrid g;
    if (!readOldGrid(path, g)) {
        setErr(err, QStringLiteral("missing /metadata grid constants"));
        return false;
    }
    if (!oldSliceFrom(path, groups.last(), g, 2, -1, cells, rows, cols, err))
        return false;
    if (groupName)
        *groupName = groups.last().section(QLatin1Char('/'), 1, 1);
    return true;
}

bool H5Reader::readOfdSeriesTimes(const QString &path, const QString &comp,
                                  QVector<double> &out, QString *err)
{
    const H5Lock lock(h5Mutex());
    out.clear();
    Ids id;
    id.file = openRead(path, err);
    if (id.file < 0) return false;
    // E は /timeseries/time、H は半ステップずれるので /timeseries/time_H
    const QByteArray ds = (comp == QLatin1String("H"))
                              ? QByteArrayLiteral("/timeseries/time_H")
                              : QByteArrayLiteral("/timeseries/time");
    if (H5Lexists(id.file, "/timeseries", H5P_DEFAULT) <= 0 ||
        H5Lexists(id.file, ds.constData(), H5P_DEFAULT) <= 0) {
        setErr(err, QStringLiteral("no time dataset for %1").arg(comp));
        return false;
    }
    id.dset = H5Dopen2(id.file, ds.constData(), H5P_DEFAULT);
    if (id.dset < 0) { setErr(err, QStringLiteral("cannot open the time dataset"));
                       return false; }
    id.space = H5Dget_space(id.dset);
    hsize_t d[1];
    if (H5Sget_simple_extent_ndims(id.space) != 1 ||
        H5Sget_simple_extent_dims(id.space, d, nullptr) != 1 || d[0] == 0) {
        setErr(err, QStringLiteral("the time dataset is not a 1-D array"));
        return false;
    }
    std::vector<double> buf(std::size_t(d[0]), 0.0);
    if (H5Dread(id.dset, H5T_NATIVE_DOUBLE, H5S_ALL, H5S_ALL, H5P_DEFAULT,
                buf.data()) < 0) {
        setErr(err, QStringLiteral("cannot read the time dataset"));
        return false;
    }
    out.reserve(int(buf.size()));
    for (std::size_t i = 0; i < buf.size(); ++i) out.push_back(buf[i]);
    return true;
}

bool H5Reader::ofdSeriesInfo(const QString &path, const QString &comp,
                             H5OfdSeriesInfo &out, QString *err)
{
    const H5Lock lock(h5Mutex());
    out = H5OfdSeriesInfo();

    // ── 新: /timeseries/<comp> {Nt, Nx+1, Ny+1, Nz+1, 3} ───────────────────
    {
        Ids id;
        id.file = openRead(path, err);
        if (id.file < 0) return false;
        const QByteArray ds = (QStringLiteral("/timeseries/") + comp).toUtf8();
        if (H5Lexists(id.file, "/timeseries", H5P_DEFAULT) > 0 &&
            H5Lexists(id.file, ds.constData(), H5P_DEFAULT) > 0) {
            id.dset = H5Dopen2(id.file, ds.constData(), H5P_DEFAULT);
            if (id.dset >= 0) {
                id.space = H5Dget_space(id.dset);
                hsize_t d[5];
                if (H5Sget_simple_extent_ndims(id.space) == 5 &&
                    H5Sget_simple_extent_dims(id.space, d, nullptr) == 5 &&
                    d[4] == 3) {
                    out.frames = int(d[0]);
                    out.cols = int(d[1]);
                    out.rows = int(d[2]);
                    out.nx1 = int(d[1]);
                    out.ny1 = int(d[2]);
                    out.nz1 = int(d[3]);
                    out.instantaneous = true;
                    return true;
                }
            }
        }
    }

    // ── 旧: /data%06d/<comp> のグループ列 ───────────────────────────────────
    const QStringList groups = oldGroupSeries(path, comp);
    if (groups.isEmpty()) {
        setErr(err, QStringLiteral("no time series for %1").arg(comp));
        return false;
    }
    OldGrid g;
    if (!readOldGrid(path, g)) {
        setErr(err, QStringLiteral("missing /metadata grid constants"));
        return false;
    }
    out.frames = groups.size();
    out.cols = int(g.nx + 1);
    out.rows = int(g.ny + 1);
    out.nx1 = int(g.nx + 1);
    out.ny1 = int(g.ny + 1);
    out.nz1 = int(g.nz + 1);
    out.instantaneous = false;
    QVector<H5DatasetInfo> infos;
    if (listDatasets(path, infos))
        for (const H5DatasetInfo &di : infos)
            if (di.path == groups.first()) out.freqs = int(di.dims.value(1));
    return true;
}

bool H5Reader::readOfdSeriesFrame(const QString &path, const QString &comp,
                                  int frame, int axis, int index,
                                  QVector<double> &cells,
                                  int &rows, int &cols, QString *label,
                                  QString *err, int part, int freq)
{
    part = qBound(-1, part, 2);
    const H5Lock lock(h5Mutex());
    cells.clear();
    rows = cols = 0;
    axis = qBound(0, axis, 2);

    // ── 新: /timeseries/<comp> の 1 フレームをハイパースラブで読む ──────────
    {
        Ids id;
        id.file = openRead(path, err);
        if (id.file < 0) return false;
        const QByteArray ds = (QStringLiteral("/timeseries/") + comp).toUtf8();
        if (H5Lexists(id.file, "/timeseries", H5P_DEFAULT) > 0 &&
            H5Lexists(id.file, ds.constData(), H5P_DEFAULT) > 0) {
            id.dset = H5Dopen2(id.file, ds.constData(), H5P_DEFAULT);
            if (id.dset >= 0) {
                id.space = H5Dget_space(id.dset);
                hsize_t d[5];
                if (H5Sget_simple_extent_ndims(id.space) == 5 &&
                    H5Sget_simple_extent_dims(id.space, d, nullptr) == 5 &&
                    d[4] == 3) {
                    if (frame < 0 || hsize_t(frame) >= d[0]) {
                        setErr(err, QStringLiteral("frame %1 out of range")
                                        .arg(frame));
                        return false;
                    }
                    // 空間軸 (0=X,1=Y,2=Z) はデータセットの次元 1..3。
                    // 断面の列軸 u / 行軸 v (行 0 = v の + 側)
                    int uAxis = 0, vAxis = 2;
                    seriesSliceAxes(axis, &uAxis, &vAxis);
                    const hsize_t nNodes[3] = { d[1], d[2], d[3] };
                    const hsize_t fixed = hsize_t(clampSliceIndex(
                        index, qlonglong(nNodes[axis])));
                    hsize_t start[5] = { hsize_t(frame), 0, 0, 0, 0 };
                    hsize_t count[5] = { 1, d[1], d[2], d[3], 3 };
                    start[1 + axis] = fixed;
                    count[1 + axis] = 1;
                    H5Sselect_hyperslab(id.space, H5S_SELECT_SET, start,
                                        nullptr, count, nullptr);
                    const hsize_t nu = nNodes[uAxis], nv = nNodes[vAxis];
                    // メモリ側は選択と同じ要素数 {nu, nv, 3}。ハイパースラブは
                    // i→j→k の格納順を保つので、残る 2 軸は常に (u 外側,
                    // v 内側) の順になる
                    const hsize_t md[3] = { nu, nv, 3 };
                    id.mem = H5Screate_simple(3, md, nullptr);
                    std::vector<double> buf(std::size_t(nu) * std::size_t(nv) * 3);
                    if (H5Dread(id.dset, H5T_NATIVE_DOUBLE, id.mem, id.space,
                                H5P_DEFAULT, buf.data()) < 0) {
                        setErr(err, QStringLiteral("read failed: %1")
                                        .arg(QString::fromUtf8(ds)));
                        return false;
                    }
                    // buf は残った 2 軸を i→j→k の順に並べたもの:
                    //   axis=2 (k 固定): [i][j] / axis=1 (j 固定): [i][k]
                    //   axis=0 (i 固定): [j][k]
                    // → 外側 = uAxis (X or Y)、内側 = vAxis (Y or Z) …
                    //   ただし axis=0 のときは外側 j = uAxis, 内側 k = vAxis
                    cols = int(nu);
                    rows = int(nv);
                    cells.resize(qsizetype(cols) * rows);
                    for (hsize_t u = 0; u < nu; ++u) {
                        for (hsize_t v = 0; v < nv; ++v) {
                            const qlonglong base =
                                (qlonglong(u) * qlonglong(nv) +
                                 qlonglong(v)) * 3;
                            cells[qsizetype((nv - 1 - v) * nu + u)] =
                                nodeValue(buf.data() + base, 3, part);
                        }
                    }
                    if (label) {
                        // 時刻 [s] (E は time、H は time_H — 半ステップずれ)
                        QVector<double> t;
                        QVector<qlonglong> td;
                        const QString tname = (comp == QLatin1String("H"))
                            ? QStringLiteral("/timeseries/time_H")
                            : QStringLiteral("/timeseries/time");
                        if (readAll(path, tname, t, td) && frame < t.size())
                            *label = QStringLiteral("t = %1 s")
                                .arg(QString::number(t[frame], 'g', 4));
                        else
                            *label = QStringLiteral("frame %1").arg(frame);
                    }
                    return true;
                }
            }
        }
    }

    // ── 旧: frame 番目の /data%06d/<comp> グループ ──────────────────────────
    const QStringList groups = oldGroupSeries(path, comp);
    if (groups.isEmpty()) {
        setErr(err, QStringLiteral("no time series for %1").arg(comp));
        return false;
    }
    if (frame < 0 || frame >= groups.size()) {
        setErr(err, QStringLiteral("frame %1 out of range").arg(frame));
        return false;
    }
    OldGrid g;
    if (!readOldGrid(path, g)) {
        setErr(err, QStringLiteral("missing /metadata grid constants"));
        return false;
    }
    if (!oldSliceFrom(path, groups[frame], g, axis, index, cells, rows, cols,
                      err, part, freq))
        return false;
    if (label)
        *label = groups[frame].section(QLatin1Char('/'), 1, 1);
    return true;
}

bool H5Reader::ofdFramePlaneRange(const QString &path, const QString &comp,
                                  int frame, int part, int freq,
                                  QVector<double> lo[3], QVector<double> hi[3],
                                  QString *err)
{
    const H5Lock lock(h5Mutex());
    part = qBound(-1, part, 2);
    for (int a = 0; a < 3; ++a) { lo[a].clear(); hi[a].clear(); }

    const auto begin = [&](const qlonglong n[3]) {
        for (int a = 0; a < 3; ++a) {
            lo[a].fill(std::numeric_limits<double>::infinity(), qsizetype(n[a]));
            hi[a].fill(-std::numeric_limits<double>::infinity(),
                       qsizetype(n[a]));
        }
    };
    const auto put = [&](qlonglong i, qlonglong j, qlonglong k, double v) {
        if (!std::isfinite(v)) return;
        const qlonglong at[3] = { i, j, k };
        for (int a = 0; a < 3; ++a) {
            double &l = lo[a][qsizetype(at[a])], &h = hi[a][qsizetype(at[a])];
            if (v < l) l = v;
            if (v > h) h = v;
        }
    };

    // ── 新: /timeseries/<comp> の 1 コマ ────────────────────────────────────
    {
        Ids id;
        id.file = openRead(path, err);
        if (id.file < 0) return false;
        const QByteArray ds = (QStringLiteral("/timeseries/") + comp).toUtf8();
        if (H5Lexists(id.file, "/timeseries", H5P_DEFAULT) > 0 &&
            H5Lexists(id.file, ds.constData(), H5P_DEFAULT) > 0 &&
            (id.dset = H5Dopen2(id.file, ds.constData(), H5P_DEFAULT)) >= 0) {
            id.space = H5Dget_space(id.dset);
            hsize_t d[5];
            if (H5Sget_simple_extent_ndims(id.space) == 5 &&
                H5Sget_simple_extent_dims(id.space, d, nullptr) == 5 &&
                d[4] == 3) {
                if (frame < 0 || hsize_t(frame) >= d[0]) {
                    setErr(err, QStringLiteral("frame %1 out of range")
                                    .arg(frame));
                    return false;
                }
                const hsize_t start[5] = { hsize_t(frame), 0, 0, 0, 0 };
                const hsize_t count[5] = { 1, d[1], d[2], d[3], 3 };
                H5Sselect_hyperslab(id.space, H5S_SELECT_SET, start, nullptr,
                                    count, nullptr);
                const hsize_t md[1] = { d[1] * d[2] * d[3] * 3 };
                id.mem = H5Screate_simple(1, md, nullptr);
                std::vector<float> buf(std::size_t(md[0]), 0.0f);
                if (H5Dread(id.dset, H5T_NATIVE_FLOAT, id.mem, id.space,
                            H5P_DEFAULT, buf.data()) < 0) {
                    setErr(err, QStringLiteral("read failed: %1")
                                    .arg(QString::fromUtf8(ds)));
                    return false;
                }
                const qlonglong n[3] = { qlonglong(d[1]), qlonglong(d[2]),
                                         qlonglong(d[3]) };
                begin(n);
                const float *p = buf.data();
                for (qlonglong i = 0; i < n[0]; ++i)
                    for (qlonglong j = 0; j < n[1]; ++j)
                        for (qlonglong k = 0; k < n[2]; ++k, p += 3)
                            put(i, j, k, nodeValue(p, 3, part));
                return true;
            }
        }
    }

    // ── 旧: frame 番目の /data%06d/<comp> ───────────────────────────────────
    const QStringList groups = oldGroupSeries(path, comp);
    if (frame < 0 || frame >= groups.size()) {
        setErr(err, QStringLiteral("frame %1 out of range").arg(frame));
        return false;
    }
    OldGrid g;
    if (!readOldGrid(path, g)) {
        setErr(err, QStringLiteral("missing /metadata grid constants"));
        return false;
    }
    std::vector<double> e;
    if (!readOldField(path, groups[frame], g, freq, e, err)) return false;
    const qlonglong n[3] = { g.nx + 1, g.ny + 1, g.nz + 1 };
    begin(n);
    for (qlonglong i = 0; i < n[0]; ++i)
        for (qlonglong j = 0; j < n[1]; ++j)
            for (qlonglong k = 0; k < n[2]; ++k) {
                const qlonglong node = g.ni * i + g.nj * j + g.nk * k + g.n0;
                if (node < 0 || node >= g.nn) {
                    setErr(err, QStringLiteral("node index out of range"));
                    return false;
                }
                put(i, j, k, nodeValue(e.data() + node * 6, 6, part));
            }
    return true;
}

bool H5Reader::readOfdNodeSeries(const QString &path, const QString &comp,
                                 const int node[3], QVector<double> out[3],
                                 QString *err)
{
    const H5Lock lock(h5Mutex());
    for (int c = 0; c < 3; ++c) out[c].clear();
    Ids id;
    id.file = openRead(path, err);
    if (id.file < 0) return false;
    const QByteArray ds = (QStringLiteral("/timeseries/") + comp).toUtf8();
    if (H5Lexists(id.file, "/timeseries", H5P_DEFAULT) <= 0 ||
        H5Lexists(id.file, ds.constData(), H5P_DEFAULT) <= 0 ||
        (id.dset = H5Dopen2(id.file, ds.constData(), H5P_DEFAULT)) < 0) {
        setErr(err, QStringLiteral("no time series for %1").arg(comp));
        return false;
    }
    id.space = H5Dget_space(id.dset);
    hsize_t d[5];
    if (H5Sget_simple_extent_ndims(id.space) != 5 ||
        H5Sget_simple_extent_dims(id.space, d, nullptr) != 5 || d[4] != 3) {
        setErr(err, QStringLiteral("unexpected shape"));
        return false;
    }
    for (int a = 0; a < 3; ++a)
        if (node[a] < 0 || hsize_t(node[a]) >= d[1 + a]) {
            setErr(err, QStringLiteral("node index out of range"));
            return false;
        }
    const hsize_t start[5] = { 0, hsize_t(node[0]), hsize_t(node[1]),
                               hsize_t(node[2]), 0 };
    const hsize_t count[5] = { d[0], 1, 1, 1, 3 };
    H5Sselect_hyperslab(id.space, H5S_SELECT_SET, start, nullptr, count,
                        nullptr);
    const hsize_t md[1] = { d[0] * 3 };
    id.mem = H5Screate_simple(1, md, nullptr);
    std::vector<double> buf(std::size_t(md[0]), 0.0);
    if (H5Dread(id.dset, H5T_NATIVE_DOUBLE, id.mem, id.space, H5P_DEFAULT,
                buf.data()) < 0) {
        setErr(err, QStringLiteral("read failed: %1")
                        .arg(QString::fromUtf8(ds)));
        return false;
    }
    for (std::size_t i = 0; i < buf.size(); ++i)
        out[i % 3].push_back(buf[i]);
    return true;
}

bool H5Reader::ofdGridCoords(const QString &path, QVector<double> &xs,
                             QVector<double> &ys, QVector<double> &zs,
                             QString *err)
{
    const H5Lock lock(h5Mutex());
    xs.clear();
    ys.clear();
    zs.clear();

    Ids id;
    id.file = openRead(path, err);
    if (id.file < 0) return false;

    // 節点座標の置き場所は 2 通り: 新レイアウトは /geometry、旧レイアウトは
    // /metadata (実ファイルで確認済み: /metadata/Xn {Nx+1} native double)。
    // 軸ごとに新 → 旧の順で探すので、片方にしか無いファイルでも拾える。
    static const char *const kGroups[2] = { "/geometry", "/metadata" };
    static const char *const kNames[3]  = { "Xn", "Yn", "Zn" };
    QVector<double> *const dst[3] = { &xs, &ys, &zs };

    int found = 0;
    for (int a = 0; a < 3; ++a) {
        for (const char *grp : kGroups) {
            if (H5Lexists(id.file, grp, H5P_DEFAULT) <= 0) continue;
            const QByteArray name = QByteArray(grp) + '/' + kNames[a];
            if (H5Lexists(id.file, name.constData(), H5P_DEFAULT) <= 0)
                continue;
            const hid_t ds = H5Dopen2(id.file, name.constData(), H5P_DEFAULT);
            if (ds < 0) continue;
            const hid_t sp = H5Dget_space(ds);
            hsize_t d[1] = { 0 };
            bool ok = false;
            if (H5Sget_simple_extent_ndims(sp) == 1 &&
                H5Sget_simple_extent_dims(sp, d, nullptr) == 1 && d[0] > 0) {
                const int n = int(d[0]);
                QVector<double> v(n);
                // 型変換は HDF5 任せ (float32 で書かれていても double で読む)
                ok = (H5Dread(ds, H5T_NATIVE_DOUBLE, H5S_ALL, H5S_ALL,
                              H5P_DEFAULT, v.data()) >= 0);
                if (ok) *dst[a] = v;
            }
            H5Sclose(sp);
            H5Dclose(ds);
            if (ok) { ++found; break; }
        }
    }
    if (found == 0) {
        setErr(err, QStringLiteral("no grid coordinates "
                                   "(/geometry or /metadata Xn,Yn,Zn)"));
        return false;
    }
    return true;
}

#else // !OFD_USE_HDF5 — スタブ (available() = false を見て呼び出し側が抑止)

bool H5Reader::listDatasets(const QString &, QVector<H5DatasetInfo> &out,
                            QString *err)
{
    out.clear();
    if (err) *err = QStringLiteral("built without HDF5 (USE_HDF5=OFF)");
    return false;
}

bool H5Reader::read2D(const QString &, const QString &, QVector<double> &,
                      int &, int &, QString *err)
{
    if (err) *err = QStringLiteral("built without HDF5 (USE_HDF5=OFF)");
    return false;
}

bool H5Reader::read2DWindow(const QString &, const QString &, qlonglong,
                            qlonglong, int &, int &, QVector<double> &,
                            QString *err)
{
    if (err) *err = QStringLiteral("built without HDF5 (USE_HDF5=OFF)");
    return false;
}

bool H5Reader::read1DWindow(const QString &, const QString &, qlonglong,
                            int &, QVector<double> &, QString *err)
{
    if (err) *err = QStringLiteral("built without HDF5 (USE_HDF5=OFF)");
    return false;
}

bool H5Reader::readFrame(const QString &, const QString &, int,
                         QVector<double> &, int &, int &, QString *err)
{
    if (err) *err = QStringLiteral("built without HDF5 (USE_HDF5=OFF)");
    return false;
}

bool H5Reader::readOuter(const QString &, const QString &, int, std::vector<float> &,
                         QVector<qlonglong> &, QString *err)
{
    if (err) *err = QStringLiteral("built without HDF5 (USE_HDF5=OFF)");
    return false;
}
bool H5Reader::readStringAttribute(const QString &, const QString &, const QString &, QString *)
{
    return false;
}

bool H5Reader::readAll(const QString &, const QString &, QVector<double> &,
                       QVector<qlonglong> &, QString *err)
{
    if (err) *err = QStringLiteral("built without HDF5 (USE_HDF5=OFF)");
    return false;
}

bool H5Reader::readOfdMidSlice(const QString &, QVector<double> &,
                               int &, int &, QString *, QString *err)
{
    if (err) *err = QStringLiteral("built without HDF5 (USE_HDF5=OFF)");
    return false;
}

bool H5Reader::readOfdSeriesTimes(const QString &, const QString &,
                                  QVector<double> &, QString *err)
{
    if (err) *err = QStringLiteral("built without HDF5 (USE_HDF5=OFF)");
    return false;
}

bool H5Reader::ofdSeriesInfo(const QString &, const QString &,
                             H5OfdSeriesInfo &, QString *err)
{
    if (err) *err = QStringLiteral("built without HDF5 (USE_HDF5=OFF)");
    return false;
}

bool H5Reader::readOfdSeriesFrame(const QString &, const QString &, int,
                                  int, int, QVector<double> &, int &, int &,
                                  QString *, QString *err, int, int)
{
    if (err) *err = QStringLiteral("built without HDF5 (USE_HDF5=OFF)");
    return false;
}

bool H5Reader::ofdFramePlaneRange(const QString &, const QString &, int, int,
                                  int, QVector<double>[3], QVector<double>[3],
                                  QString *err)
{
    if (err) *err = QStringLiteral("built without HDF5 (USE_HDF5=OFF)");
    return false;
}

bool H5Reader::readOfdNodeSeries(const QString &, const QString &,
                                 const int[3], QVector<double>[3],
                                 QString *err)
{
    if (err) *err = QStringLiteral("built without HDF5 (USE_HDF5=OFF)");
    return false;
}

bool H5Reader::ofdGridCoords(const QString &, QVector<double> &xs,
                             QVector<double> &ys, QVector<double> &zs,
                             QString *err)
{
    xs.clear();
    ys.clear();
    zs.clear();
    if (err) *err = QStringLiteral("built without HDF5 (USE_HDF5=OFF)");
    return false;
}

#endif
