// test_floor_plan_tab.cpp — 電波伝搬タブに間取りを取り込み、反射と透過を計算させる。
#include "core/Project.h"
#include "tabs/ChannelTab.h"
#include "tabs/FloorPlanPanel.h"
#include "I18n.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QLabel>
#include <QMouseEvent>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QTemporaryDir>
#include <algorithm>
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
    int touched = 0;
    QObject::connect(&p, &Project::changed, &app, [&] { ++touched; });
    ChannelTab tab(&p);
    tab.resize(900, 700);
    tab.show();
    auto *panel = tab.findChild<FloorPlanPanel *>();
    auto *use = tab.findChild<QCheckBox *>("fpl_use");
    auto *note = tab.findChild<QLabel *>("fpl_note");
    auto *walls = tab.findChild<QTableWidget *>("fpl_table");
    auto *save = tab.findChild<QPushButton *>("chn_save_paths");
    // 入力を変えたあと、前と違う結果が出るまで待つ (遅い CI でも打ち切らない)
    int seen = 0;
    const auto run = [&] { return tab.planResult() ? tab.planResult()->run : 0; };
    const auto solved = [&] {
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < 60000) {
            app.processEvents(QEventLoop::AllEvents, 20);
            if (t.elapsed() > 400 && run() > seen) break;
        }
        const bool fresh = run() > seen;
        seen = std::max(seen, run());
        return fresh;
    };
    const auto pause = [&] {
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < 500) app.processEvents(QEventLoop::AllEvents, 20);
    };
    const auto power = [&] { return tab.planResult()->stats.powerDb; };

    pause();
    check(touched == 0 && !tab.planResult() && !save->isEnabled() && tab.pathsCsv().isEmpty(),
          "opening the tab neither edits the project nor runs the plan");
    use->setChecked(true);
    pause();
    check(p.channel().plan.use && !tab.planResult() && note->text() == I18n::tr("chn_plan_e_none"),
          "a plan without walls says so");

    // 5 × 4 m の部屋を二重線 (厚さ 150 mm) で描いた図
    QTemporaryDir dir;
    const auto poly = [](double w, double d) {
        QString s = QStringLiteral("0\nLWPOLYLINE\n90\n4\n70\n1\n");
        for (const QPointF &q : { QPointF(-w, -d), QPointF(w, -d), QPointF(w, d), QPointF(-w, d) })
            s += QStringLiteral("10\n%1\n20\n%2\n").arg(q.x()).arg(q.y());
        return s;
    };
    const QString path = dir.filePath("room.dxf");
    {
        QFile f(path);
        check(f.open(QIODevice::WriteOnly), "the drawing is written");
        f.write((QStringLiteral("0\nSECTION\n2\nENTITIES\n") + poly(2.5, 2) + poly(2.35, 1.85)
                 + QStringLiteral("0\nENDSEC\n0\nEOF\n")).toUtf8());
    }
    QString message;
    check(!panel->importFile(path, &message) && message == I18n::tr("fpl_e_unit"), "a drawing without a unit is refused");
    tab.findChild<QComboBox *>("fpl_unit")->setCurrentIndex(1);
    tab.findChild<QComboBox *>("fpl_material")->setCurrentIndex(0);
    check(panel->importFile(path, &message) && walls->rowCount() == 4 && p.channel().plan.walls.size() == 4
              && p.channel().plan.walls[0].thickness_mm == 150 && p.channel().plan.walls[0].material == "concrete",
          "double lines become four concrete walls of 150 mm");

    // 既定の円周 50 m・高さ 10 m の局は天井より上
    pause();
    check(!tab.planResult() && note->text() == I18n::tr("chn_plan_e_ceiling").arg(2.7), "antennas above the ceiling are refused");
    ChannelOpts &c = p.channel();
    c.apLayout = 1;
    c.apCoords = "-1, 0";
    c.hTx_m = 2;
    c.hRx_m = 1;
    c.rxKind = 2;
    c.rxCoords = "1, 1\n10, 0";
    c.plan.linkX_m = 1;
    c.plan.linkY_m = 1;
    emit p.loaded();                          // ファイルを開いたのと同じ経路
    check(solved() && tab.planResult()->reception.size() == 2 && tab.planResult()->halfSpan > 10 && save->isEnabled(),
          "loading a project runs the plan");
    const double full = power(), direct = 20 * std::log10(0.08565498796 / (4 * 3.14159265358979 * std::sqrt(6.0)));
    check(full > direct && full < direct + 6, "reflections add to the direct path");
    check(tab.planResult()->reception[1].bestDbm < tab.planResult()->reception[0].bestDbm - 20, "the point outside is weaker");
    const int lines = int(tab.pathsCsv().count('\n'));
    check(lines == 4 + tab.planResult()->stats.paths, "every path is in the table");

    tab.findChild<QSpinBox *>("fpl_order")->setValue(0);
    check(solved() && std::fabs(power() - direct) < 0.01 && tab.planResult()->stats.paths == 1, "no reflections leaves free space");
    tab.findChild<QDoubleSpinBox *>("fpl_link_x")->setValue(6);
    check(solved() && tab.planResult()->link.front().walls == 1, "the link point can be moved behind a wall");
    const double concrete = power();
    for (int r = 0; r < 4; ++r) qobject_cast<QComboBox *>(walls->cellWidget(r, 4))->setCurrentIndex(4);
    check(solved() && p.channel().plan.walls[3].material == "glass" && power() > concrete + 3, "glass lets more through than concrete");
    walls->item(0, 5)->setText("abc");
    check(p.channel().plan.walls[0].thickness_mm == 150 && walls->item(0, 5)->text() == "150", "a bad number is put back");
    walls->selectRow(1);
    tab.findChild<QPushButton *>("fpl_del")->click();
    check(solved() && walls->rowCount() == 3, "a wall can be removed");
    p.channel().freq_GHz = 300;
    emit p.loaded();
    check(solved() && note->text().contains(I18n::tr("fpl_m_glass")), "a frequency outside the material table is flagged");

    // 図のクリックで受信点が動く (中央 = 壁と局と受信点が入る範囲の中央)
    QWidget *view = nullptr;
    for (QWidget *w : panel->findChildren<QWidget *>()) if (w->cursor().shape() == Qt::CrossCursor) view = w;
    const QPointF centre(0.5 * view->width(), 0.5 * view->height());
    QMouseEvent click(QEvent::MouseButtonPress, centre, view->mapToGlobal(centre), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(view, &click);
    check(solved() && std::fabs(p.channel().plan.linkX_m) < 6 && std::fabs(p.channel().plan.linkX_m) > 0.1
              && std::fabs(p.channel().plan.linkY_m) < 1, "a click on the drawing moves the link point");
    const double before = p.channel().plan.linkY_m;
    const QPointF upper(0.5 * view->width(), 0.35 * view->height());
    QMouseEvent again(QEvent::MouseButtonPress, upper, view->mapToGlobal(upper), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(view, &again);
    check(solved() && p.channel().plan.linkY_m > before + 0.2, "up in the drawing is +y");

    tab.findChild<QPushButton *>("fpl_example")->click();
    check(solved() && tab.planResult()->aps.size() == 2 && tab.planResult()->plan.walls.size() == 13
              && tab.planResult()->server == 1
              && tab.planResult()->stats.rmsDelay_s > 1e-9 && tab.planResult()->stats.rmsDelay_s < 1e-7,
          "the example is solved, linked to the nearer AP");
    // 計算の途中で入力を変えたら、最後の入力の結果になる
    auto *order = tab.findChild<QSpinBox *>("fpl_order");
    order->setValue(5);
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < 270) app.processEvents(QEventLoop::AllEvents, 5);
    order->setValue(1);
    while (tab.planResult()->order != 1 && t.elapsed() < 60000) app.processEvents(QEventLoop::AllEvents, 20);
    check(tab.planResult()->order == 1, "the last input wins");
    use->setChecked(false);
    pause();
    check(!tab.planResult() && !save->isEnabled(), "switching the plan off returns to the open-area model");
    use->setChecked(true);                    // 計算の途中で閉じても落ちない
    t.start();
    while (t.elapsed() < 270) app.processEvents(QEventLoop::AllEvents, 5);
    tab.close();
    std::printf("%d failures\n", g_failures);
    return g_failures ? 1 : 0;
}
