// test_facade_noise.cpp — 外壁・窓の周波数ごとの計算 (acoustics/core/FacadeNoise, tabs/SoundproofTab)
#include "I18n.h"
#include "acoustics/core/FacadeNoise.h"
#include "acoustics/core/BandGain.h"
#include "acoustics/qt/QtAcousticAdapter.h"
#include "core/Project.h"
#include "io/OfdIO.h"
#include "tabs/OutdoorNoiseTab.h"
#include "tabs/ReceivedSoundPanel.h"
#include "tabs/SoundproofTab.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QElapsedTimer>
#include <QLabel>
#include <QLineEdit>
#include <QRegularExpression>
#include <QPushButton>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTemporaryDir>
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
bool near(double a, double b, double tol) { return std::fabs(a - b) <= tol; }
} // namespace

int main(int argc, char **argv)
{
    const std::vector<double> flat(ins::kNumBands, 30.0), open(ins::kNumBands, 0.0);
    const std::vector<double> road = ins::isoNoiseShape(ins::SpectrumTraffic), pink = ins::isoNoiseShape(ins::SpectrumPink);

    // どの帯域も同じ R なら、スペクトルに依らず単一数値の式と同じ
    for (const std::vector<double> &n : { road, pink, ins::octaveNoiseShape({ 70, 68, 66, 64, 60, 55 }) }) {
        const ins::FacadeResult r = ins::facadeNoise(n, 75, { { 12, flat }, { 8, flat } }, 19.32);
        check(r.valid && near(r.indoor_dBA, ins::receivingLevel(75, 30, 20, 19.32), 1e-9) && near(r.R_A, 30, 1e-9)
                  && near(r.share[0], 0.6, 1e-12) && near(r.share[1], 0.4, 1e-12), "a flat R gives the single-number formula, shared by area");
    }

    // ガラスの形: 公表値 (Isolar の表、単板 4 mm と 6 mm は 29 / 31 dB で Ctr = -3) と、適応項の一致
    for (const auto &g : { std::vector<double>{ 5, 0, 0, 25 }, std::vector<double>{ 5, 12, 5, 30 }, std::vector<double>{ 8.8, 12, 6.4, 40 } }) {
        const std::vector<double> R = ins::glassShape(g[0], g[1], g[2], g[3]);
        const int rw = ins::weightedReduction(R.data()).value;
        check(rw == int(g[3]), "the glazing keeps its published Rw");
        for (int kind : { int(ins::SpectrumPink), int(ins::SpectrumTraffic) }) {
            bool ok = false;
            const int C = ins::spectrumAdaptation(R.data(), kind, rw, &ok);
            const ins::FacadeResult r = ins::facadeNoise(ins::isoNoiseShape(kind), 75, { { 8, R } }, 8);
            std::printf("  %g-%g-%g kind %d: R_A %.2f, Rw + C %d\n", g[0], g[1], g[2], kind, r.R_A, rw + C);
            // ISO の表の合計は 0 dB から最大 0.1 dB ずれ、適応項は整数に丸める
            check(ok && near(r.R_A, rw + C, 0.6), "R for the noise is Rw + C / Rw + Ctr of ISO 717-1");
        }
    }
    bool ok = false;
    const std::vector<double> four = ins::glassShape(4, 0, 0, 29), wall = ins::contourShape(55);
    check(ins::spectrumAdaptation(four.data(), ins::SpectrumTraffic, 29, &ok) == -3
              && ins::spectrumAdaptation(four.data(), ins::SpectrumPink, 29, &ok) == -2, "4 mm glass: C = -2, Ctr = -3 as published");
    check(ins::weightedReduction(wall.data()).value == 55
              // ISO 717-1 表 1: 100 Hz 33、500 Hz 52、1250 Hz から上 56。ちょうど基準曲線の壁は、不利偏差 2 dB x 16 = 32 dB まで寄せられる
              && near(wall[10], 53, 1e-9) && near(wall[3], 53 - 19, 1e-9) && near(wall[7], 53 - 7, 1e-9) && near(wall[20], 57, 1e-9),
          "the wall keeps its Rw and the shape of the reference curve");

    // 1 帯域だけの騒音は、その帯域の R だけで決まる
    std::vector<double> one(ins::kNumBands, -999.0);
    one[10] = 0.0;                                   // 500 Hz
    const ins::FacadeResult tone = ins::facadeNoise(one, 70, { { 10, four }, { 0.1, open } }, 10.1);
    const double tau = (10 * std::pow(10, -four[10] / 10) + 0.1) / 10.1;
    check(near(tone.indoor_dBA, 70 + 10 * std::log10(tau), 1e-9) && tone.worst == 10
              && near(tone.share[1], 0.1 / 10.1 / tau, 1e-9), "a single band follows its own R, vent included");
    // オクターブ 1 kHz だけの騒音: A 特性はほぼ 0 dB、3 帯域に分かれる
    const std::vector<double> k = ins::octaveNoiseShape({ -300, -300, -300, 60, -300, -300 });
    check(near(k[13], 60 - 10 * std::log10(3.0), 1e-9) && k[11] < -200 && k[15] < -200 && near(k[12], k[13] - 0.8, 0.05), "octave levels are split into thirds and A-weighted");
    // 壁に当たる強さの、四方八方から来る音との比: 外の半球から一様に来る音で 4 cos θ の立体角平均
    double hemisphere = 0;
    for (int i = 0; i < 1000; ++i) hemisphere += 4 * std::cos((i + 0.5) * 1.5707963267949 / 1000) * std::sin((i + 0.5) * 1.5707963267949 / 1000) * 1.5707963267949 / 1000;
    check(near(ins::kFreeFieldToFacade_dB, 10 * std::log10(hemisphere), 1e-5), "sound from the outer half space hits the wall 3 dB harder than a diffuse field of the same pressure");
    check(ins::octaveNoiseShape({ 1, 2 }).empty() && ins::octaveReduction({ 1 }).empty()
              && !ins::facadeNoise(road, 75, { { 8, flat } }, 0).valid && !ins::facadeNoise(road, 75, {}, 8).valid, "incomplete input gives no result");

    // 画面
    QApplication app(argc, argv);
    Project p;
    SoundproofTab tab(&p);
    auto *bands = tab.findChild<QCheckBox *>("facadeBands");
    auto *noise = tab.findChild<QLineEdit *>("facadeNoiseBands"), *glass = tab.findChild<QLineEdit *>("facadeWindowBands");
    auto *lp = tab.findChild<QLabel *>("facadeLp"), *detail = tab.findChild<QLabel *>("facadeDetail");
    QComboBox *type = nullptr;
    for (QComboBox *c : tab.findChild<QStackedWidget *>()->widget(1)->findChildren<QComboBox *>()) if (c->count() == 5) type = c;
    const auto level = [&] { return QRegularExpression("-?[0-9]+[.][0-9]").match(lp->text()).captured().toDouble(); };
    const QByteArray file = OfdxIO::serialize(p);
    const QString plain = lp->text(), plainDetail = detail->text();
    std::printf("%s\n%s\n", qPrintable(plain), qPrintable(plainDetail));
    // 手計算: 壁 20 m² 55 dB + 窓 8 m² 25 dB、A = 0.161 * 60 / 0.5
    const double A = 0.161 * 60 / 0.5, hand = 75 + 10 * std::log10((20 * std::pow(10, -5.5) + 8 * std::pow(10, -2.5)) / A);
    check(!bands->isChecked() && !noise->isEnabled() && !glass->isEnabled() && near(level(), hand, 0.051), "off by default, with the single-number result");

    auto *ref = tab.findChild<QComboBox *>("facadeRef");
    ref->setCurrentIndex(1);
    check(near(level(), hand + 3.01, 0.06), "a level without the building is raised by 3 dB");
    ref->setCurrentIndex(0);

    bands->setChecked(true);
    std::printf("%s\n%s\n", qPrintable(lp->text()), qPrintable(detail->text()));
    const double roadLevel = level();
    check(roadLevel > hand + 2 && roadLevel < hand + 5 && !noise->isEnabled() && glass->isEnabled(), "road noise through 5 mm glass is about 3 dB worse than Rw says");
    type->setCurrentIndex(4);
    check(detail->text() == I18n::tr("sp_fn_need_noise") && noise->isEnabled(), "a custom spectrum needs its values");
    noise->setText("-300, -300, -300, 60, -300, -300");
    glass->setText("10 20 25 30 35 40");
    std::printf("%s\n", qPrintable(lp->text()));
    check(near(level(), 75 + 10 * std::log10(8 * std::pow(10, -3.0) / A), 0.1), "a 1 kHz octave sees the 1 kHz value of the product data");
    for (const char *bad : { "10 20 25 30 35", "10 20 x 30 35 40", "10 20 -1 30 35 40" }) {
        glass->setText(bad);
        check(detail->text() == I18n::tr("sp_fn_need_win") && lp->text() == I18n::tr("sp_indoor_lp_fmt").arg(QString::fromUtf8("—")), "broken product data give no result");
    }
    glass->setText("10 20 25 30 35 40");
    // 壁面で録った音から室内の音を作る: 1 kHz の音は、画面の計算と同じだけ下がる
    {
        QTemporaryDir dir;
        acoustics::AudioBuffer x;
        x.sampleRateHz = 48000;
        x.channels = { std::vector<double>(48000) };
        for (int i = 0; i < 48000; ++i)
            x.channels[0][std::size_t(i)] = 0.5 * std::sin(6.283185307179586 * 1000 * i / 48000) * (0.5 - 0.5 * std::cos(6.283185307179586 * i / 47999));
        QtAcousticAdapter::writeWav(dir.filePath("street.wav"), x);
        tab.findChild<QStackedWidget *>()->setCurrentIndex(1);
        tab.findChild<QLineEdit *>("rcs_in")->setText(dir.filePath("street.wav"));
        tab.findChild<QLineEdit *>("rcs_out")->setText(dir.filePath("room.wav"));
        auto *panel = tab.findChild<ReceivedSoundPanel *>();
        const auto render = [&] {
            tab.findChild<QPushButton *>("rcs_run")->click();
            QElapsedTimer t;
            t.start();
            while (panel->running() && t.elapsed() < 60000) app.processEvents(QEventLoop::AllEvents, 20);
        };
        render();
        const auto y = QtAcousticAdapter::readWav(dir.filePath("room.wav"));
        const double drop = y.success() ? acoustics::meanLevel_dB(x, false) - acoustics::meanLevel_dB(y.value(), false) : 0;
        const QString said = tab.findChild<QLabel *>("rcs_status")->text();
        std::printf("  drop %.2f dB\n%s\n", drop, qPrintable(said));
        check(near(drop, 30 - 10 * std::log10(8 / A), 0.05) && said.contains(I18n::tr("sp_drop_facade").arg(0.5)), "the sound recorded at the facade falls by R - 10 log(S/A) in the room");
        ref->setCurrentIndex(1);
        render();
        const auto louder = QtAcousticAdapter::readWav(dir.filePath("room.wav"));
        check(louder.success() && near(acoustics::meanLevel_dB(louder.value(), false) - acoustics::meanLevel_dB(y.value(), false), 3.01, 0.02), "recorded without the building, the sound in the room is 3 dB louder");
        ref->setCurrentIndex(0);
        bands->setChecked(false);
        render();
        check(tab.findChild<QLabel *>("rcs_status")->text() == I18n::tr("rcs_e_drop"), "without the bands there is nothing to apply");
        bands->setChecked(true);
    }
    Project q;
    q.acoustic().soundproof = p.acoustic().soundproof;
    SoundproofTab again(&q);
    check(again.findChild<QLabel *>("facadeLp")->text() == lp->text() && again.findChild<QLabel *>("facadeDetail")->text() == detail->text(), "saved with the project");
    bands->setChecked(false);
    noise->clear();
    glass->clear();
    type->setCurrentIndex(0);
    check(lp->text() == plain && detail->text() == plainDetail && OfdxIO::serialize(p) == file, "switched off, the result and the file are as before");

    // ── 屋外騒音タブの受音点の値 ──
    auto *take = tab.findChild<QPushButton *>("facadeTake");
    auto *took = tab.findChild<QLabel *>("facadeTook");
    auto *level1 = tab.findChild<QLineEdit *>("facadeLevel");
    take->click();
    check(took->text() == I18n::tr("sp_ext_take_none") && lp->text() == plain, "nothing to take changes nothing");
    OutdoorNoiseTab outdoor(&p);
    tab.setOutdoor([&outdoor] { return outdoor.received(); });
    take->click();
    std::printf("%s\n%s\n", qPrintable(outdoor.findChild<QLabel *>("onz_pred_level")->text()), qPrintable(took->text()));
    const double shown = QRegularExpression("-?[0-9]+[.][0-9]").match(outdoor.findChild<QLabel *>("onz_pred_level")->text().section("dB", 0, 0).section(' ', -2)).captured().toDouble();
    check(outdoor.received().valid && outdoor.received().octave_dB.isEmpty() && level1->text() == QString::number(outdoor.received().level_dBA, 'f', 1)
              && near(shown, outdoor.received().level_dBA, 0.051) && ref->currentIndex() == 1 && type->currentIndex() == 0 && !bands->isChecked(), "the receiver level is taken as a level without the building");
    check(near(level(), hand - 75 + outdoor.received().level_dBA + 3.01, 0.12), "and the indoor level follows");
    outdoor.findChild<QLineEdit *>("onz_spec_db")->setText("75 72 70 68 66 62 56 50");
    outdoor.findChild<QCheckBox *>("onz_spec")->setChecked(true);
    take->click();
    std::printf("%s\n%s\n%s\n", qPrintable(took->text()), qPrintable(noise->text()), qPrintable(lp->text()));
    const QVector<double> o = outdoor.received().octave_dB;
    // 屋外騒音タブの表 (63 Hz から、A 特性をかけた値) から、IEC 61672-1 の表の A 特性を引いたもの
    const double a[6] = { -16.1, -8.6, -3.2, 0, 1.2, 1.0 };
    const auto *table = outdoor.findChild<QTableWidget *>("onz_prop_bands");
    bool same = o.size() == 6;
    for (int i = 0; same && i < 6; ++i) same = near(o[i], table->item(i + 1, 5)->text().toDouble() - a[i], 0.06);
    check(same && type->currentIndex() == 4 && bands->isChecked() && noise->text().startsWith(QString::number(o[0], 'f', 1)), "with octave bands the spectrum comes along, A-weighting removed");
    double total = 0;                      // 6 つの帯域の A 特性の合計が、渡したレベル
    for (int i = 0; i < 6; ++i) total += std::pow(10, (o[i] + a[i]) / 10);
    check(near(10 * std::log10(total), outdoor.received().level_dBA, 0.02), "the level is that of the same six bands");
    Project r;
    r.acoustic().soundproof = p.acoustic().soundproof;
    SoundproofTab third(&r);
    check(third.findChild<QLabel *>("facadeLp")->text() == lp->text() && third.findChild<QComboBox *>("facadeRef")->currentIndex() == 1, "saved with the project");
    outdoor.findChild<QLineEdit *>("onz_spec_db")->setText("1 2");
    take->click();
    check(took->text() == I18n::tr("sp_ext_take_none") && level1->text() == QString::number(level1->text().toDouble(), 'f', 1), "an invalid outdoor calculation is not taken");
    std::printf("%d failures\n", g_failures);
    return g_failures;
}
