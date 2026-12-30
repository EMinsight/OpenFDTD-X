// RayFileIO.cpp
#include "RayFileIO.h"

#include "../I18n.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ofd {

namespace {

struct Strings {
    Strings()
    {
        I18n::reg("rayf_open", "ファイルを開けません", "The file cannot be opened");
        I18n::reg("rayf_format",
                  "対応していない形式です (Zemax のバイナリ .DAT / .SDF か、テキストの光源"
                  "ファイルを読めます。IES TM-25、ASAP、LightTools の形式は読めません)",
                  "Unsupported format (binary .DAT / .SDF and text source files of Zemax "
                  "can be read; IES TM-25, ASAP and LightTools files cannot)");
        I18n::reg("rayf_short", "ファイルが途中で切れています", "The file is truncated");
        I18n::reg("rayf_empty", "使える光線がありません", "The file has no usable ray");
        I18n::reg("rayf_line", "%1 行目を読めません", "Line %1 cannot be read");
    }
};
const Strings s_strings;

// 単位番号 0..4 = m, inch, cm, feet, mm
double unitToMm(long long code)
{
    static const double k[5] = { 1000.0, 25.4, 10.0, 304.8, 1.0 };
    return code >= 0 && code < 5 ? k[code] : 0.0;
}

// 使えない光線 (強度が正でない、向きが無い、非数) は捨てる
void add(illum::RaySet &set, const float *v, bool spectral, double mm, double *sum)
{
    for (int i = 0; i < 7 + (spectral ? 1 : 0); ++i)
        if (!std::isfinite(v[i])) return;
    const double len = std::sqrt(double(v[3]) * v[3] + double(v[4]) * v[4] + double(v[5]) * v[5]);
    if (!(v[6] > 0.0f) || !(len > 0.0)) return;
    illum::SourceRay r;
    r.x = float(v[0] * mm); r.y = float(v[1] * mm); r.z = float(v[2] * mm);
    r.l = float(v[3] / len); r.m = float(v[4] / len); r.n = float(v[5] / len);
    r.weight = v[6];
    r.lambda_nm = spectral ? v[7] * 1000.0f : 0.0f;
    set.rays.push_back(r);
    *sum += v[6];
}

} // namespace

illum::RaySetPtr RayFileIO::read(const QString &path, RayFileInfo *info, QString *err,
                                 long long maxRays)
{
    const auto fail = [&](const QString &m) { if (err) *err = m; return illum::RaySetPtr(); };
    if (err) err->clear();
    RayFileInfo fi;
    QFile f(path);
    if (path.isEmpty() || !f.open(QIODevice::ReadOnly)) return fail(I18n::tr("rayf_open"));

    auto set = std::make_shared<illum::RaySet>();
    double sum = 0.0;
    long long seen = 0;
    maxRays = std::max(1LL, maxRays);
    const auto strideFor = [&](long long n) { return (n + maxRays - 1) / maxRays; };

    const QByteArray head = f.read(208);
    const auto u32 = [&](int off) { return qFromLittleEndian<quint32>(head.constData() + off); };
    const quint32 id = head.size() >= 4 ? u32(0) : 0;
    if (id == 1010u || id == 8675309u) {
        if (head.size() < 208) return fail(I18n::tr("rayf_short"));
        const long long n = u32(4);
        const double mm = unitToMm(u32(136));
        const quint32 format = u32(192);
        if (!(mm > 0.0) || (format != 0 && format != 2)) return fail(I18n::tr("rayf_format"));
        fi.spectral = format == 2;
        fi.lumens = format == 0 && u32(196) == 1;
        fi.description = QString::fromLatin1(head.constData() + 8,
                                             int(qstrnlen(head.constData() + 8, 100))).trimmed();
        const int cols = fi.spectral ? 8 : 7, rec = 4 * cols;
        if (f.size() < 208 + n * rec) return fail(I18n::tr("rayf_short"));
        const long long stride = strideFor(n);
        const long long chunk = 65536;
        for (long long i = 0; i < n; i += chunk) {
            const long long m = std::min(chunk, n - i);
            const QByteArray b = f.read(m * rec);
            if (b.size() != m * rec) return fail(I18n::tr("rayf_short"));
            for (long long j = (stride - i % stride) % stride; j < m; j += stride, ++seen) {
                float v[8];
                for (int c = 0; c < cols; ++c)
                    v[c] = qFromLittleEndian<float>(b.constData() + j * rec + 4 * c);
                add(*set, v, fi.spectral, mm, &sum);
            }
        }
        fi.raysInFile = n;
    } else {
        f.seek(0);
        const auto split = [](const QByteArray &l) { return l.simplified().split(' '); };
        const QList<QByteArray> h = split(f.readLine(4096));
        bool okN = false, okU = false;
        const long long n = h.size() >= 2 ? h[0].toLongLong(&okN) : 0;
        const double mm = okN ? unitToMm(h[1].toLongLong(&okU)) : 0.0;
        if (!okN || !okU || n <= 0 || !(mm > 0.0)) return fail(I18n::tr("rayf_format"));
        const long long stride = strideFor(n);
        int cols = 0;
        long long line = 1, i = 0;
        while (i < n && !f.atEnd()) {
            const QByteArray raw = f.readLine(4096);
            ++line;
            if (raw.trimmed().isEmpty()) continue;
            if (i++ % stride) continue;
            const QList<QByteArray> t = split(raw);
            if (cols == 0) cols = t.size() >= 8 ? 8 : 7;
            bool ok = t.size() >= cols;
            float v[8];
            for (int c = 0; ok && c < cols; ++c) v[c] = t[c].toFloat(&ok);
            if (!ok) return fail(I18n::tr("rayf_line").arg(line));
            ++seen;
            add(*set, v, cols == 8, mm, &sum);
        }
        if (i < n) return fail(I18n::tr("rayf_short"));
        fi.raysInFile = n;
        fi.spectral = cols == 8;
    }
    set->spectral = fi.spectral;
    if (!set->finish()) return fail(I18n::tr("rayf_empty"));
    fi.totalFlux = sum * double(fi.raysInFile) / double(seen);
    if (info) *info = fi;
    return set;
}

illum::RaySetPtr RayFileIO::cached(const QString &path, RayFileInfo *info, QString *err)
{
    thread_local QString lastPath;
    thread_local QDateTime lastTime;
    thread_local qint64 lastSize = -1;
    thread_local illum::RaySetPtr lastSet;
    thread_local RayFileInfo lastInfo;
    const QFileInfo q(path);
    if (!lastSet || path != lastPath || q.lastModified() != lastTime || q.size() != lastSize) {
        lastSet = read(path, &lastInfo, err);
        lastPath = path;
        lastTime = q.lastModified();
        lastSize = q.size();
    } else if (err) {
        err->clear();
    }
    if (info && lastSet) *info = lastInfo;
    return lastSet;
}

} // namespace ofd
