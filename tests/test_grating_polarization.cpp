// test_grating_polarization.cpp — RCWA の複素振幅から、任意の直線偏光での次数ごとの偏光。
#include "I18n.h"
#include "core/Project.h"
#include "optics/GratingPolarization.h"
#include "tabs/GratingPolarizationPanel.h"
#include "tabs/PhotonicsSolversTab.h"

#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTextStream>
#include <cmath>
#include <cstdio>

using namespace ofd;
typedef std::complex<double> C;

namespace {
const double kPi = 3.14159265358979323846, kDeg = kPi / 180;
int g_failures = 0;
void check(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_failures;
}
bool near(double a, double b, double tol) { return std::fabs(a - b) <= tol; }
QString data(const char *name) { return QStringLiteral(OFDX_TEST_DATA "/rcwa/") + QLatin1String(name); }

// CSV の、波長ごとの反射と透過の和 (最小と最大)
void balance(const QString &file, double *low, double *high, int *rows)
{
    QFile f(file);
    f.open(QIODevice::ReadOnly | QIODevice::Text);
    QMap<QString, double> sum;
    *rows = 0;
    for (const QString &line : QTextStream(&f).readAll().split('\n')) {
        const QStringList c = line.split(',');
        if (c.size() != 13 || c[0] == "wavelength_nm") continue;
        sum[c[0]] += c[6].toDouble();
        ++*rows;
    }
    *low = 1e9; *high = -1e9;
    for (double v : sum) { *low = std::min(*low, v); *high = std::max(*high, v); }
}
} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTemporaryDir dir;

    // ── 手で書ける偏光 ──
    {
        grating::Setup g;
        g.periodX_m = 1e-6;
        g.lambda_m = 5e-7;
        grating::Response a;                              // 素通し: TM → x、TE → y
        a.tm[0] = 1;
        a.te[1] = 1;
        grating::State s = grating::state(g, a, false, 30);
        check(s.propagates && near(s.efficiency, 1, 1e-12) && near(s.axis_deg, 30, 1e-9) && near(s.ellipticity_deg, 0, 1e-9)
                  && grating::crossPolarized(s, false, 30) < 1e-20, "nothing in the way: the same polarisation comes out");
        a.te[1] = C(0, 1);                                // y が 90° 遅れて届く (exp(−iωt) では +i): x → y と回る
        s = grating::state(g, a, false, 45);
        check(near(s.ellipticity_deg, 45, 1e-6), "a quarter-wave plate gives counter-clockwise circular light");
        s = grating::state(g, a, false, 30);
        check(near(s.axis_deg, 0, 1e-9) && near(s.ellipticity_deg, 30, 1e-9), "off 45 degrees it is an ellipse along the plate");
        a.te[1] = -1;                                     // 半波長板: 30° → −30°。直交成分は sin²60°
        s = grating::state(g, a, false, 30);
        check(near(s.axis_deg, -30, 1e-9) && near(grating::crossPolarized(s, false, 30), 0.75, 1e-12), "a half-wave plate turns it over");
        a.tm[0] = -1;                                     // 理想の鏡
        s = grating::state(g, a, true, 30);
        check(near(s.efficiency, 1, 1e-12) && grating::crossPolarized(s, true, 30) < 1e-20, "a mirror keeps the polarisation");
        const grating::Ellipsometry e = grating::ellipsometry(g, a);
        check(e.valid && near(e.psi_deg, 45, 1e-9) && near(e.delta_deg, 180, 1e-9) && e.mixing < 1e-20, "at normal incidence delta is 180 degrees");
        // 回折格子の式: sin = mλ/Λ = 0.5、効率は |E|² cos θ
        a.m = 1;
        a.tm[0] = std::cos(30 * kDeg); a.tm[2] = -0.5;
        s = grating::state(g, a, false, 0);
        check(near(s.angle_deg, 30, 1e-9) && near(s.azimuth_deg, 0, 1e-9) && near(s.efficiency, std::cos(30 * kDeg), 1e-12), "the first order leaves at 30 degrees");
        a.m = 3;
        check(!grating::state(g, a, false, 0).propagates, "an evanescent order carries nothing");
    }

    // ── 画面。平らな金属 ──
    Project p;
    GratingPolarizationPanel panel(&p);
    auto *status = panel.findChild<QLabel *>("gpolStatus");
    auto *zero = panel.findChild<QLabel *>("gpolZero");
    auto *table = panel.findChild<QTableWidget *>("gpolTable");
    auto *freq = panel.findChild<QComboBox *>("gpolFreq");
    auto *side = panel.findChild<QComboBox *>("gpolSide");
    check(!panel.loadFrom(dir.path()) && status->text().contains("rcwa_amplitudes.csv"), "no results yet");
    check(p.load(data("flat/in.ofd")) && panel.loadFrom(data("flat")), "a flat metal");
    {
        // Fresnel の式 (Azzam の符号、exp(+iωt) なので吸収は負の虚部)
        const C eps(-10, -2), si = std::sin(50 * kDeg), c0 = std::cos(50 * kDeg);
        C q = std::sqrt(eps - si * si);
        if (q.imag() > 0) q = -q;
        const C rs = (c0 - q) / (c0 + q), rp = (eps * c0 - q) / (eps * c0 + q), rho = rp / rs;
        const double psi = std::atan(std::abs(rho)) / kDeg, delta = std::arg(rho) / kDeg;
        std::printf("Psi %.3f Delta %.2f: %s\n", psi, delta, qPrintable(zero->text()));
        check(zero->text().contains(I18n::tr("gpol_ellipso").arg(psi, 0, 'f', 3).arg(delta < 0 ? delta + 360 : delta, 0, 'f', 2)), "Psi and Delta follow Fresnel");
        check(!zero->text().contains(QString::fromUtf8("⚠")) && table->rowCount() == 2 && table->item(1, 1)->text() == QString::fromUtf8("50.00°")
                  && table->item(0, 4)->text() == QString::fromUtf8("—"),
              "no mixing; the first order is open but dark, so it has no polarisation");
        side->setCurrentIndex(1);
        check(zero->text().isEmpty(), "nothing comes through the metal");
        side->setCurrentIndex(0);
    }

    // ── 円錐入射の 1D 格子。効率は orcwa の値と照合済み。ψ を変えてもエネルギーは保たれる ──
    const auto conserved = [&](const char *what) {
        for (double psi : { 0.0, 37.0, 90.0, 143.0 }) {
            panel.setAngle(psi);
            const QString file = dir.filePath("out.csv");
            double low, high;
            int rows;
            check(panel.exportCsv(file, nullptr), "written");
            balance(file, &low, &high, &rows);
            check(rows >= 10 && low > 1 - 1e-5 && high < 1 + 1e-5, what);
        }
    };
    check(p.load(data("cone/in.ofd")) && !status->isVisibleTo(&panel) && panel.loadFrom(data("cone")), "a grating at conical incidence");
    conserved("R + T = 1 for any polarisation");
    check(freq->count() == 5 && zero->text().contains(QString::fromUtf8("⚠")), "it mixes TE and TM, and the screen warns");
    side->setCurrentIndex(1);
    {
        // 透過側の −1 次の向きを手で計算する (λ = 749.48 nm、Λ = 900 nm、n = 1.5)
        const double t = std::sin(25 * kDeg), x = t * std::cos(35 * kDeg) - 299792458.0 / 4e14 / 900e-9, y = t * std::sin(35 * kDeg);
        const QString angle = QString::number(std::asin(std::hypot(x, y) / 1.5) / kDeg, 'f', 2) + QChar(0xB0);
        const QString azimuth = QString::number(std::atan2(y, x) / kDeg, 'f', 2) + QChar(0xB0);
        bool found = false;
        for (int r = 0; r < table->rowCount(); ++r)
            found = found || (table->item(r, 0)->text() == "(-1, 0)" && table->item(r, 1)->text() == angle && table->item(r, 2)->text() == azimuth);
        check(found, "the first order points where the grating equation says");
    }
    panel.setAngle(0);
    const QString before = table->item(0, 3)->text();
    panel.setAngle(90);
    check(table->item(0, 3)->text() != before, "the table follows the polarisation angle");
    // 計算の後で設定を変えたら出さない。戻したら出す
    OpticalOpts &o = p.optical();
    const OpticalOpts kept = o;
    const auto refused = [&](const char *what) {
        p.touch();
        check(table->isVisibleTo(&panel) == false && status->text().contains(I18n::tr("gpol_mismatch").section("%1", 0, 0)), what);
        o = kept;
        p.touch();
        check(table->isVisibleTo(&panel), "and back");
    };
    o.rcwaTheta_deg += 1; refused("another angle of incidence");
    o.rcwaPhi_deg += 2; refused("another azimuth");
    o.rcwaPeriodX *= 1.02; refused("another period");
    o.rcwaLayerList.last().eps1 = 2.3; refused("another substrate");
    o.rcwaPsi_deg = 20;
    p.touch();
    check(table->isVisibleTo(&panel), "the polarisation angle is not part of the run");

    // ── 屈折率 1.5 の側から入る 2D 格子 ──
    check(p.load(data("post/in.ofd")) && panel.loadFrom(data("post")), "a two-dimensional grating from the glass side");
    conserved("R + T = 1 in two dimensions");
    o.rcwaPeriodY += 10; p.touch();
    check(!table->isVisibleTo(&panel), "the second period matters too");

    // ── 分散材料: 金属の Drude の式 ──
    {
        const double wp = 1.2e16, gamma = 1e14, w = 2 * kPi * 5e14;
        const C want = 4.0 - wp * wp / C(w * w, gamma * w);
        check(std::abs(grating::dispersiveEpsilon({ { 4.0, wp, gamma, 0 } }, 5e14) - want) < 1e-9 * std::abs(want) && want.imag() > 0, "Drude");
    }

    // ── タブの ψ の欄と保存 ──
    Project q;
    q.load(data("cone/in.ofd"));
    const QString file = dir.filePath("a.ofd");
    const auto saved = [&] {
        q.save(file, nullptr);
        QFile f(dir.filePath("a.ofdx"));
        return f.open(QIODevice::ReadOnly) && f.readAll().contains("psi_deg");
    };
    check(!saved(), "the default writes no key");
    PhotonicsSolversTab tab(&q);
    q.optical().rcwaPsi_deg = 30;
    check(saved(), "the angle is saved");
    Project back;
    check(back.load(file) && back.optical().rcwaPsi_deg == 30 && back.optical().rcwaTheta_deg == 25, "and read");
    q.load(file);
    QLineEdit *box = nullptr;
    for (QLineEdit *e : tab.findChildren<QLineEdit *>()) if (e->text() == "30") box = e;
    check(box != nullptr, "the box shows it");
    if (box) {
        box->setText("45");
        emit box->editingFinished();
        check(q.optical().rcwaPsi_deg == 45, "and changes it");
    }
    std::printf("%d failures\n", g_failures);
    return g_failures ? 1 : 0;
}
