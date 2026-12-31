// test_impact_sound.cpp — 遮音タブ「床衝撃音」の素床 Ln,w の予測 (EN 12354-2 附属書 B)
//
// 式そのもの (core/ImpactSound) は selftest の `impact` で検査する。ここはタブが
// その値を表示するかを見る: 素床の欄が空なら RC スラブを予測し、木造は予測せず、
// 素床を入れればそちらが勝つ。
#include "core/ImpactSound.h"
#include "core/Project.h"
#include "tabs/SoundproofTab.h"

#include "I18n.h"
#include "acoustics/core/SoundInsulation.h"
#include "tabs/ImpactRatingPanel.h"

#include <QApplication>
#include <QComboBox>
#include <QLabel>
#include <QFile>
#include <QJsonObject>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryDir>

#include <cmath>
#include <cstdio>

using namespace ofd;

static int g_checks = 0, g_fail = 0;
static void check(bool ok, const char *what)
{
    ++g_checks;
    if (!ok) {
        ++g_fail;
        std::printf("FAIL: %s\n", what);
    }
}

static void testTab()
{
    // タブ: 素床の値が空なら RC 150 mm の予測からカーペット (ΔLw 25) を引いた値、
    // 木造は予測しない、素床を入れればそちらが勝つ
    Project p;
    SoundproofTab tab(&p);
    QLabel *badge = nullptr;
    for (QLabel *l : tab.findChildren<QLabel *>())
        // 計算の説明も "Ln,w = " で始まるので、短いバッジだけを拾う
        if (l->text().startsWith(QStringLiteral("Ln,w = ")) && l->text().size() < 24) badge = l;
    check(badge && badge->text() == I18n::tr("sp_floor_lnw_fmt").arg(QStringLiteral("50.2")),
          "impact: the tab predicts the RC 150 mm slab when the bare value is empty");
    QComboBox *base = nullptr;
    for (QComboBox *c : tab.findChildren<QComboBox *>())
        if (c->count() == 3 && c->itemText(2) == I18n::tr("sp_base_wood")) base = c;
    QLineEdit *bare = nullptr;   // 床ページの素床の欄は床下地のコンボと同じ節にある
    for (QLineEdit *e : tab.findChildren<QLineEdit *>())
        if (!bare && base && base->parentWidget()->isAncestorOf(e)) bare = e;
    check(base != nullptr, "impact: structural floor combo found");
    if (base && badge) {
        base->setCurrentIndex(1);
        check(badge->text() == I18n::tr("sp_floor_lnw_fmt").arg(QStringLiteral("45.8")),
              "impact: RC 200 mm follows the structural floor");
        base->setCurrentIndex(2);
        check(badge->text() == I18n::tr("sp_floor_lnw_none"),
              "impact: no prediction for a timber floor");
    }
    check(bare != nullptr, "impact: bare-floor field found");
    if (bare && badge) {
        bare->setText(QStringLiteral("78"));
        check(badge->text() == I18n::tr("sp_floor_lnw_fmt").arg(QStringLiteral("53.0")),
              "impact: an entered bare-floor value wins over the prediction");
    }
}

// 測定値からの単一数値
static void testRating()
{
    namespace ins = acoustics::insulation;
    double L[ins::kNumBands];
    bool ok = false;
    // 全帯域 60 dB。曲線 62..42 を s ずらす: 超過の合計が 32 dB 以下になる最小の s。
    // s = 3 で 1kHz 以上の 6 帯域が 0 + 3 + 6 + 9 + 12 + 15 = 45、s = 6 で 0 + 3 + 6 + 9 + 12 = 30 (5 帯域)、
    // s = 5 で 1 + 4 + 7 + 10 + 13 = 35 → Ln,w = 66。1 帯域 8 dB までなら 3150 Hz が 18 − s ≦ 8 → s = 10 → IIC = 40
    for (double &x : L) x = 60;
    const ins::RatingResult w = ins::weightedImpact(L), i = ins::impactInsulationClass(L);
    check(w.valid && w.value == 66 && std::fabs(w.sumDeficiency - 30) < 1e-9, "rating: flat spectrum, Ln,w by hand");
    check(i.valid && i.value == 40 && i.maxDeficiency == 8, "rating: flat spectrum, IIC is set by the 8 dB rule");
    // CI: 15 帯域の和は 60 + 10 log 15 = 71.76、18 帯域は 72.55
    check(ins::impactAdaptation(L, false, 66, &ok) == 57 - 66 && ok, "rating: CI by hand");
    check(ins::impactAdaptation(L, true, 66, &ok) == 58 - 66 && ok, "rating: CI from 50 Hz by hand");
    L[ins::kIsoFirst + 15] = 200;
    check(ins::impactAdaptation(L, false, 66, &ok) == -9, "rating: 3150 Hz does not enter CI");
    // 8 dB の制限が効かなければ IIC = 110 − Ln,w
    for (int b = 0; b < 16; ++b) L[ins::kIsoFirst + b] = ins::impactReference(b) + 7;
    check(ins::weightedImpact(L).value == 65 && ins::impactInsulationClass(L).value == 45, "rating: IIC = 110 - Ln,w without the 8 dB rule");
    L[ins::kIsoFirst + 4] = std::nan("");
    check(!ins::impactInsulationClass(L).valid, "rating: a missing band is refused");
    ins::impactAdaptation(L, false, 65, &ok);
    check(!ok, "rating: CI refuses a missing band too");

    // 画面
    Project p;
    SoundproofTab tab(&p);
    auto *panel = tab.findChild<ImpactRatingPanel *>();
    auto *t = panel->findChild<QTableWidget *>("imrLevels");
    auto *res = panel->findChild<QLabel *>("imrResult");
    auto *use = panel->findChild<QPushButton *>("imrUse");
    check(res->text() == I18n::tr("imr_empty") && !use->isEnabled() && t->columnCount() == 19, "panel: empty at first");
    QTemporaryDir dir;
    const auto file = [&](const char *text) {
        QFile f(dir.filePath("m.csv"));
        f.open(QIODevice::WriteOnly);
        f.write(text);
        return dir.filePath("m.csv");
    };
    QByteArray rows = "Hz,dB\r\n";
    for (int b = 3; b < 21; ++b) rows += QByteArray::number(ins::kThirdOctaveHz[b]) + ", 60\r\n";
    check(panel->loadFile(file(rows)) && res->text() == I18n::tr("imr_res").arg(66).arg(-9).arg(40) && use->isEnabled(),
          "panel: a file from 100 Hz gives the three numbers and no CI from 50 Hz");
    for (int b = 0; b < 3; ++b) t->item(0, b)->setText("60");
    check(res->text().endsWith(I18n::tr("imr_res50").arg(-8)), "panel: typing the low bands adds CI from 50 Hz");
    use->click();
    bool shown = false;   // 素床 66 − カーペット 25
    for (QLabel *l : tab.findChildren<QLabel *>()) shown = shown || l->text() == I18n::tr("sp_floor_lnw_fmt").arg("41.0");
    check(shown, "panel: the result becomes the bare floor");
    t->item(0, 7)->setText("x");
    check(res->text() == I18n::tr("imr_missing").arg("250") && !use->isEnabled(), "panel: the missing band is named");
    check(!panel->loadFile(file("nothing\n")) && t->item(0, 8)->text() == "60", "panel: an unreadable file changes nothing");
    t->item(0, 7)->setText("60");

    // 床仕上げと天井。平らな 60 dB は Ln,w 66 (上で手計算)。ΔL も ΔLd も平らなら、その分だけ下がる
    auto *after = panel->findChild<QLabel *>("imrAfter");
    const QString flat66 = res->text();
    check(after->text().isEmpty(), "after: nothing without reductions");
    const auto fill = [](const char *x) { QStringList c; for (int b = 0; b < 19; ++b) c << x; return c; };
    panel->setLevels(fill("12"), ImpactRatingPanel::Covering);
    const auto want = [](int lnw, int iic, int fall) {
        return I18n::tr("imr_after") + I18n::tr("imr_res").arg(lnw).arg(-9).arg(iic) + I18n::tr("imr_res50").arg(-8)
               + I18n::tr(fall < 0 ? "imr_after_worse" : "imr_after_gain").arg(std::abs(fall)) + I18n::tr("imr_after_flank");
    };
    check(after->text() == want(54, 52, 12), "after: the covering");
    panel->setLevels(fill("5"), ImpactRatingPanel::Ceiling);
    check(after->text() == want(49, 57, 17), "after: the covering and the ceiling");
    panel->setLevels(fill(""), ImpactRatingPanel::Covering);
    panel->setLevels(fill("-3"), ImpactRatingPanel::Ceiling);
    check(after->text() == want(69, 37, -3), "after: a ceiling that makes it worse");
    check(res->text() == flat66, "after: the measured result stays");
    t->item(2, 9)->setText("");
    check(after->text() == I18n::tr("imr_after_missing").arg("400"), "after: a band without a reduction is named, not taken as 0");
    t->item(2, 9)->setText("-3");
    t->item(2, 0)->setText("");
    check(!after->text().contains("50-2500") && after->text().contains("69"), "after: no CI from 50 Hz without the low bands");
    panel->setLevels(fill(""), ImpactRatingPanel::Ceiling);

    // 読み込みと保存
    check(panel->loadFile(file(rows), ImpactRatingPanel::Ceiling) && t->item(2, 5)->text() == "60" && t->item(0, 5)->text() == "60"
              && t->item(1, 5)->text().isEmpty(), "after: a file goes to the chosen row only");
    const QJsonObject floor = p.acoustic().soundproof.value("floor").toObject();
    check(floor.contains("ceiling_dB") && !floor.contains("covering_dB"), "after: the ceiling row is saved, the empty one is not");
    Project q;
    SoundproofTab tab2(&q);
    q.acoustic().soundproof = p.acoustic().soundproof;
    emit q.loaded();
    check(tab2.findChild<ImpactRatingPanel *>()->levels(ImpactRatingPanel::Ceiling) == panel->levels(ImpactRatingPanel::Ceiling),
          "after: the ceiling row comes back");
    // 読めない値は、ほかの行を直しても残る
    q.acoustic().soundproof = { { "floor", QJsonObject{ { "ceiling_dB", 7 } } } };
    emit q.loaded();
    tab2.findChild<QTableWidget *>("imrLevels")->item(0, 4)->setText("61");
    check(q.acoustic().soundproof.value("floor").toObject().value("ceiling_dB") == QJsonValue(7), "after: an unreadable row is kept");
}

// 天井と衝撃源の選択
static void testChoices()
{
    Project p;
    SoundproofTab tab(&p);
    QComboBox *ceil = nullptr, *src = nullptr;
    for (QComboBox *c : tab.findChildren<QComboBox *>()) {
        if (c->itemText(0) == I18n::tr("sp_ceil_direct")) ceil = c;
        if (c->itemText(0) == I18n::tr("sp_imp_tap")) src = c;
    }
    const auto shows = [&](const QString &part) {
        for (QLabel *l : tab.findChildren<QLabel *>()) if (l->text().contains(part)) return true;
        return false;
    };
    check(ceil && src && shows("Ln,w = 50.2 dB") && !shows(I18n::tr("sp_floor_no_ceil")), "choices: the default is as before");
    ceil->setCurrentIndex(1);
    check(shows("Ln,w = 50.2 dB") && shows(I18n::tr("sp_floor_no_ceil")), "choices: a ceiling is said to be left out");
    src->setCurrentIndex(1);
    check(!shows("Ln,w = 50.2 dB") && shows(I18n::tr("sp_floor_other_src").arg(I18n::tr("sp_imp_ball"))),
          "choices: no Ln,w for a rubber ball");
    src->setCurrentIndex(0);
    check(shows("Ln,w = 50.2 dB"), "choices: back to the tapping machine");
}

// 現場の値: L'n,w = Ln,w + K、L'nT,w = L'n,w − 10 log(0.032 V)
static void testSite()
{
    Project p;
    SoundproofTab tab(&p);
    auto *k = tab.findChild<QLineEdit *>("floorK"), *vol = tab.findChild<QLineEdit *>("floorVolume");
    auto *site = tab.findChild<QLabel *>("floorSite");
    check(k && vol && site && site->isHidden() && site->text().isEmpty(), "site: nothing by default");
    // 既定の Ln,w は 50.2 (testTab)。31.25 m³ で 0.032 V = 1、62.5 m³ で 3.0 dB 下がる
    k->setText("2");
    check(site->text() == I18n::tr("sp_floor_site").arg("52.2") && !site->isHidden(), "site: K is added");
    vol->setText("31.25");
    check(site->text() == I18n::tr("sp_floor_site").arg("52.2") + I18n::tr("sp_floor_site_t").arg("52.2", "31.25"), "site: both levels agree at 31.25 m3");
    vol->setText("62.5");
    check(site->text().endsWith(I18n::tr("sp_floor_site_t").arg("49.2", "62.5")), "site: twice the volume, 3 dB less");
    // 定義から: 受音室の実測値 L、残響時間 T。L'n = L + 10 log(A/10)、A = 0.16 V/T。L'nT = L − 10 log(T/0.5)
    const double L = 60, T = 0.8, V = 40;
    check(std::fabs(impact::standardizedLevel(L + 10 * std::log10(0.16 * V / T / 10), V) - (L - 10 * std::log10(T / 0.5))) < 1e-12,
          "site: the two definitions meet");
    const QJsonObject floor = p.acoustic().soundproof.value("floor").toObject();
    check(floor.contains("flanking_K_dB") && floor.contains("receiving_volume_m3"), "site: saved");
    Project q;
    SoundproofTab tab2(&q);
    q.acoustic().soundproof = p.acoustic().soundproof;
    emit q.loaded();
    check(tab2.findChild<QLabel *>("floorSite")->text() == site->text(), "site: comes back");
    vol->setText("0");
    check(site->text().contains("52.2") && site->text().endsWith(I18n::tr("sp_floor_site_bad_v")), "site: a volume of zero is refused");
    vol->setText("30");
    for (const char *bad : { "-1", "x", "nan" }) {
        k->setText(bad);
        check(site->text() == I18n::tr("sp_floor_site_bad_k"), "site: a K that cannot be used is refused");
    }
    k->setText("");
    check(site->text() == I18n::tr("sp_floor_site_need_k"), "site: no level on site without K");
    k->setText("0");
    for (QComboBox *c : tab.findChildren<QComboBox *>()) if (c->itemText(0) == I18n::tr("sp_imp_tap")) c->setCurrentIndex(1);
    check(site->text().isEmpty() && site->isHidden(), "site: nothing without Ln,w");
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    testTab();
    testRating();
    testChoices();
    testSite();
    std::printf("impact_sound: %d checks, %d failures\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
