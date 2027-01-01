// test_speech_privacy.cpp — 壁を通った会話の STI (acoustics/core/SpeechPrivacy・tabs/SoundproofTab)
#include "I18n.h"
#include "acoustics/core/SpeechPrivacy.h"
#include "core/Project.h"
#include "tabs/SoundproofTab.h"

#include <QApplication>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QStackedWidget>
#include <algorithm>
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
    QApplication app(argc, argv);

    // ── 話者の部屋 ──
    // 吸音面積が 16π m² なら、残響場は 1 m での大きさと同じ (臨界距離 1 m)
    const double pi = 3.14159265358979323846;
    check(near(acoustics::talkerRoomDrop(16 * pi / 0.161, 1.0), 0.0, 1e-9), "a critical distance of 1 m gives the level at 1 m");
    check(near(acoustics::talkerRoomDrop(100, 0.5) - acoustics::talkerRoomDrop(100, 1.0), 10 * std::log10(2.0), 1e-9)
              && acoustics::talkerRoomDrop(100, 2.0) < acoustics::talkerRoomDrop(100, 1.0), "half the reverberation time, 3 dB lower");

    // ── オクターブのまとめ ──
    std::array<double, ins::kNumBands> flat, one;
    flat.fill(30);
    one.fill(60);
    one[10] = 20;                                            // 500 Hz だけ弱い
    const auto a = acoustics::octaveDifference(flat), b = acoustics::octaveDifference(one);
    check(std::all_of(a.begin(), a.end(), [](double v) { return near(v, 30, 1e-9); }), "a flat curve stays");
    // (10^-2 + 2·10^-6) / 3 → 24.77 dB
    check(near(b[2], 24.7704, 1e-3) && near(b[1], 60, 1e-9) && near(b[3], 60, 1e-9), "one weak third decides its own octave only");
    std::array<double, ins::kNumBands> ends;
    for (std::size_t i = 0; i < ends.size(); ++i) ends[i] = double(i);
    const auto e = acoustics::octaveDifference(ends);
    check(near(e[0], -10 * std::log10((std::pow(10, -.3) + std::pow(10, -.4) + std::pow(10, -.5)) / 3), 1e-9) && near(e[6], 20, 0)
              && ins::kThirdOctaveHz[4] == 125 && ins::kThirdOctaveHz[19] == 4000
              && near(e[5], -10 * std::log10((std::pow(10, -1.8) + std::pow(10, -1.9) + std::pow(10, -2.0)) / 3), 1e-9),
          "125 Hz to 4 kHz from their thirds, 8 kHz from 5 kHz");

    // ── 画面 ──
    Project p;
    SoundproofTab tab(&p);
    auto *space = tab.findChild<QComboBox *>("speechScenario");
    auto *sti = tab.findChild<QLabel *>("speechSti"), *said = tab.findChild<QLabel *>("speechDetail");
    auto *srcRt = tab.findChild<QLineEdit *>("speechSourceRt");
    auto *pages = tab.findChild<QStackedWidget *>();
    const auto edit = [&](int page, const QString &text) {
        for (QLineEdit *w : pages->widget(page)->findChildren<QLineEdit *>()) if (w->text() == text) return w;
        return static_cast<QLineEdit *>(nullptr);
    };
    const auto fmt = [](double v) { return I18n::tr("sp_sti_fmt").arg(QString::number(v, 'f', 2)); };
    // 60 dB(A)、5 m、42 dB(A)、0.6 秒
    const QString open = fmt(ins::sti(0.6, 60 - 20 * std::log10(5.0) - 42));
    check(space->currentIndex() == 0 && sti->text() == open && !srcRt->isEnabled(), "the open office is as before");

    // 1 枚壁にする。間仕切壁の既定の層を、ソルバーの関数で別に計算し直すのは避け、下の単純な関係で確かめる
    space->setCurrentIndex(1);
    std::printf("%s\n%s\n", qPrintable(sti->text()), qPrintable(said->text()));
    const auto snr = [&](int hz) {
        const QString key = QString::number(hz) + " Hz ";
        const QString t = said->text();
        // 「1000 Hz」の中の「000 Hz」を拾わないように、区切りから探す
        for (const QString &part : t.section('\n', 0, 0).split(", "))
            if (part.section(": ", -1).startsWith(key)) return part.section(key, 1).section(' ', 0, 0).toDouble();
        return 1e9;
    };
    const double before500 = snr(500);
    check(sti->text().section("= ", 1).toDouble() < 0.10 && before500 < -15 && srcRt->isEnabled() && said->text().contains(I18n::tr("sp_speech_wall_note")),
          "the default double wall: only a little of the lowest band gets through");
    // 話者の部屋の平均: 既定の送信室の容積から
    double v = 1;
    const QString roomText = I18n::tr("sp_src_room_def");
    {
        QString s = roomText;
        for (QChar &c : s) if (!c.isDigit() && c != '.') c = ' ';
        const QStringList n = s.simplified().split(' ');
        v = n.value(0).toDouble() * n.value(1).toDouble() * n.value(2).toDouble();
    }
    const double mean = 60 + 10 * std::log10(4 * pi) + 10 * std::log10(4 / (0.161 * v / 0.5));
    check(said->text().contains(QString::number(mean, 'f', 1) + " dB(A)"), "the mean level in the talker's room");

    // 声を 60 dB 大きくすると、全帯域の S/N が 60 dB 上がる
    QLineEdit *talk = edit(7, "60");
    talk->setText("120");
    check(near(snr(500) - before500, 60, 0.01), "60 dB louder, 60 dB more S/N");
    // 壁の面積を 10 倍にすると 10 dB 増える (間仕切壁の画面を変えると、こちらも計算し直す)
    const double loud = snr(500);
    QLineEdit *area = edit(0, "12.15");
    area->setText("121.5");
    check(near(snr(500) - loud, 10, 0.01), "ten times the wall area, 10 dB more");
    area->setText("12.15");
    // 受聴室の残響時間を 10 倍にすると 10 dB 増える。話者の部屋も同じ
    QLineEdit *rt = edit(7, "0.6");
    rt->setText("6");
    check(near(snr(500) - loud, 10, 0.01), "ten times the reverberation of the listening room, 10 dB more");
    rt->setText("0.6");
    srcRt->setText("5");
    check(near(snr(500) - loud, 10, 0.01), "and of the talker's room");
    srcRt->setText("0.5");
    talk->setText("60");
    // 帯域ごとの S/N の表示 (1 dB に丸めたもの) から求め直した STI と合う
    talk->setText("100");
    {
        double t[7], s[7];
        for (int k = 0; k < 7; ++k) { t[k] = 0.6; s[k] = snr(125 << k); }
        const double again = ins::stiBands(t, s), shown = sti->text().section("= ", 1).toDouble();
        std::printf("STI %.3f, from the bands on the screen %.3f\n", shown, again);
        check(shown > 0.05 && shown < 0.95 && near(shown, again, 0.02), "the STI comes from the bands shown");
        check(snr(125) > snr(4000), "high frequencies are lost more in the wall");
    }
    // 会議室漏れも同じ計算。オープンオフィスに戻せば元のまま
    const QString priv = sti->text();
    space->setCurrentIndex(2);
    check(sti->text() == priv, "the meeting room uses the same calculation");
    area->setText("");
    check(sti->text() == I18n::tr("sp_speech_no_wall") && said->text().isEmpty(), "without a wall it says what is missing");
    area->setText("12.15");
    check(sti->text() == priv, "and comes back with it");
    talk->setText("60");
    space->setCurrentIndex(0);
    check(sti->text() == open, "the open office does not depend on the wall");
    std::printf("%d failures\n", g_failures);
    return g_failures;
}
