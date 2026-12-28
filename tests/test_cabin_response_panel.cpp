// test_cabin_response_panel.cpp — 車内音響タブの「車室の周波数応答」。
// 表の値と内装のチェックが計算に届くこと、値が acoustics/core/CavityResponse と合うことを見る。
#include "acoustics/core/CavityResponse.h"
#include "acoustics/core/RoomModes.h"
#include "core/Project.h"
#include "tabs/CabinAcousticsTab.h"
#include "I18n.h"

#include <QApplication>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QTableWidget>
#include <cmath>
#include <cstdio>

using namespace ofd;
namespace cv = ofd::acoustics::cavity;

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
    CabinAcousticsTab tab(&p);
    auto *peaks = tab.findChild<QTableWidget *>("cfr_peaks");
    auto *trim = tab.findChild<QTableWidget *>("cfr_trim");
    auto *said = tab.findChild<QLabel *>("cfr_summary");
    auto *length = tab.findChild<QLineEdit *>("cab_dim_l");
    auto *top = tab.findChild<QLineEdit *>("cab_fmax");
    const auto box = [&](const char *name) { return tab.findChild<QCheckBox *>(name); };
    const auto spin = [&](const char *name) { return tab.findChild<QDoubleSpinBox *>(name); };
    const auto num = [&](int r, int c) { return peaks->item(r, c)->text().toDouble(); };
    const double c = acoustics::roommodes::soundSpeed(20.0), pi = 3.14159265358979323846;

    // 表の値から自分で組んだ条件と、いちばん高い山の値が合う
    const double src[3] = { 0.10, 0.70, 0.20 }, ear[3] = { 1.20, 1.05, 0.95 };
    const auto between = [](double f, double lo, double hi, double a, double b) { return a + (b - a) * std::log(f / lo) / std::log(hi / lo); };
    const auto expect = [&](double f, bool roof, bool floor, bool door, bool seat) {
        const double bare = cv::admittance(0.02);      // どの山も 125〜250 Hz にある
        cv::Box b = { { 2.40, 1.45, 1.15 }, { { bare, bare }, { bare, bare }, { bare, bare } } };
        if (door) b.admittance[1][0] = b.admittance[1][1] = cv::admittance(between(f, 125, 250, 0.10, 0.20));
        if (floor) b.admittance[2][0] = cv::admittance(between(f, 125, 250, 0.08, 0.25));
        if (roof) b.admittance[2][1] = cv::admittance(between(f, 125, 250, 0.10, 0.25));
        if (seat) b.admittance[2][0] += cv::admittance(between(f, 125, 250, 0.40, 0.80) / (2.40 * 1.45));
        return 20.0 * std::log10(std::abs(cv::response(b, 2.0 * pi * f / c, src, ear)));
    };
    const double first = num(0, 0), high = num(0, 1);
    // 表の周波数は 0.1 Hz に丸めてある。20 Hz からの刻みに戻す
    const auto exact = [](double f) { return 20.0 + 0.375 * std::round((f - 20.0) / 0.375); };
    check(peaks->rowCount() >= 3 && first > 125 && first < 250 && high >= num(1, 1), "peaks from the highest");
    check(std::fabs(high - expect(exact(first), true, true, true, true)) < 0.06, "the level is that of the box with the trim");
    check(std::fabs(num(0, 2) - (expect(exact(first), false, false, false, false) - high)) < 0.12, "compared with bare walls");
    check(said->text().contains(I18n::tr("cfr_no_boom")), "no booming peak in a short cabin");
    // 内装のチェック 1 つずつ
    const struct { const char *name; bool roof, floor, door, seat; } one[4] = {
        { "cab_abs_roof", false, true, true, true }, { "cab_abs_carpet", true, false, true, true },
        { "cab_abs_door", true, true, false, true }, { "cab_abs_seat", true, true, true, false } };
    for (const auto &q : one) {
        box(q.name)->setChecked(false);
        check(std::fabs(num(0, 1) - high) > 0.05 && std::fabs(num(0, 1) - expect(exact(num(0, 0)), q.roof, q.floor, q.door, q.seat)) < 0.06, q.name);
        box(q.name)->setChecked(true);
    }
    for (const auto &q : one) box(q.name)->setChecked(false);
    check(num(0, 2) == 0.0 && num(0, 1) > high + 5, "without any trim both are the same");
    const double hard = num(0, 1);
    spin("cfr_bare")->setValue(0.10);
    check(num(0, 1) < hard - 3, "the bare walls absorb");
    spin("cfr_bare")->setValue(0.02);
    for (const auto &q : one) box(q.name)->setChecked(true);
    check(num(0, 1) == high, "back to the start");

    // 入力の誤りと、直したあと
    trim->item(0, 2)->setText("1.2");
    check(peaks->rowCount() == 0 && said->text() == I18n::tr("cfr_numbers"), "a coefficient above 1");
    trim->item(0, 2)->setText("abc");
    check(said->text() == I18n::tr("cfr_numbers"), "not a number");
    trim->item(0, 2)->setText("0.10");
    trim->item(3, 2)->setText("1.5");
    check(peaks->rowCount() > 0 && num(0, 1) < high, "an area may exceed 1");
    trim->item(3, 2)->setText("0.40");
    spin("cfr_ear0")->setValue(2.5);
    check(peaks->rowCount() == 0 && said->text() == I18n::tr("cfr_place"), "the ear is outside");
    spin("cfr_ear0")->setValue(0.2);
    spin("cfr_ear1")->setValue(0.7);
    spin("cfr_ear2")->setValue(0.3);
    check(said->text() == I18n::tr("cfr_place"), "too close to the source");
    spin("cfr_ear0")->setValue(1.2);
    spin("cfr_ear1")->setValue(1.05);
    spin("cfr_ear2")->setValue(0.95);
    length->setText("0");
    check(said->text() == I18n::tr("cfr_bad"), "a size of zero");
    // 長い車室: 最低次のモード 57 Hz がこもり音の帯域に来る
    length->setText("3.0");
    check(said->text().contains(I18n::tr("cfr_boom").section("%2", 1)) && said->text().contains("57 Hz"), "a booming peak");
    length->setText("2.40");
    top->setText("120");
    check(peaks->rowCount() >= 1 && num(0, 0) <= 120, "the upper frequency is respected");
    std::printf("cabin_response_panel: %d failures\n", g_failures);
    return g_failures ? 1 : 0;
}
