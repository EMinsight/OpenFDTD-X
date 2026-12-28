// test_ssp_sections.cpp — 水中音響タブで、距離ごとの音速の断面を足す・直す・消す・読み込む。
#include "core/Project.h"
#include "io/BellhopIO.h"
#include "tabs/UnderwaterTab.h"

#include <QApplication>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryDir>
#include <cstdio>

using namespace ofd;

namespace {
int g_failures = 0;
void check(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    std::fflush(stdout);
    if (!ok) ++g_failures;
}
} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Project p;
    UnderwaterOpts &u = p.underwater();
    u.ssp = { { 0, 1510 }, { 100, 1490 } };
    u.rangeMax_km = 20;
    UnderwaterTab tab(&p);
    auto *at = tab.findChild<QComboBox *>("uws_at");
    auto *range = tab.findChild<QDoubleSpinBox *>("uws_range");
    auto *add = tab.findChild<QPushButton *>("uws_add");
    auto *drop = tab.findChild<QPushButton *>("uws_drop");
    auto *note = tab.findChild<QLabel *>("uws_note");
    QTableWidget *table = nullptr;
    for (QTableWidget *t : tab.findChildren<QTableWidget *>())
        if (t->rowCount() == 2 && t->item(0, 1) && t->item(0, 1)->text() == "1510") table = t;
    check(table != nullptr, "the profile at the source is listed");
    if (!table) return 1;
    check(at->count() == 1 && !range->isEnabled() && !drop->isEnabled() && u.sspSections.isEmpty(), "one profile at first");
    const QString one = note->text();

    add->click();
    check(u.sspSections.size() == 1 && u.sspSections[0].range_km == 5 && u.sspSections[0].points.size() == 2
              && at->currentIndex() == 1 && range->isEnabled() && range->value() == 5 && note->text() != one,
          "a new profile starts as a copy, a quarter of the way out");
    table->item(0, 1)->setText("1480");
    check(u.sspSections[0].points[0].c_mps == 1480 && u.ssp[0].c_mps == 1510, "the table edits the profile on show");
    at->setCurrentIndex(0);
    check(table->item(0, 1)->text() == "1510" && !range->isEnabled(), "back to the source");
    table->item(0, 1)->setText("1512");
    check(u.sspSections[0].points[0].c_mps == 1480 && u.ssp[0].c_mps == 1512, "the source profile is edited alone");

    at->setCurrentIndex(1);
    add->click();
    check(u.sspSections.size() == 2 && u.sspSections[1].range_km == 10 && u.sspSections[1].points[0].c_mps == 1480
              && at->currentIndex() == 2 && note->text().contains("10 km"),
          "the next one copies the profile on show");
    range->setValue(2.5);
    check(u.sspSections[0].range_km == 2.5 && u.sspSections[1].range_km == 5 && at->currentIndex() == 1
              && at->itemText(1).contains("2.5"),
          "moving a profile keeps the order of range");
    range->setValue(7);
    check(u.sspSections[0].range_km == 5 && u.sspSections[1].range_km == 7 && at->currentIndex() == 2, "and past a farther one");
    range->setValue(2.5);
    range->setValue(0);
    check(u.sspSections[0].range_km == 2.5 && range->value() == 2.5, "no second profile at the source");
    check(BellhopIO::sspText(u).startsWith("5\t"), "the case for BELLHOP has the profiles");

    drop->click();
    check(u.sspSections.size() == 1 && u.sspSections[0].range_km == 5 && at->currentIndex() == 0, "delete a profile");
    emit p.loaded();
    check(at->count() == 2 && table->item(0, 1)->text() == "1512", "reload");

    QTemporaryDir dir;
    const auto file = [&](const char *name, const char *text) {
        QFile f(dir.filePath(name));
        if (f.open(QIODevice::WriteOnly)) f.write(text);
        f.close();
        return f.fileName();
    };
    check(!tab.importSsp(file("bad.csv", "0,0,1500\n0,50,abc\n")) && note->text().contains("2") && u.sspSections.size() == 1
              && u.ssp[0].c_mps == 1512,
          "a file that cannot be read changes nothing");
    check(tab.importSsp(file("good.csv", "range_km,depth_m,c_mps\n0,0,1500\n0,80,1495\n8,0,1470\n8,80,1465\n"))
              && u.ssp.size() == 2 && u.ssp[1].depth_m == 80 && u.sspSections.size() == 1 && u.sspSections[0].range_km == 8
              && u.sspSections[0].points[1].c_mps == 1465 && note->text().contains("good.csv") && at->count() == 2,
          "read a table of range and depth");
    check(!tab.importSsp(dir.filePath("none.csv")), "a missing file is reported");

    std::printf("%s\n%d failures\n", g_failures ? "FAIL" : "PASS", g_failures);
    return g_failures ? 1 : 0;
}
