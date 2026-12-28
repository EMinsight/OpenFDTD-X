// test_ultrasound_tab.cpp — 超音波タブの「ビームプロファイル」 (数値そのものは ctest の acoustics.ultrasound)
#include "I18n.h"
#include "core/Project.h"
#include "tabs/UltrasoundTab.h"
#include "widgets/FieldHeatmap.h"
#include "widgets/MiniPlot.h"

#include <QApplication>
#include <QComboBox>
#include <QLabel>
#include <QPushButton>

#include <cstdio>

using namespace ofd;

static int g_failures = 0;
static void check(bool ok, const char *what)
{
    if (ok) return;
    ++g_failures;
    std::printf("FAIL %s\n", what);
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Project p;
    UltrasoundTab t(&p);
    auto *run = t.findChild<QPushButton *>("us_beam");
    auto *out = t.findChild<QLabel *>("us_result");
    check(run && out && run->isEnabled(), "us tab: the beam button works");
    if (!run || !out) return 1;
    const auto combo = [&](const char *key) -> QComboBox * {
        for (QComboBox *c : t.findChildren<QComboBox *>())
            if (c->findText(I18n::tr(key)) >= 0) return c;
        return nullptr;
    };
    const auto pick = [&](const char *key) { QComboBox *c = combo(key); c->setCurrentIndex(c->findText(I18n::tr(key))); };
    const auto shown = [&] {
        int n = 0;
        for (MiniPlot *m : t.findChildren<MiniPlot *>()) n += m->isHidden() ? 0 : 1;
        for (FieldHeatmap *m : t.findChildren<FieldHeatmap *>()) n += m->isHidden() ? 0 : 1;
        return n;
    };
    const QString stale = out->text();
    check(shown() == 0, "us tab: nothing is drawn before the calculation");
    run->click();
    check(out->text() != stale && out->text().contains("0.93") && shown() == 3,
          "us tab: array beam, width over depth and PSF");
    pick("us_arr_convex");
    check(out->text() == stale && shown() == 0, "us tab: a changed setting clears the result");
    pick("us_arr_matrix");
    run->click();
    check(out->text() == I18n::tr("us_bad_matrix") && shown() == 0, "us tab: 2D matrix is declined");
    pick("us_app_hifu");
    run->click();
    check(out->text().contains("62.1") && shown() == 1, "us tab: HIFU axial intensity");
    pick("us_app_ndt");
    pick("us_probe_angle");
    run->click();
    check(out->text().contains("47.1") && !out->text().contains(I18n::tr("us_r_angle_both")),
          "us tab: wedge angles for steel shear waves");
    pick("us_probe_normal");
    run->click();
    check(out->text().contains("20.9") && shown() == 1, "us tab: near field and DAC in longitudinal steel");
    pick("us_tgt_concrete");
    run->click();
    check(out->text() == I18n::tr("us_bad_concrete"), "us tab: no numbers for concrete");
    pick("us_app_sonar");
    run->click();
    check(out->text().contains("44.4") && shown() == 1, "us tab: difference tone");
    std::printf("ultrasound_tab: %d failures\n", g_failures);
    return g_failures ? 1 : 0;
}
