// test_transfer_path_panel.cpp — 車内音響タブの伝達経路解析: CSV の読み込みと表。
#include "core/Project.h"
#include "tabs/CabinAcousticsTab.h"
#include "tabs/TransferPathPanel.h"
#include "I18n.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QTableWidget>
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
    CabinAcousticsTab tab(&p);
    auto *panel = tab.findChild<TransferPathPanel *>();
    auto *table = panel->findChild<QTableWidget *>("tpp_table");
    auto *line = panel->findChild<QComboBox *>("tpp_line");
    auto *a = panel->findChild<QCheckBox *>("tpp_a");
    auto *said = panel->findChild<QLabel *>("tpp_summary");
    const auto cell = [&](int r, int c) { return table->item(r, c)->text(); };
    const auto error = [&](const char *key, const QString &text) { return said->text() == text && !text.isEmpty() && I18n::tr(key) != QLatin1String(key); };

    // 100 Hz: 右 = 0.03 Pa、左 = 0.04 Pa (90° 進み)、吊り = 0.01 Pa (180°)。合成は √(0.02² + 0.04²)
    // 200 Hz: 右だけが 0.02 Pa
    const QString csv = QString::fromUtf8("経路,周波数,H,位相,F,位相\r\n# 注釈\r\n"
                                          "右,100,0.01,0,3,0\r\n左,100,0.02,60,2,30\r\n吊り,100,0.005,-90,2,-90\r\n\r\n"
                                          "右;200;0.01;10;2;0\r\n左\t200\t0\t0\t2\t0\r\n吊り,200,0.005,0,0,0\r\n");
    check(panel->load(QString(QChar(0xFEFF)) + csv), "the CSV is read");
    check(line->count() == 3 && line->itemText(1) == "100 Hz" && table->rowCount() == 3, "two frequencies and three paths");
    line->setCurrentIndex(1);
    const auto dB = [](double pa) { return QString::number(20 * std::log10(pa / 2e-5), 'f', 1); };
    check(cell(0, 0) == QString::fromUtf8("左") && cell(1, 0) == QString::fromUtf8("右") && cell(2, 0) == QString::fromUtf8("吊り"), "sorted by the effect of cutting");
    check(cell(0, 1) == dB(0.04) + " dB" && cell(1, 1) == dB(0.03) + " dB" && cell(2, 1) == dB(0.01) + " dB", "the level of each path");
    check(cell(0, 2) == "80.0" && cell(1, 2) == "30.0" && cell(2, 2) == "-10.0", "shares");
    check(cell(0, 3) == "-7.0" && cell(1, 3) == "-0.7" && cell(2, 3) == "1.0", "changes when cut");
    check(said->text() == I18n::tr("tpp_sum").arg(dB(std::sqrt(2e-3)), "dB", QString::fromUtf8("左"), "7.0") + " "
                              + I18n::tr("tpp_louder").arg(QString::fromUtf8("吊り")), "the summary");
    line->setCurrentIndex(2);
    check(said->text() == I18n::tr("tpp_sum_only").arg(dB(0.02), "dB", QString::fromUtf8("右")) && cell(2, 1).startsWith(QString::fromUtf8("—")), "one path alone");
    line->setCurrentIndex(0);
    check(cell(0, 1) == dB(0.04) + " dB" && said->text().contains(dB(std::sqrt(2e-3 + 4e-4))), "the sum over the frequencies");
    a->setChecked(true);
    line->setCurrentIndex(1);
    check(cell(0, 1) == QString::number(20 * std::log10(0.04 / 2e-5) - 19.15, 'f', 1) + " dB(A)" && cell(0, 2) == "80.0", "A-weighting at 100 Hz");
    a->setChecked(false);

    // 見出しの無い CSV の先頭に付いた BOM を、経路の名前に含めない
    check(panel->load(QString(QChar(0xFEFF)) + "a,100,1,0,1,0\na,200,1,0,1,0\n") && table->rowCount() == 1 && cell(0, 0) == "a", "a BOM before the first name");
    panel->load(csv);

    // 誤りは行番号つきで知らせ、前のデータを残す
    const QString before = cell(0, 1);
    check(!panel->load("a,100,1,0,1\n") && error("tpp_e_cols", I18n::tr("tpp_e_cols").arg(1)), "five columns");
    check(!panel->load("a,100,1,0,1,0\n\nb,x,1,0,1,0\n") && error("tpp_e_num", I18n::tr("tpp_e_num").arg(3)), "a heading in the middle");
    check(!panel->load("a,100,1,zero,1,0\n") && error("tpp_e_num", I18n::tr("tpp_e_num").arg(1)), "a bad value in the first line");
    check(!panel->load("a,100,-1,0,1,0\n") && !panel->load("a,0,1,0,1,0\n") && !panel->load(",100,1,0,1,0\n") && !panel->load("a,100,1,0,nan,0\n"), "values out of range");
    check(!panel->load("a,100,1,0,1,0\na,100.0,1,0,1,0\n") && error("tpp_e_dup", I18n::tr("tpp_e_dup").arg("2", "a", "100")), "a repeated line");
    check(!panel->load("a,100,1,0,1,0\na,200,1,0,1,0\nb,100,1,0,1,0\n") && error("tpp_e_miss", I18n::tr("tpp_e_miss").arg("b", "200")), "a missing frequency");
    check(!panel->load("\n# x\n") && error("tpp_e_empty", I18n::tr("tpp_e_empty")), "nothing in it");
    check(table->rowCount() == 3 && cell(0, 1) == before, "the previous data stay");
    check(panel->load(TransferPathPanel::example()) && table->rowCount() == 3 && line->count() == 9, "the example can be read");
    std::printf("transfer_path_panel: %d failures\n", g_failures);
    return g_failures ? 1 : 0;
}
