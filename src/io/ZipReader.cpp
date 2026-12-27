// ZipReader.cpp
#include "ZipReader.h"

#include <algorithm>
#include <array>

namespace ofd {
namespace {

// 展開後の 1 ファイルの上限。大きさを偽った ZIP でメモリを使い切らないため
const quint64 kMaxEntry = quint64(1) << 30;

quint64 le(const QByteArray &d, quint64 pos, int n)
{
    quint64 v = 0;
    for (int i = n - 1; i >= 0; --i) v = (v << 8) | quint8(d[qsizetype(pos + quint64(i))]);
    return v;
}

struct Bits {
    const QByteArray &d;
    qsizetype pos = 0;
    quint32   buf = 0;
    int       n = 0;
    bool      ok = true;

    explicit Bits(const QByteArray &data) : d(data) {}
    int get(int count)
    {
        while (n < count) {
            if (pos >= d.size()) { ok = false; return 0; }
            buf |= quint32(quint8(d[pos++])) << n;
            n += 8;
        }
        const int v = int(buf & ((1u << count) - 1u));
        buf >>= count;
        n -= count;
        return v;
    }
};

// 正準ハフマン符号 (符号長ごとの個数と、符号の順に並べた記号)
struct Huffman {
    std::array<int, 16>  count{};
    std::array<int, 288> symbol{};

    // 符号長の組が過剰なら false。不完全な組は、符号が 1 個だけのときに限り許す
    bool build(const int *len, int n)
    {
        count.fill(0);
        for (int i = 0; i < n; ++i) ++count[size_t(len[i])];
        const int used = n - count[0];
        int left = 1;
        for (int l = 1; l < 16; ++l) {
            left = (left << 1) - count[size_t(l)];
            if (left < 0) return false;
        }
        if (left > 0 && used > 1) return false;
        std::array<int, 16> at{};
        for (int l = 1; l < 15; ++l) at[size_t(l + 1)] = at[size_t(l)] + count[size_t(l)];
        for (int i = 0; i < n; ++i)
            if (len[i]) symbol[size_t(at[size_t(len[i])]++)] = i;
        count[0] = 0;
        return true;
    }
    int decode(Bits &b) const
    {
        int code = 0, first = 0, index = 0;
        for (int l = 1; l < 16; ++l) {
            code |= b.get(1);
            if (!b.ok) return -1;
            const int c = count[size_t(l)];
            if (code - first < c) return symbol[size_t(index + code - first)];
            index += c;
            first = (first + c) << 1;
            code <<= 1;
        }
        return -1;
    }
};

} // namespace

bool inflateRaw(const QByteArray &in, qint64 expected, QByteArray *out)
{
    static const int kLenBase[29] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,
                                      59,67,83,99,115,131,163,195,227,258 };
    static const int kLenBits[29] = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,
                                      5,5,5,5,0 };
    static const int kDistBase[30] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,
                                       513,769,1025,1537,2049,3073,4097,6145,8193,12289,
                                       16385,24577 };
    static const int kDistBits[30] = { 0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,
                                       11,11,12,12,13,13 };
    static const int kOrder[19] = { 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15 };

    if (expected < 0 || quint64(expected) > kMaxEntry) return false;
    out->clear();
    // 先に全部は確保しない (宣言された大きさは信用できない)
    out->reserve(qsizetype(std::min<qint64>(expected, qint64(in.size()) * 8 + 64)));
    Bits b(in);
    for (bool last = false; !last; ) {
        last = b.get(1) != 0;
        const int type = b.get(2);
        if (!b.ok || type == 3) return false;
        if (type == 0) {
            b.buf = 0;                              // 次のバイト境界から
            b.n = 0;
            if (b.pos + 4 > in.size()) return false;
            const int len = int(le(in, quint64(b.pos), 2));
            if (len != (int(le(in, quint64(b.pos) + 2, 2)) ^ 0xffff)) return false;
            b.pos += 4;
            if (b.pos + len > in.size() || out->size() + len > expected) return false;
            out->append(in.constData() + b.pos, len);
            b.pos += len;
            continue;
        }
        int len[320] = {};
        int nlen = 288, ndist = 30;
        if (type == 1) {
            for (int i = 0; i < 288; ++i) len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            for (int i = 0; i < 30; ++i) len[288 + i] = 5;
        } else {
            nlen = b.get(5) + 257;
            ndist = b.get(5) + 1;
            const int ncode = b.get(4) + 4;
            if (!b.ok || nlen > 286 || ndist > 30) return false;
            int cl[19] = {};
            for (int i = 0; i < ncode; ++i) cl[kOrder[i]] = b.get(3);
            Huffman h;
            if (!b.ok || !h.build(cl, 19)) return false;
            for (int i = 0; i < nlen + ndist; ) {
                const int s = h.decode(b);
                if (s < 0) return false;
                if (s < 16) { len[i++] = s; continue; }
                if (s == 16 && i == 0) return false;
                const int prev = s == 16 ? len[i - 1] : 0;
                int rep = s == 16 ? 3 + b.get(2) : s == 17 ? 3 + b.get(3) : 11 + b.get(7);
                if (!b.ok || i + rep > nlen + ndist) return false;
                while (rep--) len[i++] = prev;
            }
            if (len[256] == 0) return false;        // 終わりの記号が無い
        }
        Huffman lit, dist;
        if (!lit.build(len, nlen)) return false;
        // 固定符号の距離は 30 個しか使わず「不完全」なので、残り 2 個を足して作る
        if (type == 1) { len[288 + 30] = len[288 + 31] = 5; ndist = 32; }
        if (!dist.build(len + nlen, ndist)) return false;
        for (;;) {
            const int s = lit.decode(b);
            if (s < 0) return false;
            if (s == 256) break;
            if (s < 256) {
                if (out->size() >= expected) return false;
                out->append(char(s));
                continue;
            }
            if (s > 285) return false;
            const int n = kLenBase[s - 257] + b.get(kLenBits[s - 257]);
            const int ds = dist.decode(b);
            if (ds < 0 || ds > 29) return false;
            const int back = kDistBase[ds] + b.get(kDistBits[ds]);
            if (!b.ok || back > out->size() || out->size() + n > expected) return false;
            const qsizetype from = out->size() - back;
            // 元と先が重なる (back < n) のが普通なので 1 バイトずつ写す
            for (int i = 0; i < n; ++i) out->append(out->at(from + i));
        }
    }
    return out->size() == expected;
}

quint32 crc32Of(const QByteArray &data)
{
    static const std::array<quint32, 256> table = [] {
        std::array<quint32, 256> t{};
        for (quint32 i = 0; i < 256; ++i) {
            quint32 c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1u) ? 0xedb88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    quint32 c = 0xffffffffu;
    for (const char ch : data) c = table[(c ^ quint8(ch)) & 0xffu] ^ (c >> 8);
    return c ^ 0xffffffffu;
}

bool ZipReader::open(const QByteArray &data, QString *err)
{
    const auto fail = [&](const char *why) {
        if (err) *err = QStringLiteral("ZIP: ") + QLatin1String(why);
        return false;
    };
    m_data = data;
    m_entries.clear();
    const quint64 size = quint64(data.size());
    if (size < 22) return fail("the file is too small");

    // 終端レコードは末尾から探す (後ろに最大 65535 バイトの注釈が付き得る)
    qint64 end = -1;
    for (qint64 p = qint64(size) - 22; p >= 0 && p >= qint64(size) - 22 - 65535; --p)
        if (le(data, quint64(p), 4) == 0x06054b50u
            && quint64(p) + 22 + le(data, quint64(p) + 20, 2) == size) { end = p; break; }
    if (end < 0) return fail("no end-of-directory record (not a ZIP file, or truncated)");
    quint64 count = le(data, quint64(end) + 10, 2);
    quint64 dirSize = le(data, quint64(end) + 12, 4);
    quint64 pos = le(data, quint64(end) + 16, 4);
    if (count == 0xffffu || dirSize == 0xffffffffu || pos == 0xffffffffu) {
        if (end < 20 || le(data, quint64(end) - 20, 4) != 0x07064b50u)
            return fail("no ZIP64 locator");
        const quint64 e64 = le(data, quint64(end) - 12, 8);
        if (e64 > size || size - e64 < 56 || le(data, e64, 4) != 0x06064b50u)
            return fail("broken ZIP64 record");
        count = le(data, e64 + 32, 8);
        dirSize = le(data, e64 + 40, 8);
        pos = le(data, e64 + 48, 8);
    }
    if (pos > size || dirSize > size - pos) return fail("the directory is outside the file");
    const quint64 dirEnd = pos + dirSize;
    for (quint64 i = 0; i < count; ++i) {
        if (dirEnd - pos < 46 || le(data, pos, 4) != 0x02014b50u)
            return fail("broken directory");
        Entry e;
        e.flags = quint16(le(data, pos + 8, 2));
        e.method = quint16(le(data, pos + 10, 2));
        e.crc = quint32(le(data, pos + 16, 4));
        e.packed = le(data, pos + 20, 4);
        e.size = le(data, pos + 24, 4);
        e.offset = le(data, pos + 42, 4);
        const quint64 nName = le(data, pos + 28, 2), nExtra = le(data, pos + 30, 2);
        const quint64 total = 46 + nName + nExtra + le(data, pos + 32, 2);
        if (total > dirEnd - pos) return fail("broken directory");
        e.name = QString::fromUtf8(data.constData() + pos + 46, qsizetype(nName));
        // ZIP64: 32 ビットに収まらない欄だけが、この順で追加欄に入る
        quint64 x = pos + 46 + nName;
        const quint64 xEnd = x + nExtra;
        while (xEnd - x >= 4) {
            const quint64 id = le(data, x, 2), n = le(data, x + 2, 2);
            x += 4;
            if (n > xEnd - x) break;
            if (id == 1) {
                quint64 q = x;
                for (quint64 *f : { &e.size, &e.packed, &e.offset })
                    if (*f == 0xffffffffu && x + n - q >= 8) { *f = le(data, q, 8); q += 8; }
            }
            x += n;
        }
        m_entries.push_back(e);
        pos += total;
    }
    return true;
}

QStringList ZipReader::names() const
{
    QStringList l;
    for (const Entry &e : m_entries) l << e.name;
    return l;
}

int ZipReader::find(const QString &name) const
{
    for (int i = 0; i < m_entries.size(); ++i)
        if (!m_entries[i].name.compare(name, Qt::CaseInsensitive)) return i;
    return -1;
}

bool ZipReader::read(const QString &name, QByteArray *out, QString *err) const
{
    const auto fail = [&](const char *why) {
        if (err) *err = QStringLiteral("ZIP: %1: %2").arg(name, QLatin1String(why));
        return false;
    };
    const int i = find(name);
    if (i < 0) return fail("not in the archive");
    const Entry &e = m_entries[i];
    const quint64 size = quint64(m_data.size());
    if (e.flags & 1) return fail("encrypted");
    if (e.method != 0 && e.method != 8) return fail("unsupported compression method");
    if (e.size > kMaxEntry) return fail("too large");
    if (e.offset > size || size - e.offset < 30 || le(m_data, e.offset, 4) != 0x04034b50u)
        return fail("broken entry");
    const quint64 body = e.offset + 30 + le(m_data, e.offset + 26, 2) + le(m_data, e.offset + 28, 2);
    if (body > size || e.packed > size - body) return fail("truncated");
    const QByteArray raw = m_data.mid(qsizetype(body), qsizetype(e.packed));
    if (e.method == 0) {
        if (e.packed != e.size) return fail("broken entry");
        *out = raw;
    } else if (!inflateRaw(raw, qint64(e.size), out)) {
        return fail("broken deflate data");
    }
    if (crc32Of(*out) != e.crc) return fail("checksum mismatch");
    return true;
}

} // namespace ofd
