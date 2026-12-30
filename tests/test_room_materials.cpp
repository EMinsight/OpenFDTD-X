// test_room_materials.cpp — 吸音バジェットの編集が触っていない値を壊さないことと、
// 材質の割当が 6 帯域をそのまま入れること。残響時間は Sabine の手計算と比べる。
#include "../src/core/Project.h"
#include "../src/core/RoomAcoustics.h"
#include "../src/tabs/MaterialAssign.h"
#include "../src/tabs/RoomAcousticsTab.h"

#include <QApplication>
#include <QComboBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QTableWidget>
#include <QWheelEvent>
#include <cmath>
#include <cstdio>

using namespace ofd;

static int checks = 0, fails = 0;
static void check(bool ok, const char *what)
{
    ++checks;
    if (!ok) { ++fails; std::printf("FAIL: %s\n", what); }
}
static bool near(double a, double b, double tol = 1e-12) { return std::fabs(a - b) <= tol; }
static bool alphaIs(const AbsorptionRow &r, const double (&a)[6])
{
    for (int b = 0; b < 6; ++b) if (!near(r.alpha[b], a[b])) return false;
    return true;
}
static void choose(MaterialAssign *w, int row, int index)
{
    auto *c = qobject_cast<QComboBox *>(w->findChild<QTableWidget *>("mas_table")->cellWidget(row, 2));
    c->setCurrentIndex(index);
    emit c->activated(index);
    QApplication::processEvents();
}

static Project *room()
{
    auto *p = new Project;
    AcousticOpts &a = p->acoustic();
    a.volume = 200;
    a.rtFormula = 0;
    AbsorptionRow f, air, c;
    f.role = AbsorptionRow::Floor;   f.name = "F"; f.area = 50;
    const double av[6] = { 0.11, 0.42, 0.13, 0.14, 0.55, 0.16 };   // 250 Hz と 2 kHz は両隣の平均でない
    for (int b = 0; b < 6; ++b) f.alpha[b] = c.alpha[b] = av[b];
    air.role = AbsorptionRow::Air;   air.name = "Air"; air.airA = 3;
    c.role = AbsorptionRow::Ceiling; c.name = "C"; c.area = 60;
    a.absorption = { f, air, c };
    return p;
}

static void testBudget()
{
    QScopedPointer<Project> p(room());
    RoomAcousticsTab tab(p.data());
    QTableWidget *t = tab.findChild<QTableWidget *>("ra_budget");
    QVector<AbsorptionRow> &w = p->acoustic().absorption;
    const double was[6] = { 0.11, 0.42, 0.13, 0.14, 0.55, 0.16 };

    t->item(0, 1)->setText("Floor 2");
    t->item(0, 0)->setCheckState(Qt::Unchecked);
    t->item(0, 2)->setText("70");
    check(w[0].name == "Floor 2" && !w[0].enabled && w[0].area == 70, "name, use and area are written");
    check(alphaIs(w[0], was) && alphaIs(w[2], was), "editing them leaves every alpha alone");
    t->item(0, 3)->setText("0.21");
    const double low[6] = { 0.21, 0.17, 0.13, 0.14, 0.55, 0.16 };
    check(alphaIs(w[0], low), "125 Hz refills 250 Hz only");
    t->item(0, 6)->setText("0.36");
    const double both[6] = { 0.21, 0.17, 0.13, 0.14, 0.25, 0.36 };
    check(alphaIs(w[0], both), "4 kHz refills 2 kHz only");
    t->item(0, 4)->setText("0.31");
    t->item(0, 5)->setText("0.44");
    const double all[6] = { 0.21, 0.26, 0.31, 0.44, 0.40, 0.36 };
    check(alphaIs(w[0], all), "500 Hz and 1 kHz");
    t->item(1, 7)->setText("5");
    check(w[1].airA == 5 && alphaIs(w[2], was), "the air row");

    // 他のタブで変えた値は、表示したときに追随する
    w[2].alpha[3] = 0.77;
    tab.show();
    QApplication::processEvents();
    check(t->item(2, 5)->text() == "0.77", "changes made elsewhere are shown");
}

static void testAssign()
{
    QScopedPointer<Project> p(room());
    RoomAcousticsTab tab(p.data());
    auto *w = tab.findChild<MaterialAssign *>();
    auto *t = w->findChild<QTableWidget *>("mas_table");
    QVector<AbsorptionRow> &rows = p->acoustic().absorption;
    check(t->rowCount() == 2 && t->item(1, 0)->text() == "C", "surfaces only, not the air");
    const auto combo = [&](int r) { return qobject_cast<QComboBox *>(t->cellWidget(r, 2)); };
    check(combo(0)->count() == 10 && combo(0)->currentIndex() == 0, "nine materials; the present value is none of them");
    p->setModified(false);
    choose(w, 1, 4);   // カーペット → 天井 (モデルでは空気の行の次)
    const double carpet[6] = { 0.08, 0.24, 0.57, 0.69, 0.71, 0.73 }, was[6] = { 0.11, 0.42, 0.13, 0.14, 0.55, 0.16 };
    check(alphaIs(rows[2], carpet) && alphaIs(rows[0], was) && rows[2].name == "C" && rows[2].area == 60, "all six bands go to that surface");
    check(p->isModified() && combo(1)->currentIndex() == 4, "the project is modified and the choice stays");
    check(tab.findChild<QTableWidget *>("ra_budget")->item(2, 5)->text() == "0.69", "the budget follows");
    // Sabine 0.161 V / A。空気の行は 1 kHz で 3 m²、500 Hz はその 0.55 倍
    const double rt5 = 0.161 * 200 / (50 * 0.13 + 60 * 0.57 + 3 * 0.55), rt1 = 0.161 * 200 / (50 * 0.14 + 60 * 0.69 + 3);
    check(w->findChild<QLabel *>("mas_note")->text().contains(QString::number(0.5 * (rt5 + rt1), 'f', 2)), "the reverberation time");
    choose(w, 1, 0);
    check(alphaIs(rows[2], carpet) && combo(1)->currentIndex() == 4, "the dash changes nothing");
    QWheelEvent wheel(QPointF(5, 5), QPointF(5, 5), QPoint(), QPoint(0, -120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(combo(1), &wheel);
    QApplication::processEvents();
    check(alphaIs(rows[2], carpet) && combo(1)->currentIndex() == 4, "scrolling over the table changes nothing");

    AbsorptionMaterial m;
    m.name = "X";
    const double raw[6] = { 0.2, 0.9, 1.2, 1.1, 1.0, 0.9 }, cap[6] = { 0.2, 0.9, 1.0, 1.0, 1.0, 0.9 };
    for (int b = 0; b < 6; ++b) m.alpha[b] = raw[b];
    w->setMaterials({ m });
    choose(w, 0, 1);
    check(alphaIs(rows[0], cap) && combo(0)->currentIndex() == 1 && w->findChild<QLabel *>("mas_note")->text().contains("X"),
          "measured values above 1 are capped, and it says so");
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    testBudget();
    testAssign();
    std::printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
