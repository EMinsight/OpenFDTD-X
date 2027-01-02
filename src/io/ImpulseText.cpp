// ImpulseText.cpp — テキスト形式のインパルス応答
#include "ImpulseText.h"

#include <QFile>

#include <algorithm>
#include <cmath>
#include <vector>

namespace ofd {
namespace irtext {

namespace {
const double kSlowest = 4000.0, kFastest = 1e6;       // 扱う標本化周波数 [Hz]。ms と s を取り違えない幅 (1000 倍未満)
const int kMostColumns = 65;                          // 時刻と 64 チャネル

bool space(char c) { return c == ' ' || c == '\t' || c == ';' || c == '\r'; }

// 1 行を区切る。空白・タブ・; で分かれていればコンマは小数点、そうでなければ (または行末にコンマが付けば) コンマも区切り
std::vector<QByteArray> split(const QByteArray &line)
{
    const auto cut = [&line](bool comma) {
        std::vector<QByteArray> out;
        int from = -1;
        for (int i = 0; i <= line.size(); ++i) {
            const bool gap = i == line.size() || space(line[i]) || (comma && line[i] == ',');
            if (!gap && from < 0) from = i;
            if (gap && from >= 0) { out.push_back(line.mid(from, i - from)); from = -1; }
        }
        return out;
    };
    std::vector<QByteArray> w = cut(false);
    bool point = w.size() > 1;
    for (const QByteArray &s : w) point = point && s.count(',') <= 1 && !s.endsWith(',') && !s.startsWith(',') && !(s.contains(',') && s.contains('.'));
    if (!point) return line.contains(',') ? cut(true) : w;
    for (QByteArray &s : w) s.replace(',', '.');
    return w;
}
} // namespace

Result parse(const QByteArray &text, double rateHz)
{
    Result r;
    const auto fail = [&r](Error e, int line) { r.ir = acoustics::AudioBuffer(); r.error = e; r.line = line; return r; };
    std::vector<std::vector<double>> col;
    std::vector<double> row;
    double interval = 0.0;
    int number = 0, firstLine = 0;
    for (int at = text.startsWith("\xEF\xBB\xBF") ? 3 : 0; at < text.size();) {
        int end = text.indexOf('\n', at);
        if (end < 0) end = text.size();
        const QByteArray line = text.mid(at, end - at).trimmed();
        at = end + 1;
        ++number;
        if (line.isEmpty()) continue;
        const int label = line.indexOf("//");
        if (label >= 0) {
            bool ok = false;
            const double v = line.left(label).trimmed().toDouble(&ok);
            if (ok && line.mid(label).toLower().contains("sample interval")) interval = v;
            continue;
        }
        if (!(line[0] == '-' || line[0] == '+' || line[0] == '.' || (line[0] >= '0' && line[0] <= '9'))) {
            if (line.toLower().contains("data start")) col.clear();
            else if (!col.empty() && line[0] != '%' && line[0] != '*' && line[0] != '#') return fail(Error::Number, number);
            continue;
        }
        const std::vector<QByteArray> w = split(line);
        row.resize(w.size());
        for (std::size_t k = 0; k < w.size(); ++k) {
            bool ok = false;
            row[k] = w[k].toDouble(&ok);
            if (!ok || !std::isfinite(row[k])) return fail(Error::Number, number);
        }
        if (col.empty()) { col.resize(row.size()); firstLine = number; }
        if (row.size() != col.size() || row.size() > std::size_t(kMostColumns)) return fail(Error::Columns, number);
        for (std::size_t k = 0; k < row.size(); ++k) col[k].push_back(row[k]);
    }
    if (col.empty() || col[0].size() < 2) return fail(Error::Empty, 0);
    const std::size_t n = col[0].size();
    double rate = 0.0;
    if (col.size() == 1) {
        rate = interval > 0.0 ? 1.0 / interval : rateHz;
        if (!(rate > 0.0)) return fail(Error::NeedRate, 0);
    } else {
        // 時刻は等間隔。桁を落として書いたものもあるので、間隔の 2 割までのずれは許す
        const std::vector<double> &t = col[0];
        const double step = (t[n - 1] - t[0]) / double(n - 1);
        if (!(step > 0.0)) return fail(Error::Time, firstLine);
        for (std::size_t i = 0; i < n; ++i)
            if (std::fabs(t[i] - t[0] - step * double(i)) > 0.2 * step) return fail(Error::Time, firstLine + int(i));
        rate = 1000.0 / step;
        r.seconds = rate > 1.001 * kFastest;
        if (r.seconds) rate = 1.0 / step;
        r.timed = true;
        col.erase(col.begin());
    }
    if (rate < 0.999 * kSlowest || rate > 1.001 * kFastest) return fail(Error::Rate, 0);
    r.ir.sampleRateHz = std::round(rate);             // WAV は整数しか持てない
    r.ir.channels = std::move(col);
    return r;
}

Result load(const QString &path, double rateHz)
{
    Result r;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) { r.error = Error::Open; return r; }
    if (f.size() > 400 * 1024 * 1024) { r.error = Error::TooLarge; return r; }
    return parse(f.readAll(), rateHz);
}

QByteArray write(const acoustics::AudioBuffer &ir)
{
    QByteArray out = "% Impulse response, " + QByteArray::number(ir.sampleRateHz, 'g', 12) + " Hz: time [ms], amplitude\n";
    out.reserve(out.size() + int(std::min<std::size_t>(ir.sampleCount() * (14 + 16 * ir.channelCount()), 1000000000)));
    for (std::size_t i = 0; i < ir.sampleCount(); ++i) {
        out += QByteArray::number(1000.0 * double(i) / ir.sampleRateHz, 'g', 12);
        for (const std::vector<double> &c : ir.channels) { out += ' '; out += QByteArray::number(c[i], 'g', 9); }   // float32 が元に戻る桁数
        out += '\n';
    }
    return out;
}

} // namespace irtext
} // namespace ofd
