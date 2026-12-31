// test_room_defects.cpp — 音響障害診断: 見つける条件と、名前が表示の言語に従うこと。
#include "../src/I18n.h"
#include "../src/core/Project.h"
#include "../src/core/RoomAcoustics.h"
#include "../src/tabs/RoomAcousticsTab.h"

#include <QApplication>
#include <QLabel>
#include <QPushButton>
#include <QRegularExpression>
#include <QTableWidget>
#include <cmath>
#include <cstdio>

using namespace ofd;
using roomac::Defect;

static int fails = 0;
static void check(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++fails;
}
static void face(AcousticOpts &a, int role, double alpha)
{
    AbsorptionRow r;
    r.role = AbsorptionRow::Role(role);
    r.area = 100;
    r.enabled = true;
    for (double &x : r.alpha) x = alpha;
    a.absorption.append(r);
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    typedef AbsorptionRow A;

    // 40 x 20 x 10 m。音源と受音点が舞台の近くなら、後壁の反射だけが 50 ms を越えて強い
    AcousticOpts a;
    a.roomL = 40; a.roomW = 20; a.roomH = 10;
    a.absorption.clear();
    face(a, A::Floor, 0.5); face(a, A::Ceiling, 0.5); face(a, A::SideWall, 0.5); face(a, A::RearWall, 0.0);
    const double src[3] = { 20, 10, 1.5 }, rcv[3] = { 30, 10, 1.5 };
    QVector<Defect> d = roomac::detectDefects(a, src, rcv);
    // 後壁: 音源から 20 + 10 = 30 m、直接音 10 m → 58.3 ms、−9.54 dB
    check(d.size() == 1 && d[0].kind == Defect::LongDelay && d[0].where == 5 && d[0].role1 == A::RearWall && d[0].role2 == A::RearWall
              && std::fabs(d[0].timeMs - 20000.0 / 343.0) < 1e-9 && std::fabs(d[0].levelDb + 20 * std::log10(3.0)) < 1e-9 && d[0].severity == 1,
          "a late strong reflection from the rear wall");
    a.absorption[3].alpha[3] = 0.4;                      // 1 kHz だけで決まる。−11.8 dB なら障害でない
    check(roomac::detectDefects(a, src, rcv).isEmpty(), "absorbed, it is no defect");
    // 対向面: 両方が低いときだけ
    a.absorption[0].alpha[3] = 0.1;
    check(roomac::detectDefects(a, src, rcv).isEmpty(), "one hard face is not enough");
    a.absorption[1].alpha[3] = 0.15;
    d = roomac::detectDefects(a, src, rcv);
    check(d.size() == 1 && d[0].kind == Defect::Flutter && d[0].where == 1 && d[0].role1 == A::Floor && d[0].role2 == A::Ceiling && d[0].severity == 1,
          "flutter between floor and ceiling");
    a.absorption[1].alpha[3] = 0.1;
    d = roomac::detectDefects(a, src, rcv);
    check(d.size() == 1 && d[0].severity == 2, "harder faces are worse");

    // 画面: どちらの言語でも同じ障害が、その言語の名前で出る
    const QString was = I18n::instance().lang();
    QStringList improved;
    for (const char *lang : { "ja", "en" }) {
        I18n::instance().setLanguage(lang);
        Project p;
        p.acoustic().roomL = 40; p.acoustic().roomW = 20; p.acoustic().roomH = 10;
        p.acoustic().absorption = a.absorption;
        for (AbsorptionRow &r : p.acoustic().absorption) for (double &x : r.alpha) x = 0.05;
        RoomAcousticsTab tab(&p);
        const auto *t = tab.findChild<QTableWidget *>("raDefects");
        QString all;
        for (int r = 0; r < t->rowCount(); ++r) for (int c = 0; c < 4; ++c) all += t->item(r, c)->text() + QLatin1Char('|');
        std::printf("%s\n", qPrintable(all));
        const bool japanese = all.contains(QRegularExpression(QStringLiteral("[\\x{3040}-\\x{30ff}\\x{4e00}-\\x{9fff}]")));
        check(t->rowCount() >= 3 && japanese == (lang[0] == 'j') && !all.contains("rah_"), lang[0] == 'j' ? "named in Japanese" : "named in English");
        tab.findChild<QPushButton *>("raResim")->click();
        // 対向面はどれも 0.30 になるので、フラッターは残らない。モデルは変わらない
        QRegularExpressionMatchIterator it = QRegularExpression("[0-9]+").globalMatch(tab.findChild<QLabel *>("raResimResult")->text());
        QString last;
        while (it.hasNext()) last = it.next().captured();
        improved << last;
        check(p.acoustic().absorption[0].alpha[0] == 0.05, "the trial leaves the project alone");
    }
    I18n::instance().setLanguage(was);
    std::printf("left after the trial: %s\n", qPrintable(improved.join(' ')));
    check(improved[0] == "0" && improved[1] == "0", "raising the faces it names leaves no defect");
    std::printf("%d failures\n", fails);
    return fails;
}
