// ArrReader.cpp
#include "ArrReader.h"

#include <QFile>
#include <QFileInfo>
#include <cmath>

using namespace ofd;

namespace {

void setErr(QString *err, const QString &m) { if (err) *err = m; }

// 行ではなくトークン単位で読む。ヘッダの配列は 1 行に収まるとは限らず
// (全球格子のように長い場合は折り返す)、到達行は必ず 8 個 — どちらも
// 「次の N トークン」で扱うのが安全。
class TokenStream {
public:
    explicit TokenStream(QFile *f) : m_f(f) {}

    bool next(QString *tok)
    {
        while (m_pos >= m_line.size()) {
            if (m_f->atEnd()) return false;
            m_line = QString::fromLatin1(m_f->readLine()).trimmed();
            m_pos = 0;
            if (m_line.isEmpty()) { m_pos = 1; continue; }   // 空行を飛ばす
        }
        // 空白区切りで 1 つ切り出す
        while (m_pos < m_line.size() && m_line[m_pos].isSpace()) ++m_pos;
        if (m_pos >= m_line.size()) { m_pos = m_line.size() + 1; return next(tok); }
        const int start = m_pos;
        while (m_pos < m_line.size() && !m_line[m_pos].isSpace()) ++m_pos;
        *tok = m_line.mid(start, m_pos - start);
        return true;
    }

    bool nextDouble(double *v)
    {
        QString t;
        if (!next(&t)) return false;
        bool ok = false;
        *v = t.toDouble(&ok);
        return ok;
    }

    bool nextInt(int *v)
    {
        double d = 0;
        if (!nextDouble(&d)) return false;
        *v = int(d);
        return true;
    }

    // N 個の実数を読む (行をまたいでよい)
    bool nextArray(int n, QVector<double> *out)
    {
        out->clear();
        out->reserve(n);
        for (int i = 0; i < n; ++i) {
            double v = 0;
            if (!nextDouble(&v)) return false;
            out->push_back(v);
        }
        return true;
    }

private:
    QFile  *m_f;
    QString m_line;
    int     m_pos = 0;
};

// ヘッダを読み進める (ストリームは音源ブロックの先頭で止まる)
bool readHeaderInto(TokenStream &ts, ArrHeader &out, QString *err)
{
    QString dim;
    if (!ts.next(&dim)) { setErr(err, QStringLiteral("empty .arr")); return false; }
    // "'2D'" / "2D" のどちらもありうる (LDOFile は引用符を付ける)
    dim.remove(QLatin1Char('\''));
    if (dim.compare(QLatin1String("2D"), Qt::CaseInsensitive) != 0) {
        setErr(err, QStringLiteral("only 2-D arrival files are supported "
                                   "(this one is %1)").arg(dim));
        return false;
    }
    int n = 0;
    if (!ts.nextDouble(&out.freqHz)) { setErr(err, QStringLiteral("no frequency")); return false; }
    if (!ts.nextInt(&n) || n <= 0 || !ts.nextArray(n, &out.sz)) {
        setErr(err, QStringLiteral("bad source-depth block")); return false;
    }
    if (!ts.nextInt(&n) || n <= 0 || !ts.nextArray(n, &out.rz)) {
        setErr(err, QStringLiteral("bad receiver-depth block")); return false;
    }
    if (!ts.nextInt(&n) || n <= 0 || !ts.nextArray(n, &out.rr)) {
        setErr(err, QStringLiteral("bad receiver-range block")); return false;
    }
    return true;
}

} // namespace

bool ArrReader::readHeader(const QString &path, ArrHeader &out, QString *err)
{
    out = ArrHeader();
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        setErr(err, QStringLiteral("cannot open %1").arg(path));
        return false;
    }
    TokenStream ts(&f);
    return readHeaderInto(ts, out, err);
}

bool ArrReader::readArrivals(const QString &path, int iz, int ir,
                             ArrHeader &header, QVector<ArrArrival> &out,
                             QString *err)
{
    out.clear();
    header = ArrHeader();
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        setErr(err, QStringLiteral("cannot open %1").arg(path));
        return false;
    }
    TokenStream ts(&f);
    if (!readHeaderInto(ts, header, err)) return false;

    const int nrz = int(header.rz.size()), nrr = int(header.rr.size());
    if (iz < 0 || iz >= nrz || ir < 0 || ir >= nrr) {
        setErr(err, QStringLiteral("receiver (%1, %2) is outside the grid "
                                   "(%3 depths x %4 ranges)")
                        .arg(iz).arg(ir).arg(nrz).arg(nrr));
        return false;
    }

    // 音源 #0 のブロックだけを見る (GUI は単一音源しか書き出さない)
    int maxn = 0;
    if (!ts.nextInt(&maxn)) {
        setErr(err, QStringLiteral("%1: no source block")
                        .arg(QFileInfo(path).fileName()));
        return false;
    }
    // 受波器は 深度 iz → 距離 ir の順に並ぶ。目的の 1 点まで読み飛ばす。
    const qint64 target = qint64(iz) * nrr + ir;
    for (qint64 k = 0; k <= target; ++k) {
        int narr = 0;
        if (!ts.nextInt(&narr)) {
            setErr(err, QStringLiteral("%1: truncated at receiver %2")
                            .arg(QFileInfo(path).fileName()).arg(k));
            return false;
        }
        for (int a = 0; a < narr; ++a) {
            ArrArrival arr;
            double v[8] = {};
            for (int c = 0; c < 8; ++c) {
                if (!ts.nextDouble(&v[c])) {
                    setErr(err, QStringLiteral("%1: truncated arrival %2 "
                                               "at receiver %3")
                                    .arg(QFileInfo(path).fileName())
                                    .arg(a).arg(k));
                    return false;
                }
            }
            if (k != target) continue;   // 目的の受波器だけ保持する
            arr.amp = v[0];
            arr.phaseDeg = v[1];
            arr.delayS = v[2];
            arr.delayImagS = v[3];
            arr.srcAngleDeg = v[4];
            arr.rcvAngleDeg = v[5];
            arr.nTop = int(v[6]);
            arr.nBot = int(v[7]);
            out.push_back(arr);
        }
    }
    return true;
}

acoustics::ChannelRun ArrReader::channelRun(const ArrHeader &header, const QVector<ArrArrival> &arrivals)
{
    acoustics::ChannelRun run;
    run.freq_Hz = header.freqHz;
    run.paths.reserve(std::size_t(arrivals.size()));
    for (const ArrArrival &a : arrivals) {
        acoustics::ChannelPath p;
        p.amplitude = a.amp;
        p.phase_rad = a.phaseDeg * 3.14159265358979323846 / 180.0;
        p.delay_s = a.delayS;
        p.loss_np = 2.0 * 3.14159265358979323846 * header.freqHz * std::fabs(a.delayImagS);
        p.launch_deg = a.srcAngleDeg;
        p.arrival_deg = a.rcvAngleDeg;
        p.surface = a.nTop;
        p.bottom = a.nBot;
        run.paths.push_back(p);
    }
    return run;
}
