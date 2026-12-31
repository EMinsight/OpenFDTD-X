// test_photonic_samples.cpp — 光回路のサンプル (応用ギャラリー) の形と、obpm に渡すキー
//
// 引数にフォルダを渡すと、サンプルを .ofd で書き出す
// (tools/check_photonic_samples.py が obpm、tools/check_ring_sample.py が ofd で解いて値を確かめる)。
#include <QCoreApplication>
#include <QDir>
#include <QTemporaryDir>
#include <QTextStream>
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/Project.h"
#include "core/ProjectTemplates.h"

using namespace ofd;

static int g_fail = 0;
static void check(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_fail;
}

// 断面 (x, z) がコアの中か。直方体と Y 三角柱だけを見る
static bool inCore(const Project &p, double x, double z)
{
    for (const Geometry &g : p.geometries()) {
        if (g.materialId < 3) continue;
        if (g.shape == 1 && x >= g.g[0] && x <= g.g[1] && z >= g.g[4] && z <= g.g[5]) return true;
        if (g.shape != 32) continue;
        double s[3];
        for (int i = 0; i < 3; ++i) {
            const int j = (i + 1) % 3;
            s[i] = (g.g[2 + j] - g.g[2 + i]) * (x - g.g[5 + i]) - (g.g[5 + j] - g.g[5 + i]) * (z - g.g[2 + i]);
        }
        const double e = 1e-18;
        if ((s[0] >= -e && s[1] >= -e && s[2] >= -e) || (s[0] <= e && s[1] <= e && s[2] <= e)) return true;
    }
    return false;
}

// z の断面にあるコアの区間 (中心と幅、µm)
static QVector<QPair<double, double>> cores(const Project &p, double z)
{
    QVector<QPair<double, double>> out;
    const double lo = p.mesh(0).min(), hi = p.mesh(0).max(), d = 0.02e-6;
    double from = 0;
    bool in = false;
    for (double x = lo + d / 2; x < hi; x += d) {
        const bool now = inCore(p, x, z);
        if (now && !in) from = x - d / 2;
        if (!now && in) out.append({ (from + x - d / 2) / 2 * 1e6, (x - d / 2 - from) * 1e6 });
        in = now;
    }
    return out;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir tmp;
    const QDir dir(argc > 1 ? QString::fromLocal8Bit(argv[1]) : tmp.path());
    dir.mkpath(".");

    struct Want { const char *id; QVector<double> in, out; };
    const Want wants[] = {
        { "opt_ybranch", { 0 }, { -15, 15 } },
        { "opt_split4", { 0 }, { -30, -10, 10, 30 } },
        { "opt_coupler", { -15 }, { -15, 15 } },
        { "opt_mmi", { 0 }, { -5, 5 } },
        { "opt_mzi", { 0 }, { 0 } },
    };
    for (const Want &w : wants) {
        std::printf("-- %s\n", w.id);
        Project p;
        check(templates::apply(p, "optical", w.id), "the sample exists");
        const double L = p.mesh(2).max();
        const auto same = [&](double z, const QVector<double> &x) {
            const auto c = cores(p, z);
            bool ok = c.size() == x.size();
            for (int i = 0; ok && i < c.size(); ++i)
                ok = std::abs(c[i].first - x[i]) < 0.05 && std::abs(c[i].second - 4) < 0.05;
            return ok;
        };
        check(same(1e-6, w.in), "only the input guide is at the entrance");
        check(same(L - 1e-6, w.out), "the output guides, 4 um wide");

        // 途切れ・急なずれ・幅の崩れが無い (継ぎ目も通るように刻む)
        bool whole = true, smooth = true;
        double area = -1;
        for (double z = 1e-6; z < L; z += 5e-6) {
            const auto c = cores(p, z);
            double sum = 0;
            for (const auto &q : c) sum += q.second;
            if (c.isEmpty()) whole = false;
            for (const auto &q : c) if (q.second < 3.9) smooth = false;
            if (area >= 0 && std::abs(sum - area) > 0.3 && std::string(w.id) != "opt_mmi"
                && !(std::string(w.id) == "opt_coupler" && z < 50e-6)) smooth = false;
            area = sum;
        }
        check(whole, "the core is not broken anywhere");
        check(smooth, "no notch and no jump in the width");

        // 左右対称 (結合器の入口と、干渉計の材料は除く)
        bool mirror = true;
        for (double z = 60e-6; z < L; z += 37e-6) {
            const auto c = cores(p, z);
            for (int i = 0; i < c.size(); ++i)
                if (std::abs(c[i].first + c[c.size() - 1 - i].first) > 0.05) mirror = false;
        }
        check(mirror, "left and right are mirror images");

        const QString path = dir.filePath(QString::fromLatin1(w.id) + ".ofd");
        QString err;
        check(p.save(path, &err), "it is saved");
        QFile f(path);
        const bool open = f.open(QIODevice::ReadOnly | QIODevice::Text);   // Windows では CRLF
        const QStringList lines = QString::fromUtf8(open ? f.readAll() : QByteArray()).split('\n');
        check(lines.contains("launch = mode 0") && lines.contains("refindex = 1.45")
              && lines.contains("pml = 5e-6"), "the keys obpm needs are written");
        check(lines.contains("modes = 1") == (std::string(w.id) == "opt_mzi"), "mode analysis only where it is used");
        Project q;
        check(q.load(path, &err) && q.geometries().size() == p.geometries().size()
              && q.optical().solver == OpticalSolver::BPM && q.optical().bpmToKernel, "and read back");
    }
    // ── リング共振器 (ofd) ──
    std::printf("-- opt_ring\n");
    {
        Project p;
        check(templates::apply(p, "optical", "opt_ring"), "the sample exists");
        check(p.mesh(2).totalCells() == 1 && p.general().pbcZ && p.general().abc == 0,
              "uniform in z, without the PML the solver would drop");
        // 縁が格子点に乗ると、丸めしだいで幅が変わる
        const double d = (p.mesh(0).max() - p.mesh(0).min()) / p.mesh(0).totalCells();
        bool mid = std::abs(d - (p.mesh(1).max() - p.mesh(1).min()) / p.mesh(1).totalCells()) < 1e-15;
        int discs = 0;
        double bus = 0, ring = 0;
        for (const Geometry &g : p.geometries()) {
            const auto half = [&](double v) { const double t = std::abs(v) / d; return std::abs(t - std::floor(t) - 0.5) < 1e-6; };
            if (g.shape == 13) { ++discs; mid = mid && half(g.g[1]); ring = std::max(ring, g.g[1]); }
            else if (g.materialId == 3) { mid = mid && half(g.g[2]) && half(g.g[3]); bus = std::max(bus, g.g[2]); }
        }
        check(discs == 2 && mid, "every edge lies halfway between two grid points");
        check(std::abs(bus - ring - 0.12e-6) < 1e-12, "the gap is 0.12 um");
        check(p.geometries().last().materialId == 2, "the inside of the ring is cladding");

        double top = 0, tail = 0;
        for (const Feed &f : p.feeds()) { top = std::max(top, f.volt); tail = std::abs(f.volt - 1) < 1e-9 ? tail : f.volt; }
        check(p.feeds().size() == 13 && top == 1 && p.feeds().first().volt == p.feeds().last().volt
              && tail > 0 && tail < 0.1, "the feeds have the shape of the guided mode");
        const auto &m = p.probes();
        check(m.size() == 4 && m[0].propagation == "+X" && m[0].y == m[1].y && m[2].y == m[3].y
              && m[0].x > p.feeds().first().x && m[1].x > 0 && m[2].x < 0, "input, through, drop and add ports");

        QString err;
        const QString path = dir.filePath("opt_ring.ofd");
        check(p.save(path, &err), "it is saved");
        QFile f(path);
        const bool open = f.open(QIODevice::ReadOnly | QIODevice::Text);
        const QString text = QString::fromUtf8(open ? f.readAll() : QByteArray());
        check(text.contains("\npbc = 0 0 1\n") && text.contains("\nplotspara = 1") && !text.contains("\nabc = 1"),
              "the keys ofd needs are written");
    }
    std::printf("%d failures\n", g_fail);
    return g_fail ? 1 : 0;
}
