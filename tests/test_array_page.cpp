// test_array_page.cpp — 音源モデリングのラインアレイ: 設定の保存、客席に沿ったレベルの表、傾きの設計、向きの自動算出。
#include "acoustics/core/AirAbsorption.h"
#include "acoustics/core/ArrayCoverage.h"
#include "core/Project.h"
#include "tabs/AcousticSourceTab.h"
#include "I18n.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryDir>
#include <cmath>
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
QByteArray bytes(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
double cell(const QTableWidget *t, int r, int c) { return t->item(r, c)->text().toDouble(); }
bool near(double a, double b, double tol) { return std::fabs(a - b) <= tol; }
} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    typedef AcousticOpts::LineArray L;
    QTemporaryDir dir;
    QString err;

    // ── 保存: 既定なら何も書かない。変えたら戻る ──
    Project p;
    const QString ofd = dir.filePath("a.ofd"), side = dir.filePath("a.ofdx");
    check(p.save(ofd, &err) && !bytes(side).contains("line_array"), "the defaults write no key");
    const QByteArray before = bytes(side);
    L s;
    s.elements = 8; s.spacing_m = 0.28; s.curve = 2; s.splay_deg = { 4, 1.5, 2 }; s.steerAuto = false; s.steer_deg = -3.5;
    s.near_m = 7; s.far_m = 42; s.uniform_dB = 4.5; s.gratingWarn = false; s.airCompensation = true; s.top_m = 9.5;
    s.earNear_m = 1.1; s.earFar_m = 6.2; s.temperature_C = 27; s.humidity_pct = 35; s.band = 5; s.subLayout = 1;
    s.subReverse = false; s.subDelay_ms = 5.25;
    p.acoustic().lineArray = s;
    Project q;
    check(p.save(ofd, &err) && q.load(ofd, &err) && q.acoustic().lineArray == s, "the settings survive a round trip");
    q.acoustic().lineArray = L();
    check(q.save(ofd, &err) && bytes(side) == before, "back to the defaults, the file is the same again");
    QByteArray bad = before;
    bad.insert(int(bad.indexOf("\"acoustic\": {")) + int(qstrlen("\"acoustic\": {")),
               "\"line_array\": { \"elements\": 100000, \"spacing_m\": 0, \"curve\": 9, \"humidity_pct\": 0, \"band\": 70 }, ");
    { QFile f(side); f.open(QIODevice::WriteOnly); f.write(bad); }
    check(q.load(ofd, &err) && q.acoustic().lineArray.elements == 128 && q.acoustic().lineArray.spacing_m == 0.01
              && q.acoustic().lineArray.curve == 3 && q.acoustic().lineArray.humidity_pct == 10 && q.acoustic().lineArray.band == 6
              && q.acoustic().lineArray.splay_deg == L().splay_deg,
          "values out of range are limited");

    // ── 画面 ──
    Project m;
    m.setActiveDomain(Domain::Acoustic);
    check(m.save(dir.filePath("m.ofd"), &err) && !m.isModified(), "a saved project to start from");
    AcousticSourceTab tab(&m);
    auto *cov = tab.findChild<QTableWidget *>("arrayCoverageTable"), *beam = tab.findChild<QTableWidget *>("arrayBeamTable");
    auto *elems = tab.findChild<QLineEdit *>("arrayElements"), *splay = tab.findChild<QLineEdit *>("arraySplay"),
         *steer = tab.findChild<QLineEdit *>("arraySteer");
    auto *curve = tab.findChild<QComboBox *>("arrayCurve");
    auto *fit = tab.findChild<QPushButton *>("arrayFit");
    auto *steerAuto = tab.findChild<QCheckBox *>("arraySteerAuto"), *airComp = tab.findChild<QCheckBox *>("arrayAir");
    auto *farEnd = tab.findChild<QDoubleSpinBox *>("arrayFar"), *uniform = tab.findChild<QDoubleSpinBox *>("arrayUniform");
    check(cov && beam && elems && splay && steer && curve && fit && steerAuto && airComp && farEnd && uniform, "the page is there");
    if (g_failures) return 1;
    check(m.acoustic().lineArray == L() && !m.isModified(), "opening the page changes nothing");
    check(cov->rowCount() == 7 && airComp->isEnabled(), "one row per band");

    // 表の数は、同じ設定を直接計算したものと一致する
    const auto expected = [&](int band, bool comp) {
        const L &a = m.acoustic().lineArray;
        acoustics::AudienceLine seats;
        seats.topHeight_m = a.top_m; seats.near_m = a.near_m; seats.far_m = a.far_m;
        seats.earNear_m = a.earNear_m; seats.earFar_m = a.earFar_m;
        acoustics::ArrayAir air;
        const std::vector<double> sp(a.splay_deg.constBegin(), a.splay_deg.constEnd());
        const auto els = acoustics::buildLineArray(a.elements, a.spacing_m, sp, a.steerAuto ? steer->text().toDouble() : a.steer_deg,
                                                   343.0);
        const double f = 125.0 * std::pow(2.0, band);
        return acoustics::audienceLevels(els, a.spacing_m, seats, air, f,
                                         comp ? acoustics::airCompensationDb(els, seats, air, f) : std::vector<double>());
    };
    bool same = true;
    for (int b = 0; b < 7; ++b)
        same &= near(cell(cov, b, 1), expected(b, false).spreadDb(), 0.051)
             && near(cell(cov, b, 2), expected(b, false).farMinusNearDb(), 0.051);
    check(same, "the table matches a direct calculation");
    const double far = std::sqrt(30.0 * 30.0 + 6.8 * 6.8);
    check(near(cell(cov, 6, 3), acoustics::air::absorptionDbPerM(8000, 20, 50) * far, 0.051), "air loss at the back seat");

    // 傾きの設計: 奥を向いた箱から手前を向いた箱まで
    fit->click();
    const QVector<double> made = m.acoustic().lineArray.splay_deg;
    check(made.size() == 12 && near(made[0], std::atan2(6.8, 30.0) * 180.0 / 3.14159265358979, 0.051), "the top box aims at the back");
    check(made[11] > 3.0 * made[2] && m.isModified(), "a J-curve opens up towards the bottom");
    steerAuto->setChecked(false);
    steer->setText("0");
    emit steer->editingFinished();
    const double jSpread = cell(cov, 4, 1);
    curve->setCurrentIndex(2);
    fit->click();
    const QVector<double> banana = m.acoustic().lineArray.splay_deg;
    check(near(banana[1], banana[11], 0.11) && cell(cov, 4, 1) > jSpread + 1.0, "a banana has equal angles and a wider spread");
    curve->setCurrentIndex(0);
    check(!fit->isEnabled(), "a straight array has nothing to fit");

    // 補償: 高音で奥が持ち上がり、最大の補償が表に出る
    curve->setCurrentIndex(1);
    fit->click();
    const double was = cell(cov, 6, 2);
    check(cov->item(6, 4)->text() == QString::fromUtf8("—"), "no boost is shown while the compensation is off");
    airComp->setChecked(true);
    check(cell(cov, 6, 4) > 1.0 && cell(cov, 6, 2) > was + 0.5, "the compensation lifts the back at 8 kHz");
    check(near(cell(cov, 6, 1), expected(6, true).spreadDb(), 0.051), "with the compensation too, the table matches");
    check(cell(cov, 0, 4) < 0.1, "and does next to nothing at 125 Hz");

    // 目標と範囲
    uniform->setValue(30.0);
    check(cov->item(4, 5)->text() == I18n::tr("asrc_cov_ok"), "a wide target is met");
    uniform->setValue(0.5);
    check(cov->item(4, 5)->text() == I18n::tr("asrc_cov_ng"), "a narrow one is not");
    farEnd->setValue(3.0);
    check(cov->rowCount() == 0, "a range that ends before it starts gives no numbers");
    farEnd->setValue(30.0);
    elems->setText("1000000000");
    emit elems->editingFinished();
    check(cov->rowCount() == 0 && m.acoustic().lineArray.elements == 12, "an impossible number of boxes is refused");

    // 別の設定を読むと画面が変わる
    m.acoustic().lineArray = s;
    m.touch();
    check(elems->text() == "8" && curve->currentIndex() == 2 && farEnd->value() == 42 && steer->text() == "-3.5"
              && cov->rowCount() == 7 && m.acoustic().lineArray == s,
          "the page follows the project");

    // 同じ設定で読み直しても計算し直さない (表の部品が作り直されない)。自動の向きは残る
    steerAuto->setChecked(true);
    emit m.loaded();
    const QString autoSteer = steer->text();
    const QTableWidgetItem *kept = cov->item(4, 1);
    emit m.loaded();
    check(cov->rowCount() == 7 && cov->item(4, 1) == kept && steer->text() == autoSteer && !autoSteer.isEmpty(),
          "reading the same settings again keeps the table");
    // 読めない値を打ったあとは、同じ設定でも画面を作り直す
    elems->setText("1000000000");
    emit elems->editingFinished();
    check(cov->rowCount() == 0, "a bad number clears the table");
    emit m.loaded();
    check(elems->text() == "8" && cov->rowCount() == 7 && steer->text() == autoSteer,
          "reading the settings again brings the page back");
    return g_failures ? 1 : 0;
}
