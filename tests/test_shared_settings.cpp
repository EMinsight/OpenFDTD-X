// test_shared_settings.cpp — 2 つのタブが同じ設定を持つとき、片方の変更をもう片方が古い表示で書き戻さないこと。
#include "core/Project.h"
#include "tabs/MonitorsTab.h"
#include "tabs/PerFaceBCTab.h"
#include "tabs/PhotonicsSolversTab.h"
#include "tabs/OpticalTab.h"
#include "tabs/UnderwaterTab.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QSpinBox>
#include <QTableWidget>
#include <cstdio>

using namespace ofd;

namespace {
int g_failures = 0;
void check(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_failures;
}
// タブの中の全部の欄で「編集が終わった」を起こす (= apply)
void commitAll(QWidget &w)
{
    for (QLineEdit *e : w.findChildren<QLineEdit *>()) emit e->editingFinished();
    for (QCheckBox *c : w.findChildren<QCheckBox *>()) emit c->toggled(c->isChecked());
    for (QDoubleSpinBox *s : w.findChildren<QDoubleSpinBox *>()) emit s->valueChanged(s->value());
}
} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    {
        Project p;
        PerFaceBCTab t(&p);
        p.general().pmlL = 9;
        p.general().pmlM = 3.5;
        p.touch();
        commitAll(t);
        for (QSpinBox *s : t.findChildren<QSpinBox *>()) emit s->valueChanged(s->value());
        check(p.general().pmlL == 9 && p.general().pmlM == 3.5, "PML layers and order");
    }
    {
        Project p;
        MonitorsTab t(&p);
        p.acoustic().sampleRate = 96000;
        p.touch();
        commitAll(t);
        check(p.acoustic().sampleRate == 96000, "the acoustic sample rate");
    }
    {
        Project p;
        UnderwaterTab t(&p);
        UnderwaterOpts &u = p.underwater();
        u.waterTemp_C = 7.5; u.salinity_psu = 33; u.bottomC_mps = 1777; u.bottomRho_kgm3 = 1900; u.rangeMax_km = 12;
        u.sonarSL_dB = 199; u.runMode = "arrivals"; u.sofar = !u.sofar;
        const bool sofar = u.sofar;
        p.touch();
        commitAll(t);
        check(u.waterTemp_C == 7.5 && u.salinity_psu == 33 && u.bottomC_mps == 1777 && u.bottomRho_kgm3 == 1900 && u.rangeMax_km == 12
                  && u.sonarSL_dB == 199 && u.runMode == "arrivals" && u.sofar == sofar, "the sea, the source level and the run type");
        // 音速の表の編集は、表を作り直さない
        QTableWidget *ssp = nullptr;
        for (QTableWidget *w : t.findChildren<QTableWidget *>())
            if (w->rowCount() == u.ssp.size() && w->columnCount() == 2 && !ssp) ssp = w;
        check(ssp && !u.ssp.isEmpty(), "the sound-speed table");
        if (ssp && !u.ssp.isEmpty()) {
            QTableWidgetItem *cell = ssp->item(0, 1);
            cell->setText("1499");
            check(ssp->item(0, 1) == cell && u.ssp[0].c_mps == 1499, "keeps its items while it is edited");
        }
    }
    {
        Project p;
        OpticalTab a(&p);
        PhotonicsSolversTab b(&p);
        OpticalOpts &o = p.optical();
        o.lambdaMin = 1310; o.lambdaMax = 1330; o.rcwaPeriodX = 777; o.bpmRefIndex = 1.61;
        p.touch();
        commitAll(a);
        commitAll(b);
        check(o.lambdaMin == 1310 && o.lambdaMax == 1330 && o.rcwaPeriodX == 777 && o.bpmRefIndex == 1.61, "the optical solver settings");
    }
    std::printf("%d failures\n", g_failures);
    return g_failures ? 1 : 0;
}
