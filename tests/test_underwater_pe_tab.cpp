// test_underwater_pe_tab.cpp — 水中音響タブの PE の計算を、画面のボタンから動かす。
#include "core/Project.h"
#include "tabs/UnderwaterTab.h"
#include "I18n.h"

#include <QApplication>
#include <QComboBox>
#include <QElapsedTimer>
#include <QLabel>
#include <QPushButton>
#include <cstdio>
#include <memory>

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
    UnderwaterOpts &u = p.underwater();
    u.ssp = { { 0, 1500 }, { 100, 1490 } };
    u.sonarFreq_kHz = 0.1;
    u.rangeMax_km = 5;
    u.srcDepth_m = 30;
    auto tab = std::make_unique<UnderwaterTab>(&p);
    auto *solver = tab->findChild<QComboBox *>("uwx_solver");
    auto *run = tab->findChild<QPushButton *>("uwx_pe_run");
    auto *status = tab->findChild<QLabel *>("uwx_pe_status");
    auto *note = tab->findChild<QLabel *>("uwx_pe_note");
    const auto wait = [&] {
        QElapsedTimer t;
        t.start();
        while (run->text() != I18n::tr("uwx_pe_run") && t.elapsed() < 60000)
            app.processEvents(QEventLoop::AllEvents, 50);
    };
    check(solver->currentIndex() == 1 && run->isHidden() == false, "BELLHOP is the default");
    solver->setCurrentIndex(2);
    check(run->isEnabled() && !note->text().isEmpty(), "PE can run");
    run->click();
    check(run->text() == I18n::tr("uwx_pe_stop"), "the button becomes stop");
    wait();
    check(status->text().contains(I18n::tr("uwx_pe_done").section("%1", 1)), "PE finishes");

    // 高い周波数: 途中で中止できる
    u.sonarFreq_kHz = 3.0;
    emit p.loaded();
    check(run->isEnabled(), "3 kHz is allowed");
    run->click();
    run->click();
    wait();
    check(status->text() == I18n::tr("uwx_pe_stopped"), "stop");
    // 計算中にタブを消しても落ちない
    run->click();
    tab.reset();
    app.processEvents();

    u.sonarFreq_kHz = 300.0;
    u.rangeMax_km = 50;
    tab = std::make_unique<UnderwaterTab>(&p);
    tab->findChild<QComboBox *>("uwx_solver")->setCurrentIndex(2);
    check(!tab->findChild<QPushButton *>("uwx_pe_run")->isEnabled(), "too large a grid cannot start");
    std::printf("underwater_pe_tab: %d failures\n", g_failures);
    return g_failures ? 1 : 0;
}
