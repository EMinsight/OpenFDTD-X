// test_wall_gaps.cpp — 間仕切壁の扉と隙間 (tabs/SoundproofTab)
#include "I18n.h"
#include "acoustics/core/SoundInsulation.h"
#include "core/Project.h"
#include "io/OfdIO.h"
#include "tabs/SoundproofTab.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QStackedWidget>
#include <cmath>
#include <cstdio>

using namespace ofd;
namespace ins = ofd::acoustics::insulation;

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
    SoundproofTab tab(&p);
    auto *seal = tab.findChild<QCheckBox *>("wallSeal");
    auto *gap = tab.findChild<QLineEdit *>("wallGap"), *door = tab.findChild<QLineEdit *>("wallDoor");
    auto *mass = tab.findChild<QLineEdit *>("wallDoorMass");
    auto *rw = tab.findChild<QLabel *>("wallRw"), *model = tab.findChild<QLabel *>("wallModel");
    auto *speech = tab.findChild<QLabel *>("speechDetail");
    QLineEdit *area = nullptr;
    for (QLineEdit *e : tab.findChild<QStackedWidget *>()->widget(0)->findChildren<QLineEdit *>()) if (e->text() == "12.15") area = e;
    const auto value = [&] { return rw->text().section(' ', 2, 2).toInt(); };
    const auto rating = [](double (*R)(double)) {
        double b[ins::kNumBands];
        for (int i = 0; i < ins::kNumBands; ++i) b[i] = R(ins::kThirdOctaveHz[i]);
        return ins::weightedReduction(b).value;
    };
    const auto snr500 = [&] { return speech->text().section("500 Hz ", 1).section(' ', 0, 0).toDouble(); };

    const int wall = value();
    const QString plain = model->text();
    const QByteArray file = OfdxIO::serialize(p);
    std::printf("wall alone Rw %d\n", wall);
    check(wall > 40 && seal->isChecked() && !gap->isEnabled() && gap->text() == "0" && door->text() == "0", "sealed and without a door by default");
    seal->setChecked(false);
    check(value() == wall && model->text() == plain && gap->isEnabled(), "unsealed with a gap of 0: nothing changes");

    // 壁の面積 12.15 m² の 1 % の隙間: どれだけ良い壁でも R は 20 dB まで
    tab.findChild<QComboBox *>("speechScenario")->setCurrentIndex(1);
    gap->setText("1215");
    std::printf("1 %% gap: %s\n%s\n", qPrintable(rw->text()), qPrintable(model->text()));
    check(std::abs(value() - rating([](double) { return 20.0; })) <= 1 && model->text().contains(I18n::tr("sp_weak_fmt").arg(0).arg(1215).arg(wall)),
          "a gap of 1 % limits R to 20 dB, and the wall alone is still told");
    const double one = snr500();
    gap->setText("12150");
    check(std::fabs(snr500() - one - 10) < 1.01, "ten times the gap, 10 dB more speech behind the wall");
    seal->setChecked(true);
    check(value() == wall && model->text() == plain, "sealing takes the gap away");

    // ほとんどが扉なら、扉の質量則になる
    mass->setText("30");
    door->setText("12.1499999");
    std::printf("door: %s\n", qPrintable(rw->text()));
    check(value() == rating([](double f) { return 20 * std::log10(30 * f) - 48; }), "a wall that is all door follows the mass law of the door");
    // 2 m² の軽い扉 (5 kg/m²): 壁を通る分は無視できるので、扉だけの R に 10 log10(12.15 / 2) を足した値
    door->setText("2");
    mass->setText("5");
    std::printf("light door: %s\n", qPrintable(rw->text()));
    check(std::abs(value() - (rating([](double f) { return 20 * std::log10(5 * f) - 48; }) + 10 * std::log10(12.15 / 2))) <= 1.0, "a light door of 2 m2 decides the wall");
    mass->setText("30");
    check(value() > rating([](double f) { return 20 * std::log10(30 * f) - 48; }) && value() < wall, "a heavier one lies between the door and the wall");
    const int withDoor = value();

    // 足りない入力は未計算
    mass->setText("");
    check(rw->text() == QString::fromUtf8("Rw = —") && model->text() == I18n::tr("sp_weak_need_door"), "a door needs its mass");
    mass->setText("30");
    door->setText("13");
    check(model->text() == I18n::tr("sp_weak_need_area"), "a door larger than the wall is refused");
    door->setText("2");
    area->setText("");
    check(model->text() == I18n::tr("sp_weak_need_area") && speech->text().isEmpty(), "a door needs the wall area");
    area->setText("12.15");
    seal->setChecked(false);
    gap->setText("x");
    check(model->text() == I18n::tr("sp_weak_need_gap"), "a gap must be a number");
    gap->setText("50");
    const int both = value();
    check(both < withDoor, "door and gap add up");

    // 保存して開き直す
    Project q;
    q.acoustic().soundproof = p.acoustic().soundproof;
    SoundproofTab again(&q);
    check(again.findChild<QLabel *>("wallRw")->text() == rw->text() && again.findChild<QLineEdit *>("wallGap")->text() == "50"
              && again.findChild<QLineEdit *>("wallDoorMass")->text() == "30", "saved with the project");
    seal->setChecked(true);
    gap->setText("0");
    door->setText("0");
    mass->setText("");
    tab.findChild<QComboBox *>("speechScenario")->setCurrentIndex(0);
    check(value() == wall && OfdxIO::serialize(p) == file, "without door and gaps, the result and the file are as before");
    std::printf("%d failures\n", g_failures);
    return g_failures;
}
