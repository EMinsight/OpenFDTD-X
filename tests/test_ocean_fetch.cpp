// test_ocean_fetch.cpp — 海洋データを地点・範囲・年で取得し、断面と音速プロファイルに使うまで。
// 外部とは通信しない。ERDDAP の代わりに、この中で立てた HTTP サーバーが答える。
#include "I18n.h"
#include "core/Project.h"
#include "io/ArgoCsv.h"
#include "io/BathymetryIO.h"
#include "io/OceanFetch.h"
#include "io/SoundSpeedCsv.h"
#include "tabs/OceanEnvironmentTab.h"

#include <QApplication>
#include <QComboBox>
#include <QDate>
#include <QDir>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QUrlQuery>
#ifdef OFD_USE_NETWORK
#include <QNetworkProxy>
#include <QTcpServer>
#include <QTcpSocket>
#endif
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
bool near(double a, double b, double tol) { return std::fabs(a - b) <= tol; }

// ERDDAP の CSV と同じ形。水温 20 - 深さ/100 (圧力で書く)、塩分 34 + cycle/10
QByteArray argoCsv()
{
    QByteArray b = "platform_number,cycle_number,time,latitude,longitude,pres,temp,psal,pres_qc,temp_qc,psal_qc\n"
                   ",,UTC,degrees_north,degrees_east,decibar,degree_Celsius,PSU,,,\n";
    const auto cast = [&b](int cycle, const char *time, double lat, double t0, int deepest) {
        for (int p = 5; p <= deepest; p += 5)
            b += QStringLiteral("2901234,%1,%2,%3,139.3,%4,%5,%6,1,1,1\n").arg(cycle).arg(QLatin1String(time)).arg(lat)
                     .arg(p).arg(t0 - p / 100.0).arg(34.0 + cycle / 10.0).toLatin1();
    };
    cast(1, "2024-07-03T00:00:00Z", 34.4, 20.0, 1000);
    cast(3, "2025-07-09T00:00:00Z", 34.6, 24.0, 500);
    cast(5, "2025-01-09T00:00:00Z", 34.6, 12.0, 500);
    cast(7, "2025-07-10T00:00:00Z", 44.6, 2.0, 500);           // 遠い
    b += "2901234,3,2025-07-09T00:00:00Z,34.6,139.3,2.0,99.0,34.0,1,4,1\n";   // 品質が悪い
    b += "2901234,3,2025-07-09T00:00:00Z,34.6,139.3,3.0,NaN,34.0,1,1,1\n";
    return b;
}
} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTemporaryDir home;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, home.path());
    const QString data = home.filePath("data");
    QDir().mkpath(data);
    {
        QSettings s(QSettings::defaultFormat(), QSettings::UserScope, "OpenFDTD", "OceanData");
        s.setValue("dir", data);
    }

    // ── 取得 URL ─────────────────────────────────────────────────────────
    oceanfetch::Request r;
    r.lat_deg = 34.5;
    r.lon_deg = 139.2;
    r.half_km = 80.0;
    oceanfetch::Plan p = oceanfetch::plan(r);
    const double dLat = 80.0 / 111.19493;
    std::printf("%s\n%s\n", p.url.toEncoded().constData(), qPrintable(p.fileName));
    check(near(p.latMin, 34.5 - dLat, 1e-5) && near(p.lonMax, 139.2 + dLat / std::cos(34.5 * 3.14159265 / 180), 1e-5), "the box is the extent in km");
    check(p.stride == 1 && p.points == qint64(2 * dLat * 240 + 1) * qint64((p.lonMax - p.lonMin) * 240 + 1), "15 seconds for a small area");
    check(p.url.toEncoded() == "https://coastwatch.pfeg.noaa.gov/erddap/griddap/ETOPO_2022_v1_15s.esriAscii?z"
              "%5B(33.7805):1:(35.2195)%5D%5B(138.3270):1:(140.0730)%5D", "the depth request");
    r.half_km = 1000.0;
    p = oceanfetch::plan(r);
    check(p.stride > 1 && p.points < 2.1e6, "a large area is thinned");
    r.half_km = 80.0;
    r.lon_deg = 179.9;
    p = oceanfetch::plan(r);
    check(p.clipped && p.lonMax < 180.0 && p.lonMax > 179.99, "cut at the date line");
    r.lon_deg = 139.2;
    r.kind = oceanfetch::Request::Argo;
    r.yearFrom = 2020;
    r.yearTo = 2024;
    p = oceanfetch::plan(r);
    std::printf("%s\n%s\n", p.url.toEncoded().constData(), qPrintable(p.fileName));
    const QByteArray q = p.url.toEncoded();
    check(q.startsWith("https://erddap.ifremer.fr/erddap/tabledap/ArgoFloats.csv?platform_number,") && q.contains("&time%3E=2020-01-01T00:00:00Z&time%3C2025-01-01T00:00:00Z&")
              && q.contains("&pres%3C=2000") && !q.contains('>') && !q.contains('<'), "the Argo request has both years in it");
    r.yearTo = 2019;
    check(oceanfetch::plan(r).url.isEmpty(), "years in the wrong order are refused");

    // ── 実測の平均 ───────────────────────────────────────────────────────
    // seacarb (R) の p2d の検算値: 7500.004 dbar、北緯 30 度で 7321.45 m
    check(near(argocsv::depthFromPressure(7500.004, 30.0), 7321.45, 0.05), "depth from pressure");
    const QVector<argocsv::Cast> casts = argocsv::parse(argoCsv());
    check(casts.size() == 4 && casts[1].samples.size() == 100 && casts[1].month == 7 && casts[1].year == 2025, "four casts, bad values left out");
    const argocsv::Mean m = argocsv::average({ casts[0], casts[1] }, { 0.0, 300.0, 800.0, 3000.0 });
    const double p300 = 300.0 / (1 - 0.0076) , d1000 = argocsv::depthFromPressure(1000, 34.4);
    std::printf("mean %.3f %.3f %.3f %.3f, deepest %.1f\n", m.samples[0].temp_C, m.samples[1].temp_C, m.samples[2].temp_C, m.samples[3].temp_C, m.deepest_m);
    check(m.casts == 2 && m.yearFrom == 2024 && m.yearTo == 2025 && near(m.deepest_m, d1000, 1e-9), "what was averaged");
    check(near(m.samples[0].temp_C, 21.95, 1e-9) && near(m.samples[1].temp_C, 22.0 - p300 / 100, 0.01) && near(m.samples[1].sal_psu, 34.2, 1e-9), "the mean of both casts");
    check(near(m.samples[2].temp_C, 20.0 - 8.08, 0.02) && near(m.samples[2].sal_psu, 34.1, 1e-9), "below the shorter cast only the longer one counts");
    check(near(m.samples[3].temp_C, 10.0, 1e-9), "below the measurements the deepest value is kept");
    check(argocsv::parse("a,b\n1,2\n").isEmpty() && argocsv::average({}, { 0.0 }).casts == 0, "other files give nothing");

#ifdef OFD_USE_NETWORK
    // ── 画面から取得 ─────────────────────────────────────────────────────
    QNetworkProxy::setApplicationProxy(QNetworkProxy::NoProxy);
    QTcpServer server;
    server.listen(QHostAddress::LocalHost);
    QByteArray asked, body;
    int status = 200;
    QObject::connect(&server, &QTcpServer::newConnection, &app, [&] {
        QTcpSocket *s = server.nextPendingConnection();
        QObject::connect(s, &QTcpSocket::readyRead, s, [&, s] {
            const QByteArray head = s->readAll();
            if (!head.startsWith("GET ")) return;
            asked = head.split(' ').value(1);
            s->write("HTTP/1.1 " + QByteArray::number(status) + " X\r\nConnection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            s->disconnectFromHost();
        });
    });
    Project project;
    OceanEnvironmentTab tab(&project);
    auto *month = tab.findChild<QComboBox *>("oe_month");
    auto *note = tab.findChild<QLabel *>("oe_ssp_note");
    const QString plain = note->text();
    check(!month->isEnabled(), "without measurements the month does nothing, so it is off");

    OeDownloadManager dlg;
    dlg.setSite(34.5, 139.2, 50.0);
    auto *url = dlg.findChild<QLineEdit *>("oeUrl");
    auto *kind = dlg.findChild<QComboBox *>("oeFetchKind");
    auto *result = dlg.findChild<QLabel *>("oeDownloadResult");
    auto *go = dlg.findChild<QPushButton *>("oeFetchGo");
    QPushButton *download = nullptr;
    for (QPushButton *b : dlg.findChildren<QPushButton *>()) if (b->text() == I18n::tr("oe_dl_go")) download = b;
    check(dlg.findChild<QDoubleSpinBox *>("oeFetchHalf")->value() == 80.0 && go->isEnabled() && url->text().contains("ETOPO_2022"), "ready to fetch as opened");
    const auto fetch = [&] {
        QUrl u(url->text());
        u.setScheme("http");
        u.setHost("127.0.0.1");
        u.setPort(server.serverPort());
        url->setText(QString::fromLatin1(u.toEncoded()));
        asked.clear();
        download->click();
        QElapsedTimer t;
        t.start();
        while (!download->isEnabled() && t.elapsed() < 10000) app.processEvents(QEventLoop::WaitForMoreEvents, 50);
        std::printf("%s\n-> %s\n", asked.constData(), qPrintable(result->text()));
    };
    // 西から東へ 1000 m ずつ深くなる 1 度おきの斜面。北の行から並ぶ
    body = "ncols 5\nnrows 5\nxllcenter 137.2\nyllcenter 32.5\ncellsize 1.0\nnodata_value -9999999\n";
    for (int j = 0; j < 5; ++j) body += "-1000 -2000 -3000 -4000 -5000\n";
    fetch();
    const QStringList asc = QDir(data).entryList({ "etopo2022_*.asc" });
    check(asked.contains("?z%5B(33.7805):1:(35.2195)%5D%5B") && asc.size() == 1 && result->text().contains(I18n::tr("oe_f_ok_bathy")), "the depths are fetched, checked and named");
    tab.findChild<QLineEdit *>()->editingFinished();
    bool section = false;
    for (QLabel *l : tab.findChildren<QLabel *>()) section = section || (!asc.isEmpty() && l->text().contains(asc[0]));
    check(section, "the section is the fetched terrain");

    kind->setCurrentIndex(1);
    check(dlg.findChild<QDoubleSpinBox *>("oeFetchHalf")->value() == 150.0 && dlg.findChild<QSpinBox *>("oeFetchTo")->value() == QDate::currentDate().year(), "defaults for the measurements");
    dlg.findChild<QSpinBox *>("oeFetchFrom")->setValue(2021);
    dlg.findChild<QSpinBox *>("oeFetchTo")->setValue(2025);
    status = 404;
    body = "Error { code=404; }";
    fetch();
    check(result->text() == I18n::tr("oe_f_none") && QDir(data).entryList({ "argo*" }).isEmpty(), "no measurements is said as such, and nothing is left");
    status = 200;
    body = "<html>busy</html>";
    fetch();
    check(result->text() == I18n::tr("oe_f_unreadable") && QDir(data).entryList({ "argo*" }).isEmpty(), "a page instead of data is not kept");
    body = argoCsv();
    fetch();
    check(asked.contains("time%3E=2021-01-01") && asked.contains("time%3C2026-01-01") && QDir(data).entryList({ "argo*.csv" }).size() == 1
              && result->text().contains(I18n::tr("oe_f_ok_argo").arg(4)), "the chosen years are fetched");

    // ── タブで使う ───────────────────────────────────────────────────────
    emit project.loaded();
    std::printf("%s\n", qPrintable(note->text()));
    check(month->isEnabled() && month->currentIndex() == 6 && note->text().contains(I18n::tr("oe_argo_use").arg(7).arg(2).arg(2024).arg(2025)), "July is the mean of the two casts nearby");
    for (QPushButton *b : tab.findChildren<QPushButton *>()) if (b->text() == I18n::tr("oe_apply_btn")) b->click();
    const UnderwaterOpts &u = project.underwater();
    check(near(u.waterTemp_C, 21.95, 0.011) && near(u.ssp.first().c_mps, sspcsv::mackenzie(21.95, 34.2, 0), 0.1), "and goes to the solver");
    check(!asc.isEmpty() && u.bathySource == asc[0], "the measurements are not taken for a depth grid");
    month->setCurrentIndex(0);
    check(note->text().contains(I18n::tr("oe_argo_use").arg(1).arg(1).arg(2025).arg(2025)), "January is another cast");
    month->setCurrentIndex(3);
    check(note->text() == I18n::tr("oe_argo_nomonth").arg(3).arg(4) + "\n" + plain, "a month without casts falls back, and says so");

    dlg.findChild<QSpinBox *>("oeFetchFrom")->setValue(2026);
    check(!go->isEnabled(), "years in the wrong order cannot be fetched");
#endif
    std::printf("%d failures\n", g_failures);
    return g_failures;
}
