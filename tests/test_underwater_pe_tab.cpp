// test_underwater_pe_tab.cpp — 水中音響タブの PE の計算を、画面のボタンから動かす。
#include "core/Project.h"
#include "io/BellhopIO.h"
#include "kernel/BellhopSweep.h"
#include "tabs/UnderwaterTab.h"
#include "I18n.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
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

    // 海面の形: 設定・内訳の文・PE の注意書き
    {
        auto *shape = tab->findChild<QCheckBox *>("uwx_shape");
        auto *kind = tab->findChild<QComboBox *>("uwx_shape_kind");
        auto *length = tab->findChild<QDoubleSpinBox *>("uwx_shape_length");
        auto *cut = tab->findChild<QDoubleSpinBox *>("uwx_shape_short");
        auto *seed = tab->findChild<QSpinBox *>("uwx_shape_seed");
        auto *now = tab->findChild<QLabel *>("uwx_shape_note");
        const auto part = [](const char *key) { return I18n::tr(key).section("%1", 0, 0); };
        check(!shape->isChecked() && !kind->isVisibleTo(tab.get()), "a flat surface at first");
        u.waveHeight_m = 4;
        u.surfSpecular = false;
        u.surfBragg = true;
        emit p.loaded();
        check(note->text().contains(I18n::tr("uwx_pe_rough")), "the roughness is left out of the PE");
        shape->click();
        check(u.surfShape && u.swellLength_m == 0 && kind->isVisibleTo(tab.get()) && cut->isVisibleTo(tab.get())
                  && !length->isVisibleTo(tab.get()), "wind sea by default");
        // 0.1 kHz: 音の波長の 10 倍 = 150 m。4 m の波は 157 m がいちばん強い
        check(now->text().contains("157 m") && now->text().contains("150.0 m") && now->text().contains(part("uwx_shape_rest"))
                  && note->text().contains(part("uwx_pe_rough_short")), "what is in the shape and what is left");
        u.surfSpecular = true;
        emit p.loaded();
        check(now->text().contains(part("uwx_shape_lost")) && !now->text().contains(part("uwx_shape_rest"))
                  && !note->text().contains(part("uwx_pe_rough_short")), "the shorter waves are left out with specular");
        cut->setValue(60);
        seed->setValue(3);
        check(u.waveShortest_m == 60 && u.waveSeed == 3 && now->text().contains("60.0 m"), "a shorter limit");
        cut->setValue(2000);
        check(now->text().contains(I18n::tr("uwx_shape_none").arg(2000.0, 0, 'f', 1)), "nothing long enough");
        cut->setValue(0);
        kind->setCurrentIndex(1);
        length->setValue(120);
        check(u.swellLength_m == 120 && !cut->isVisibleTo(tab.get()) && length->isVisibleTo(tab.get())
                  && (now->text().contains("2.00 m") || now->text().contains("1.99 m")) && !now->text().contains(part("uwx_shape_lost")), "swell");
        run->click();
        wait();
        check(status->text().contains(I18n::tr("uwx_pe_done").section("%1", 1)), "PE below waves finishes");
        for (int n = 1; n < 40 && BellhopIO::surfaceTrack(u).first().depth_m < 1.0; ++n) seed->setValue(n);
        u.srcDepth_m = 0.5;
        emit p.loaded();
        check(now->text().contains(part("uwx_shape_source")) && !run->isEnabled(), "a source in the air is pointed out");
        u.srcDepth_m = 30;
        u.propagation = 1;
        emit p.loaded();
        check(now->text().contains(I18n::tr("uwx_shape_plane")), "only for one vertical plane");
        u.propagation = 0;
        kind->setCurrentIndex(0);
        // 複数の周波数を続けて計算するときも、同じ海面を使う
        UnderwaterOpts many = BellhopSweep::prepared(u);
        const QVector<BathyPoint> first = BellhopIO::surfaceTrack(many);
        many.sonarFreq_kHz = 5;
        check(many.runMode == "arrivals" && first.size() == BellhopIO::surfaceTrack(many).size()
                  && first[7].depth_m == BellhopIO::surfaceTrack(many)[7].depth_m, "one surface for every frequency");
        shape->click();
        check(!u.surfShape && !kind->isVisibleTo(tab.get()), "back to a flat surface");
    }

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
