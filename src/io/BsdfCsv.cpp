// BsdfCsv.cpp
#include "BsdfCsv.h"

#include "../I18n.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

#include <algorithm>
#include <limits>

namespace ofd {

namespace {

struct Strings {
    Strings()
    {
        I18n::reg("bsdfcsv_open", "ファイルを開けません", "The file cannot be opened");
        I18n::reg("bsdfcsv_line", "%1 行目を読めません (θi, θs, φs, BSDF の 4 列が要ります)",
                  "Line %1 cannot be read (four columns are needed: θi, θs, φs, BSDF)");
        I18n::reg("bsdfcsv_big", "角度の組が多すぎます", "Too many angle combinations");
        I18n::reg("bsdfcsv_grid",
                  "θi = %1°、θs = %2°、φs = %3° の値が無いか、2 つあります",
                  "The value at θi = %1°, θs = %2°, φs = %3° is missing or duplicated");
        I18n::reg("bsdfcsv_angles",
                  "角度の範囲が足りません (θi と θs は 0〜90°、φs は 0〜180° か 0〜360° を"
                  "端まで。φs を 1 点にできるのは θi = 0° だけの表のとき。BSDF は 0 以上)",
                  "The angles do not cover the needed range (θi and θs within 0..90 deg, φs all "
                  "the way over 0..180 or 0..360 deg; a single φs only for a table with "
                  "θi = 0 alone; BSDF must be ≥ 0)");
    }
};
const Strings s_strings;

} // namespace

illum::MeasuredBsdfPtr BsdfCsv::read(const QString &path, QString *err)
{
    const auto fail = [&](const QString &m) { if (err) *err = m; return illum::MeasuredBsdfPtr(); };
    if (err) err->clear();
    QFile f(path);
    if (path.isEmpty() || !f.open(QIODevice::ReadOnly)) return fail(I18n::tr("bsdfcsv_open"));

    static const QRegularExpression sep(QStringLiteral("[,;\\s]+"));
    std::vector<double> cells;              // 4 個ずつ
    std::vector<double> axis[3];
    int line = 0;
    while (!f.atEnd()) {
        ++line;
        QString s = QString::fromUtf8(f.readLine(65536)).trimmed();
        if (s.startsWith(QChar(0xFEFF))) s.remove(0, 1);
        if (s.isEmpty() || s.startsWith(QLatin1Char('#'))) continue;
        const QStringList c = s.split(sep, Qt::SkipEmptyParts);
        double v[4];
        bool ok = c.size() >= 4;
        for (int i = 0; ok && i < 4; ++i) v[i] = c[i].toDouble(&ok);
        if (!ok) {
            if (cells.empty() && !c.isEmpty()) {
                bool number = false;
                c[0].toDouble(&number);
                if (!number) continue;      // 見出し
            }
            return fail(I18n::tr("bsdfcsv_line").arg(line));
        }
        cells.insert(cells.end(), v, v + 4);
        for (int i = 0; i < 3; ++i) axis[i].push_back(v[i]);
    }
    size_t n = 1;
    for (std::vector<double> &a : axis) {
        std::sort(a.begin(), a.end());
        a.erase(std::unique(a.begin(), a.end()), a.end());
        n *= a.size();
        if (n > 20000000) return fail(I18n::tr("bsdfcsv_big"));
    }
    const double none = std::numeric_limits<double>::quiet_NaN();
    std::vector<double> values(n, none);
    const auto missing = [&](double a, double b, double c) {
        return fail(I18n::tr("bsdfcsv_grid").arg(a).arg(b).arg(c));
    };
    for (size_t i = 0; i < cells.size(); i += 4) {
        size_t at = 0;
        for (int k = 0; k < 3; ++k)
            at = at * axis[k].size()
               + size_t(std::lower_bound(axis[k].begin(), axis[k].end(), cells[i + k]) - axis[k].begin());
        if (values[at] == values[at]) return missing(cells[i], cells[i + 1], cells[i + 2]);
        values[at] = cells[i + 3];
    }
    for (size_t i = 0; i < values.size(); ++i)
        if (values[i] != values[i]) {
            const size_t np = axis[2].size(), nt = axis[1].size();
            return missing(axis[0][i / np / nt], axis[1][i / np % nt], axis[2][i % np]);
        }
    auto out = std::make_shared<illum::MeasuredBsdf>();
    if (!out->set(axis[0], axis[1], axis[2], values)) return fail(I18n::tr("bsdfcsv_angles"));
    return out;
}

illum::MeasuredBsdfPtr BsdfCsv::cached(const QString &path, QString *err)
{
    thread_local QString lastPath;
    thread_local QDateTime lastTime;
    thread_local qint64 lastSize = -1;
    thread_local illum::MeasuredBsdfPtr last;
    const QFileInfo q(path);
    if (!last || path != lastPath || q.lastModified() != lastTime || q.size() != lastSize) {
        last = read(path, err);
        lastPath = path;
        lastTime = q.lastModified();
        lastSize = q.size();
    } else if (err) {
        err->clear();
    }
    return last;
}

} // namespace ofd
