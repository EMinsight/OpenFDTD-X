// TransferPathPanel.cpp — 伝達経路解析 (TPA)。
#include "TransferPathPanel.h"
#include "TabHelpers.h"
#include "../I18n.h"
#include "../acoustics/core/TransferPath.h"
#include "../widgets/MiniPlot.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QRegularExpression>
#include <QStringDecoder>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>

using namespace ofd;
namespace tpa = ofd::acoustics::tpa;

namespace {
const bool s_i18n = [] {
    using ofd::I18n;
    I18n::reg("tpp_hint",
              "経路 (エンジンマウント、サスペンションの取付点など) ごとに、耳までの伝達関数と、運転中に入る力を CSV で読み込みます。"
              "耳の音圧を経路ごとに分け、どこを断つと下がるかを出します。",
              "Reads, for each path (engine mounts, suspension points, ...), the transfer function to the ear and the operating force "
              "from a CSV. The pressure at the ear is split by path to show which one to cut.");
    I18n::reg("tpp_open", "CSV を読み込む…", "Open CSV…");
    I18n::reg("tpp_example", "見本の CSV を書き出す…", "Save an example CSV…");
    I18n::reg("tpp_format",
              "1 行の列: 経路の名前, 周波数 [Hz], 伝達関数 [Pa/N], その位相 [°], 力 [N] (実効値), その位相 [°]。"
              "どの経路にも同じ周波数の行が要ります。",
              "Columns: path name, frequency [Hz], transfer function [Pa/N], its phase [°], force [N] (rms), its phase [°]. Every path "
              "needs the same frequencies.");
    I18n::reg("tpp_line", "表に出す周波数", "Frequency in the table");
    I18n::reg("tpp_all", "すべての周波数の合計", "Sum over all frequencies");
    I18n::reg("tpp_a", "A 特性の重みを付ける", "Apply A-weighting");
    I18n::reg("tpp_path", "経路", "Path");
    I18n::reg("tpp_level", "その経路だけの音圧", "Level of the path alone");
    I18n::reg("tpp_share", "寄与の割合 [%]", "Share [%]");
    I18n::reg("tpp_cut", "断ったときの変化 [dB]", "Change when cut [dB]");
    I18n::reg("tpp_total", "合成", "Total");
    I18n::reg("tpp_x", "周波数 [Hz]", "Frequency [Hz]");
    I18n::reg("tpp_y", "音圧 [dB]", "Level [dB]");
    I18n::reg("tpp_none", "まだ読み込んでいません。", "Nothing has been loaded.");
    I18n::reg("tpp_sum", "耳の音圧は %1 %2 です。断っていちばん下がるのは「%3」で、%4 dB 下がります。",
              "The level at the ear is %1 %2. Cutting “%3” lowers it most, by %4 dB.");
    I18n::reg("tpp_sum_only", "耳の音圧は %1 %2 で、「%3」だけで決まっています。", "The level at the ear is %1 %2, and comes from “%3” alone.");
    I18n::reg("tpp_sum_none", "耳の音圧は %1 %2 です。どの経路も、1 つだけ断っても下がりません。",
              "The level at the ear is %1 %2. Cutting any single path does not lower it.");
    I18n::reg("tpp_louder", "「%1」は、断つと逆に大きくなります (ほかの経路と打ち消し合っています)。",
              "Cutting “%1” makes it louder (it cancels other paths).");
    I18n::reg("tpp_e_cols", "%1 行目: 列が 6 つ要ります。", "Line %1: six columns are needed.");
    I18n::reg("tpp_e_num", "%1 行目: 数として読めないか、範囲の外の値があります。", "Line %1: a value is not a number or is out of range.");
    I18n::reg("tpp_e_dup", "%1 行目: 「%2」の %3 Hz が 2 回あります。", "Line %1: %3 Hz of “%2” appears twice.");
    I18n::reg("tpp_e_miss", "「%1」に %2 Hz の行がありません。どの経路にも同じ周波数が要ります。",
              "“%1” has no line for %2 Hz. Every path needs the same frequencies.");
    I18n::reg("tpp_e_empty", "データの行がありません。", "There are no data lines.");
    I18n::reg("tpp_e_file", "ファイルを読めません。", "The file cannot be read.");
    I18n::reg("tpp_file", "CSV (*.csv *.txt)", "CSV (*.csv *.txt)");
    I18n::reg("tpp_note",
              "▸ 音圧は 20 µPa を 0 dB とし、CSV に書いた伝達関数と力の単位が正しいときにだけ正しい値です。\n"
              "▸ 寄与の割合は、耳の音圧と同じ位相の成分の割合で、全経路の和が 100 % です。負の経路は音を打ち消しています。\n"
              "▸ 経路を断ったときの変化は、ほかの経路の力が変わらないとみなした値です。実際には、マウントを替えると力の配分も変わります。"
              "CSV に無い経路 (空気を伝わる音など) は含まれません。",
              "▸ Levels are re 20 µPa and are right only if the transfer functions and forces in the CSV have the stated units.\n"
              "▸ The share is the part in phase with the pressure at the ear; all paths add up to 100 %. A negative path cancels sound.\n"
              "▸ The change when a path is cut assumes that the other forces stay the same. In reality, replacing a mount also "
              "redistributes the forces. Paths that are not in the CSV (such as airborne sound) are not included.");
    return true;
}();

double dB(double pa2) { return 10.0 * std::log10(pa2 / 4e-10); }
QString number(double v, int digits = 1) { return std::isfinite(v) ? QString::number(v, 'f', digits) : QStringLiteral("—"); }
} // namespace

TransferPathPanel::TransferPathPanel(QWidget *parent) : QWidget(parent)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    const auto text = [this, v](const QString &t) {
        auto *l = new QLabel(t, this);
        l->setWordWrap(true);
        v->addWidget(l);
        return l;
    };
    text(I18n::tr("tpp_hint"));
    auto *row = new QHBoxLayout;
    auto *openBtn = new QPushButton(I18n::tr("tpp_open"), this), *exampleBtn = new QPushButton(I18n::tr("tpp_example"), this);
    row->addWidget(openBtn);
    row->addWidget(exampleBtn);
    row->addStretch(1);
    v->addLayout(row);
    text(I18n::tr("tpp_format"));
    row = new QHBoxLayout;
    row->addWidget(new QLabel(I18n::tr("tpp_line"), this));
    m_line = new QComboBox(this);
    m_line->setObjectName("tpp_line");
    row->addWidget(m_line);
    m_aWeight = new QCheckBox(I18n::tr("tpp_a"), this);
    m_aWeight->setObjectName("tpp_a");
    row->addWidget(m_aWeight);
    row->addStretch(1);
    v->addLayout(row);
    m_summary = text(I18n::tr("tpp_none"));
    m_summary->setObjectName("tpp_summary");
    m_table = new QTableWidget(0, 4, this);
    m_table->setObjectName("tpp_table");
    m_table->setHorizontalHeaderLabels({ I18n::tr("tpp_path"), I18n::tr("tpp_level"), I18n::tr("tpp_share"), I18n::tr("tpp_cut") });
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setMinimumHeight(170);
    v->addWidget(m_table);
    m_plot = new MiniPlot(this);
    m_plot->setObjectName("tpp_plot");
    m_plot->setMinimumHeight(210);
    m_plot->setLabels(I18n::tr("tpp_x"), I18n::tr("tpp_y"));
    v->addWidget(m_plot);
    text(I18n::tr("tpp_note"));
    connect(openBtn, &QPushButton::clicked, this, &TransferPathPanel::open);
    connect(exampleBtn, &QPushButton::clicked, this, &TransferPathPanel::saveExample);
    connect(m_line, &QComboBox::currentIndexChanged, this, &TransferPathPanel::refresh);
    connect(m_aWeight, &QCheckBox::toggled, this, &TransferPathPanel::refresh);
}

QString TransferPathPanel::example()
{
    QString t = QString::fromUtf8("経路,周波数 [Hz],伝達関数 [Pa/N],位相 [°],力 [N],位相 [°]\n");
    const struct { const char *name; double h, turn, force, phase; } path[3] = {
        { "エンジンマウント 右", 0.010, 0.0, 6.0, 0.0 }, { "エンジンマウント 左", 0.008, 25.0, 5.0, 20.0 }, { "排気吊り", 0.006, 170.0, 3.0, 10.0 } };
    for (const auto &p : path)
        for (int k = 0; k < 8; ++k) {
            const double f = 30.0 + 10.0 * k, near = 1.0 / (1.0 + std::pow((f - 60.0) / 12.0, 2));
            t += QStringLiteral("%1,%2,%3,%4,%5,%6\n")
                     .arg(QString::fromUtf8(p.name), QString::number(f), QString::number(p.h * (0.3 + near), 'g', 4),
                          QString::number(p.turn - 3.0 * k), QString::number(p.force * 40.0 / f, 'g', 4), QString::number(p.phase));
        }
    return t;
}

bool TransferPathPanel::load(const QString &csv)
{
    const auto fail = [this](const QString &why) {
        m_summary->setText(why);
        return false;
    };
    QString body = csv;
    if (body.startsWith(QChar(0xFEFF))) body.remove(0, 1);
    static const QRegularExpression separator(QStringLiteral("[,;\\t]"));
    QStringList names;
    std::vector<std::map<double, std::complex<double>>> data;
    const QStringList lines = body.split(QLatin1Char('\n'));
    bool started = false;
    for (int n = 0; n < lines.size(); ++n) {
        const QString line = lines[n].trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) continue;
        const QStringList c = line.split(separator);
        double x[5];
        bool ok = c.size() == 6, frequency = false;
        for (int i = 0; ok && i < 5; ++i) {
            bool number = false;
            x[i] = c[i + 1].trimmed().toDouble(&number);
            if (i == 0) frequency = number;
            ok = number && std::isfinite(x[i]);
        }
        const bool heading = !started && !frequency;               // 最初の 1 行だけは見出しでもよい
        started = true;
        if (heading && c.size() == 6) continue;
        if (c.size() != 6) return fail(I18n::tr("tpp_e_cols").arg(n + 1));
        const QString name = c[0].trimmed();
        if (!ok || name.isEmpty() || !(x[0] > 0.0) || x[1] < 0.0 || x[3] < 0.0) return fail(I18n::tr("tpp_e_num").arg(n + 1));
        int at = int(names.indexOf(name));
        if (at < 0) {
            at = int(names.size());
            names << name;
            data.emplace_back();
        }
        const std::complex<double> p = std::polar(x[1] * x[3], (x[2] + x[4]) * 3.14159265358979323846 / 180.0);
        if (!data[std::size_t(at)].emplace(x[0], p).second) return fail(I18n::tr("tpp_e_dup").arg(QString::number(n + 1), name, QString::number(x[0])));
    }
    if (names.isEmpty()) return fail(I18n::tr("tpp_e_empty"));
    std::map<double, int> all;
    for (const auto &d : data)
        for (const auto &q : d) all[q.first] = 0;
    std::vector<double> f;
    for (const auto &q : all) f.push_back(q.first);
    std::vector<std::vector<std::complex<double>>> pressure(data.size());
    for (std::size_t i = 0; i < data.size(); ++i)
        for (double at : f) {
            const auto it = data[i].find(at);
            if (it == data[i].end()) return fail(I18n::tr("tpp_e_miss").arg(names[int(i)], QString::number(at)));
            pressure[i].push_back(it->second);
        }
    m_paths = names;
    m_f = f;
    m_pressure = pressure;
    m_line->blockSignals(true);
    m_line->clear();
    m_line->addItem(I18n::tr("tpp_all"));
    for (double at : m_f) m_line->addItem(QStringLiteral("%1 Hz").arg(at));
    m_line->blockSignals(false);
    refresh();
    return true;
}

void TransferPathPanel::refresh()
{
    if (m_f.empty()) return;
    std::vector<double> weight;
    for (double f : m_f) weight.push_back(m_aWeight->isChecked() ? tpa::aWeight(f) : 1.0);
    const std::size_t line = std::size_t(std::max(0, m_line->currentIndex()));
    const tpa::Result r = line ? tpa::split(m_pressure, line - 1, line, weight) : tpa::split(m_pressure, 0, m_f.size(), weight);
    if (!r.valid) {
        m_table->setRowCount(0);
        m_plot->setSeries({});
        m_summary->setText(QStringLiteral("—"));
        return;
    }
    // 断ったときに下がる順
    std::vector<int> order(r.parts.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(),
                     [&](int a, int b) { return r.parts[std::size_t(a)].without_Pa2 < r.parts[std::size_t(b)].without_Pa2; });
    const auto change = [&](int i) { return 10.0 * std::log10(r.parts[std::size_t(i)].without_Pa2 / r.total_Pa2); };
    const QString unit = m_aWeight->isChecked() ? QStringLiteral("dB(A)") : QStringLiteral("dB");
    m_table->setRowCount(int(order.size()));
    for (int row = 0; row < int(order.size()); ++row) {
        const tpa::Part &p = r.parts[std::size_t(order[std::size_t(row)])];
        const QString cells[4] = { m_paths[order[std::size_t(row)]], number(dB(p.own_Pa2)) + QLatin1Char(' ') + unit, number(100.0 * p.share),
                                   number(change(order[std::size_t(row)])) };
        for (int c = 0; c < 4; ++c) {
            auto *it = new QTableWidgetItem(cells[c]);
            if (c) it->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_table->setItem(row, c, it);
        }
    }
    const int best = order.front(), worst = order.back();
    QStringList said;
    const double after = r.parts[std::size_t(best)].without_Pa2;
    if (after > 0.0 && after < r.total_Pa2)
        said << I18n::tr("tpp_sum").arg(number(dB(r.total_Pa2)), unit, m_paths[best], number(-change(best)));
    else if (after < r.total_Pa2)
        said << I18n::tr("tpp_sum_only").arg(number(dB(r.total_Pa2)), unit, m_paths[best]);
    else
        said << I18n::tr("tpp_sum_none").arg(number(dB(r.total_Pa2)), unit);
    if (change(worst) > 0.05) said << I18n::tr("tpp_louder").arg(m_paths[worst]);
    m_summary->setText(said.join(QLatin1Char(' ')));

    // 図: 合成と、表の上から 3 経路
    QVector<MiniSeries> plot;
    const auto add = [&](const QString &label, const char *color, bool dashed, int path) {
        MiniSeries s;
        s.label = label;
        s.color = QColor(color);
        s.dashed = dashed;
        for (std::size_t i = 0; i < m_f.size(); ++i) {
            const tpa::Result one = tpa::split(m_pressure, i, i + 1, weight);
            const double level = dB(path < 0 ? one.total_Pa2 : one.parts[std::size_t(path)].own_Pa2);
            if (std::isfinite(level)) s.pts.append({ m_f[i], level });
        }
        plot.append(s);
    };
    static const char *const kColor[3] = { "#2a78d6", "#d9822b", "#2e8b57" };
    for (int i = 0; i < int(std::min<std::size_t>(3, order.size())); ++i) add(m_paths[order[std::size_t(i)]], kColor[i], true, order[std::size_t(i)]);
    add(I18n::tr("tpp_total"), "#323130", false, -1);
    m_plot->setSeries(plot);
}

void TransferPathPanel::open()
{
    const QString path = QFileDialog::getOpenFileName(this, I18n::tr("tpp_open"), QString(), I18n::tr("tpp_file"));
    if (path.isEmpty()) return;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 64 * 1024 * 1024) {
        m_summary->setText(I18n::tr("tpp_e_file"));
        return;
    }
    const QByteArray bytes = f.readAll();
    QStringDecoder utf8(QStringDecoder::Utf8);
    const QString text = utf8(bytes);
    load(utf8.hasError() ? QString::fromLocal8Bit(bytes) : text);      // 表計算ソフトの Shift_JIS の CSV
}

void TransferPathPanel::saveExample()
{
    tabhelp::saveTextFile(this, I18n::tr("tpp_example"), QStringLiteral("tpa_example.csv"), I18n::tr("tpp_file"), example());
}
