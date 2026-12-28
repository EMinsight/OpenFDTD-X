// test_ultrasound_tab.cpp — 超音波タブの「ビームプロファイル」 (数値そのものは ctest の acoustics.ultrasound)
#include "I18n.h"
#include "core/Project.h"
#include "tabs/UltrasoundImagePanel.h"
#include "tabs/UltrasoundTab.h"
#include "widgets/FieldHeatmap.h"
#include "widgets/MiniPlot.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QElapsedTimer>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPushButton>
#include <QRegularExpression>
#include <QThread>

#include <cstdio>
#include <ctime>

using namespace ofd;

static int g_failures = 0;
static void check(bool ok, const char *what)
{
    if (ok) return;
    ++g_failures;
    std::printf("FAIL %s\n", what);
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Project p;
    UltrasoundTab t(&p);
    auto *run = t.findChild<QPushButton *>("us_beam");
    auto *out = t.findChild<QLabel *>("us_result");
    check(run && out && run->isEnabled(), "us tab: the beam button works");
    if (!run || !out) return 1;
    const auto combo = [&](const char *key) -> QComboBox * {
        for (QComboBox *c : t.findChildren<QComboBox *>())
            if (c->findText(I18n::tr(key)) >= 0) return c;
        return nullptr;
    };
    const auto pick = [&](const char *key) { QComboBox *c = combo(key); c->setCurrentIndex(c->findText(I18n::tr(key))); };
    auto *panel = t.findChild<UltrasoundImagePanel *>();
    check(panel != nullptr, "us tab: image panel");
    if (!panel) return 1;
    const auto shown = [&] {       // ビームの図 (画像の欄の図は数えない)
        int n = 0;
        for (MiniPlot *m : t.findChildren<MiniPlot *>()) n += m->isHidden() || panel->isAncestorOf(m) ? 0 : 1;
        for (FieldHeatmap *m : t.findChildren<FieldHeatmap *>()) n += m->isHidden() ? 0 : 1;
        return n;
    };
    const QString stale = out->text();
    check(shown() == 0, "us tab: nothing is drawn before the calculation");
    run->click();
    check(out->text() != stale && out->text().contains("0.93") && shown() == 3,
          "us tab: array beam, width over depth and PSF");
    // 2 MPa、5 MHz、4 cm → 6 dB 弱めて √5。50 mW のうち開口 19.2 mm の 1 cm 分
    check(out->text().contains("MI = 0.45") && out->text().contains("= 0.62"), "us tab: safety indices");
    pick("us_arr_convex");
    check(out->text() == stale && shown() == 0, "us tab: a changed setting clears the result");
    pick("us_arr_matrix");
    run->click();
    check(out->text() == I18n::tr("us_bad_matrix") && shown() == 0, "us tab: 2D matrix is declined");
    pick("us_app_hifu");
    run->click();
    check(out->text().contains("62.1") && shown() == 1, "us tab: HIFU axial intensity");
    pick("us_app_ndt");
    pick("us_probe_angle");
    run->click();
    check(out->text().contains("47.1") && !out->text().contains(I18n::tr("us_r_angle_both")),
          "us tab: wedge angles for steel shear waves");
    pick("us_probe_normal");
    run->click();
    check(out->text().contains("20.9") && out->text().contains("-9.9") && out->text().contains("-0.2") && shown() == 4,
          "us tab: near field, DAC and the A/B/C scans in longitudinal steel");
    for (QCheckBox *c : t.findChildren<QCheckBox *>())
        if (c->text() == I18n::tr("us_o_scan")) c->setChecked(false);
    run->click();
    check(shown() == 1, "us tab: the scans can be turned off");
    pick("us_tgt_concrete");
    run->click();
    check(out->text() == I18n::tr("us_bad_concrete"), "us tab: no numbers for concrete");
    pick("us_app_sonar");
    run->click();
    check(out->text().contains("44.4") && shown() == 1, "us tab: difference tone");

    // ── 画像の合成 ──
    auto *form = panel->findChild<QPushButton *>("usi_run");
    auto *text = panel->findChild<QLabel *>("usi_status");
    auto *view = panel->findChild<UltrasoundImageView *>();
    const auto edit = [&](const char *name, const char *value) { panel->findChild<QLineEdit *>(name)->setText(value); };
    const QString stop = I18n::tr("usi_stop"), idle = text->text();
    const auto finish = [&] {
        form->click();
        QElapsedTimer e;
        e.start();
        while (form->text() == stop && e.elapsed() < 120000) app.processEvents(QEventLoop::AllEvents, 50);
        return !view->isHidden();
    };
    const auto near = [](double a, double b, double tol) { return a > b - tol && a < b + tol; };
    // 文の中の「key 数値」を読む
    const auto after = [&](const QString &key) {
        const int at = int(text->text().indexOf(key));
        return at < 0 ? -1e9 : text->text().mid(at + key.size()).trimmed().split(QRegularExpression("[^0-9.\\-]")).value(0).toDouble();
    };
    check(panel->isHidden() || !panel->isVisibleTo(&t), "us image: not offered for a parametric array");
    pick("us_app_medical");
    pick("us_arr_linear");
    check(panel->isVisibleTo(&t) && view->isHidden(), "us image: offered for the medical arrays");
    edit("usi_from", "35");
    edit("usi_to", "45");
    edit("usi_half", "4");
    check(finish() && text->text().contains(QStringLiteral("90")), "us image: 64 elements and 27 lines need 90");
    // 焦点 40 mm での横幅は、ビームの計算 (0.93 mm) と同じ
    check(near(after(QStringLiteral("40.0 mm の点: −6 dB 幅は横")), 0.93, 0.06), "us image: lateral width at the focus");
    const QImage grey = view->image();
    const auto white = [&grey](double u, double v) {
        return qGray(grey.pixel(int(u * (grey.width() - 1)), int(v * (grey.height() - 1))));
    };
    check(white(0.5, 0.5) > 235 && white(0.5, 0.45) < 20, "us image: the target is bright");
    run->click();
    check(!view->isHidden(), "us image: the beam profile leaves the image");
    edit("usi_half", "5");
    check(view->isHidden() && text->text() == idle && shown() == 3, "us image: a changed setting clears only the image");
    const auto flip = [&](const char *key) {
        for (QCheckBox *c : t.findChildren<QCheckBox *>())
            if (c->text() == I18n::tr(key)) c->toggle();
    };
    check(finish(), "us image: again");
    flip("us_apod");
    check(view->isHidden() && shown() == 0, "us image: a changed array clears the beam and the image");
    flip("us_apod");
    flip("us_o_bmode");
    check(!panel->isVisibleTo(&t), "us image: hidden without the B-mode output");
    flip("us_o_bmode");
    check(panel->isVisibleTo(&t), "us image: shown again");
    edit("usi_half", "0.1");
    form->click();
    while (form->text() == stop) app.processEvents(QEventLoop::AllEvents, 50);
    check(text->text() == I18n::tr("usi_bad") && view->isHidden(), "us image: too narrow a scan is refused");
    pick("usi_p_cyst");
    edit("usi_from", "10");        // 止めなければ 10 秒以上かかる大きさ
    edit("usi_to", "60");
    edit("usi_half", "12");
    form->click();
    check(form->text() == stop, "us image: running");
    QThread::msleep(700);
    form->click();
    check(form->text() == I18n::tr("usi_run") && text->text() == I18n::tr("usi_stopped"), "us image: stop");
#ifndef Q_OS_WIN
    // 計算そのものも止まる (この処理の CPU の時間が進まなくなる)
    bool quiet = false;
    for (int i = 0; i < 12 && !quiet; ++i) {
        const std::clock_t c0 = std::clock();
        QThread::msleep(400);
        quiet = double(std::clock() - c0) / CLOCKS_PER_SEC < 0.1;
    }
    check(quiet, "us image: the calculation really stops");
#endif
    edit("usi_from", "35");
    edit("usi_to", "45");
    edit("usi_half", "5");
    edit("usi_cyst", "4");
    check(finish() && after(QStringLiteral("嚢胞の中は周りより")) > 25.0, "us image: a dark cyst");
    pick("us_arr_matrix");
    form->click();
    check(text->text() == I18n::tr("us_bad_matrix"), "us image: 2D matrix is declined");
    pick("us_app_ndt");
    pick("us_probe_paut");
    pick("us_tgt_weld");
    check(panel->isVisibleTo(&t) && combo("usi_p_crack") && !combo("usi_p_cyst"), "us image: the PAUT objects");
    pick("usi_p_crack");
    edit("usi_from", "20");
    edit("usi_crack", "8");
    edit("usi_tilt", "10");
    check(finish(), "us image: crack by TFM");
    // 先端は、裏面から 8 cos 10° = 7.9 mm、横へ 8 sin 10° = 1.4 mm
    check(near(after(QStringLiteral("割れの先端の像: 横")), 1.4, 0.4) && near(after(QStringLiteral("裏面からの高さは")), 7.9, 0.3),
          "us image: crack tip");
    // クリックした所の A スキャン
    panel->resize(800, 1100);
    panel->show();
    app.processEvents();
    int column = -1;
    QObject::connect(view, &UltrasoundImageView::columnPicked, [&](int c) { column = c; });
    const QPointF at(view->width() / 2.0, view->height() / 2.0);
    QMouseEvent click(QEvent::MouseButtonPress, at, view->mapToGlobal(at), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(view, &click);
    check(column > 0 && column < view->image().width() - 1, "us image: picking a column");
    std::printf("ultrasound_tab: %d failures\n", g_failures);
    return g_failures ? 1 : 0;
}
