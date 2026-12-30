// test_cross_section_tab.cpp — 伝送線路タブの「任意の断面」を、形を切り替えて計算させる。
#include "core/Project.h"
#include "io/Touchstone.h"
#include "tabs/CrossSectionPanel.h"
#include "tabs/TransmissionLineTab.h"
#include "I18n.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QElapsedTimer>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryDir>
#include <cmath>
#include <cstdio>

using namespace ofd;

namespace {
int g_failures = 0;
void check(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_failures;
}
} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Project p;
    TransmissionLineTab tab(&p);
    auto *panel = tab.findChild<CrossSectionPanel *>();
    auto *use = panel->findChild<QCheckBox *>("xs_show");
    auto *presets = panel->findChild<QComboBox *>("xs_preset");
    auto *apply = panel->findChild<QPushButton *>("xs_apply");
    auto *conductors = panel->findChild<QTableWidget *>("xs_conductors");
    auto *table = panel->findChild<QTableWidget *>("xs_table");
    auto *matrix = panel->findChild<QTableWidget *>("xs_matrix");
    auto *note = panel->findChild<QLabel *>("xs_note");
    const auto wait = [&] {
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < 600) app.processEvents(QEventLoop::AllEvents, 20);
    };
    wait();
    check(!panel->result().valid(), "nothing is solved until asked");
    use->setChecked(true);
    wait();
    check(p.tline().section.show && panel->result().nets == 2 && table->rowCount() == 8, "the default pair is solved");
    const double before = panel->result().C[0][1];
    conductors->item(1, 1)->setText("0.6");
    wait();
    check(p.tline().section.conductors[1].x_mm == 0.6 && std::fabs(panel->result().C[0][1]) < 0.3 * std::fabs(before),
          "moving a trace in the table weakens the coupling");
    conductors->item(1, 1)->setText("-0.1");
    wait();
    check(!panel->result().valid() && note->text() == I18n::tr("xs_e_overlap") && table->isVisibleTo(panel) == false,
          "overlapping traces are explained");
    conductors->item(1, 1)->setText("wide");
    check(p.tline().section.conductors[1].x_mm == -0.1, "text that is not a number is ignored");
    const int nets[] = { 2, 2, 2, 2, 3, 1, 2 };
    bool all = presets->count() == 7;
    for (int i = 0; i < presets->count() && all; ++i) {
        presets->setCurrentIndex(i);
        apply->click();
        wait();
        all = panel->result().valid() && panel->result().nets == nets[i] && matrix->rowCount() == nets[i]
              && conductors->rowCount() == p.tline().section.conductors.size();
    }
    check(all, "every template can be solved");
    presets->setCurrentIndex(4);
    apply->click();
    wait();
    QTemporaryDir dir;
    QString err;
    const QString path = dir.filePath("x.s6p");
    TouchstoneData d;
    check(panel->writeTouchstone(path, &err) == 201 && Touchstone::read(path, &d, &err, 6) && d.ports == 6
              && std::abs(d.at(100, 4, 1)) > 0.8 && std::abs(d.at(100, 2, 1) - d.at(100, 1, 2)) < 1e-6,
          "the exported file reads back as a 6-port");
    p.tline().section.conductors.clear();
    check(panel->writeTouchstone(path, &err) == 0 && !err.isEmpty(), "nothing to export");
    std::printf("%d failures\n", g_failures);
    return g_failures ? 1 : 0;
}
