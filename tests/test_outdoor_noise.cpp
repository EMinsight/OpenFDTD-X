// test_outdoor_noise.cpp — 屋外騒音タブの伝搬項 (A_atm / A_gr / C_met) の配線
//
// 式そのもの (acoustics/core/EnvironmentalNoise) は selftest の
// `environmental-noise` で ISO 9613-2 の表・手計算と突き合わせる。ここはタブの
// チェックが予測に効き、結果の内訳と予測値が整合するかを見る。
#include "core/Project.h"
#include "tabs/OutdoorNoiseTab.h"

#include "I18n.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QRegularExpression>
#include <QTableWidget>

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

struct Pred { bool ok = false; double L = 0, div = 0, bar = 0, atm = 0, gr = 0, met = 0, misc = 0; };

// 「受音点 … 予測 X dB (A_div = …, A_bar = …, A_atm = …, A_gr = …, C_met = …, A_misc = …)」を読む
static Pred readPred(OutdoorNoiseTab &tab)
{
    static const QRegularExpression re(
        QStringLiteral("([-0-9.]+) dB +\\(A_div = ([-0-9.]+) dB, A_bar = ([-0-9.]+) dB, "
                       "A_atm = ([-0-9.]+) dB, A_gr = ([-0-9.]+) dB, C_met = ([-0-9.]+) dB, "
                       "A_misc = ([-0-9.]+) dB\\)"));
    for (QLabel *l : tab.findChildren<QLabel *>()) {
        const QRegularExpressionMatch m = re.match(l->text());
        if (!m.hasMatch()) continue;
        Pred p;
        p.ok = true;
        p.L = m.captured(1).toDouble();
        p.div = m.captured(2).toDouble();
        p.bar = m.captured(3).toDouble();
        p.atm = m.captured(4).toDouble();
        p.gr = m.captured(5).toDouble();
        p.met = m.captured(6).toDouble();
        p.misc = m.captured(7).toDouble();
        return p;
    }
    return Pred();
}

static QCheckBox *box(OutdoorNoiseTab &tab, const char *key)
{
    for (QCheckBox *c : tab.findChildren<QCheckBox *>())
        if (c->text() == I18n::tr(key)) return c;
    return nullptr;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Project p;
    OutdoorNoiseTab tab(&p);
    QCheckBox *atm = box(tab, "onz_a_atm"), *gr = box(tab, "onz_a_gr"),
              *met = box(tab, "onz_c_met"), *bar = box(tab, "onz_a_bar");
    check(atm && gr && met && bar, "outdoor tab: the propagation checks exist");
    if (!(atm && gr && met && bar)) return 1;
    bar->setChecked(false);   // 障壁なし: 各項がそのまま予測から引かれる

    const Pred a = readPred(tab);
    check(a.ok, "outdoor tab: the prediction shows the term breakdown");
    check(atm->isChecked() && a.atm > 0.0 && gr->isChecked() && a.gr > 0.0,
          "outdoor tab: A_atm and A_gr are on by default and non-zero at 25 m");
    check(!met->isChecked() && a.met == 0.0, "outdoor tab: C_met is off by default");

    gr->setChecked(false);
    const Pred b = readPred(tab);
    check(b.ok && b.gr == 0.0 && std::fabs((b.L - a.L) - a.gr) <= 0.11,
          "outdoor tab: switching A_gr off raises the level by A_gr");
    atm->setChecked(false);
    const Pred c = readPred(tab);
    check(c.ok && c.atm == 0.0 && std::fabs((c.L - b.L) - b.atm) <= 0.11,
          "outdoor tab: switching A_atm off raises the level by A_atm");

    // C_met: C_0 を入れて ON にすると予測がその分下がる
    QLineEdit *c0 = tab.findChild<QLineEdit *>(QStringLiteral("onz_c0"));
    check(c0 && !c0->isEnabled(), "outdoor tab: the C_0 input is disabled while C_met is off");
    met->setChecked(true);
    const Pred d = readPred(tab);
    check(c0 && c0->isEnabled() && d.ok && d.met > 0.0
              && std::fabs((c.L - d.L) - d.met) <= 0.11,
          "outdoor tab: C_met lowers the level by C_met");
    if (c0) c0->setText(QStringLiteral("0"));
    const Pred e = readPred(tab);
    check(e.ok && e.met == 0.0 && std::fabs(e.L - c.L) <= 0.051,
          "outdoor tab: C_0 = 0 gives no meteorological correction");

    // A_misc: 植栽 100 m (評価周波数 500 Hz → 0.05 dB/m で 5 dB) + 住宅群 B 30%・50 m (1.5 dB)
    QCheckBox *misc = box(tab, "onz_a_misc");
    QLineEdit *fol = tab.findChild<QLineEdit *>(QStringLiteral("onz_fol"));
    QLineEdit *hb = tab.findChild<QLineEdit *>(QStringLiteral("onz_hous_b"));
    QLineEdit *hd = tab.findChild<QLineEdit *>(QStringLiteral("onz_hous_d"));
    check(misc && fol && hb && hd && !misc->isChecked() && !fol->isEnabled(),
          "outdoor tab: A_misc is off by default and its inputs are disabled");
    if (misc && fol && hb && hd) {
        fol->setText(QStringLiteral("100"));
        hb->setText(QStringLiteral("30"));
        hd->setText(QStringLiteral("50"));
        check(readPred(tab).misc == 0.0, "outdoor tab: A_misc inputs do nothing while off");
        misc->setChecked(true);
        const Pred f = readPred(tab);
        check(fol->isEnabled() && f.ok && std::fabs(f.misc - 6.5) <= 0.051
                  && std::fabs((e.L - f.L) - 6.5) <= 0.11,
              "outdoor tab: A_misc = foliage 5 dB + housing 1.5 dB lowers the level");
    }

    // 空気の条件・地面の一般法・帯域ごとの計算
    auto edit = [&](const char *n) { return tab.findChild<QLineEdit *>(QString::fromUtf8(n)); };
    QLineEdit *temp = edit("onz_air_temp"), *rh = edit("onz_air_rh"), *g = edit("onz_gr_g"),
              *levels = edit("onz_spec_db");
    auto *method = tab.findChild<QComboBox *>(QStringLiteral("onz_gr_method"));
    auto *spec = tab.findChild<QCheckBox *>(QStringLiteral("onz_spec"));
    auto *bands = tab.findChild<QTableWidget *>(QStringLiteral("onz_prop_bands"));
    check(temp && rh && g && levels && method && spec && bands,
          "outdoor tab: the band inputs exist");
    if (temp && rh && g && levels && method && spec && bands) {
        misc->setChecked(false);
        met->setChecked(false);
        const Pred base = readPred(tab);
        auto cell = [&](int r, int c) { return bands->item(r, c)->text(); };
        // ISO 9613-2 表 2: 20 ℃ 70 % は 500 Hz 2.8、8 kHz 76.6 dB/km。10 ℃ 70 % は 1.9 / 117
        check(bands->rowCount() == 8 && cell(3, 0) == "500" && cell(3, 1) == "2.8"
                  && cell(3, 2) == QStringLiteral("—") && cell(3, 5) == QStringLiteral("—"),
              "outdoor tab: the band table lists the ISO coefficients");
        check(!temp->isEnabled() && !rh->isEnabled(), "outdoor tab: air inputs follow A_atm");
        atm->setChecked(true);
        const double at20 = cell(7, 2).toDouble();
        temp->setText(QStringLiteral("10"));
        check(temp->isEnabled() && cell(3, 1) == "1.9" && cell(7, 2).toDouble() > 1.3 * at20,
              "outdoor tab: the air temperature reaches the calculation");
        rh->setText(QStringLiteral("120"));
        check(!readPred(tab).ok, "outdoor tab: an impossible humidity is refused");
        rh->setText(QStringLiteral("70"));
        temp->setText(QStringLiteral("20"));
        atm->setChecked(false);

        // 一般法: 遠くの硬い地面は反射で大きくなり (負の A_gr)、柔らかい地面は 500 Hz で減る
        gr->setChecked(true);
        check(method->isEnabled() && !g->isEnabled(), "outdoor tab: G is for the general method");
        method->setCurrentIndex(1);
        QLineEdit *dist = nullptr;
        for (QLineEdit *e2 : tab.findChildren<QLineEdit *>())
            if (e2->text() == QLatin1String("25")) dist = e2;
        check(dist != nullptr, "outdoor tab: the receiver distance is found");
        if (dist) {
            const double before = base.L;
            dist->setText(QStringLiteral("200"));
            g->setText(QStringLiteral("0"));
            const Pred hard = readPred(tab);
            check(g->isEnabled() && hard.ok && hard.gr < -2.0 && cell(0, 3).toDouble() < -2.0,
                  "outdoor tab: hard ground raises the level");
            g->setText(QStringLiteral("1"));
            const Pred soft = readPred(tab);
            check(soft.ok && soft.gr > 5.0 && std::fabs((hard.L - soft.L) - (soft.gr - hard.gr)) <= 0.21,
                  "outdoor tab: porous ground lowers it at 500 Hz");
            g->setText(QStringLiteral("1.2"));
            check(!readPred(tab).ok, "outdoor tab: G above 1 is refused");
            g->setText(QStringLiteral("0.5"));

            // オクターブ帯域ごと
            atm->setChecked(true);
            const Pred one = readPred(tab);
            check(!levels->isEnabled(), "outdoor tab: the band calculation is off by default");
            spec->setChecked(true);
            const Pred pink = readPred(tab);
            levels->setText(QStringLiteral("20, 15, 10, 5, 0, -5, -10, -15"));
            const Pred lowPitched = readPred(tab);
            check(levels->isEnabled() && pink.ok && lowPitched.ok && pink.L != one.L
                      && lowPitched.atm < pink.atm
                      && cell(7, 5).toDouble() < cell(3, 5).toDouble(),
                  "outdoor tab: the band levels reach the prediction");
            levels->setText(QStringLiteral("1 2 3"));
            check(!readPred(tab).ok, "outdoor tab: a wrong number of bands is refused");
            levels->setText(QStringLiteral("0 0 0 0 0 0 0 0"));
            spec->setChecked(false);
            check(readPred(tab).L == one.L, "outdoor tab: turning the bands off restores the result");
            dist->setText(QStringLiteral("25"));
            method->setCurrentIndex(0);
            gr->setChecked(false);
            atm->setChecked(false);
            check(readPred(tab).L == before, "outdoor tab: the original result comes back");
        }
    }

    std::printf("outdoor_noise: %d checks, %d failures\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
