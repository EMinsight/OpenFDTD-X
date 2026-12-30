// test_source_directivity.cpp — 音源モデリングの指向性: 設定の保存、向きによる差、ソルバーへの反映、画面。
#include "core/PaSystem.h"
#include "core/Project.h"
#include "tabs/AcousticSourceTab.h"
#include "tabs/SpeakerSystemPanel.h"
#include "I18n.h"

#include <QApplication>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QLabel>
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
double number(const QTableWidget *t, int r, int c) { return t->item(r, c)->text().remove(QString::fromUtf8("°")).toDouble(); }
bool near(double a, double b, double tol) { return std::fabs(a - b) <= tol; }
} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    typedef AcousticOpts::SourceDirectivity D;
    typedef AcousticSourceRow Row;
    QTemporaryDir dir;
    QString err;

    // ── 保存: 既定なら何も書かない。変えたら戻る ──
    Project p;
    const QString ofd = dir.filePath("a.ofd"), side = dir.filePath("a.ofdx");
    check(p.save(ofd, &err) && !bytes(side).contains("source_directivity"), "the defaults write no key");
    const QByteArray before = bytes(side);
    D d;
    d.kind = D::Measured; d.pattern = 4; d.diameter_m = 0.38; d.coverageH = 70; d.coverageV = 25; d.height_m = 0.5;
    d.model = QString::fromUtf8("箱 1"); d.band = 6;
    p.acoustic().sourceDirectivity = d;
    Project q;
    check(p.save(ofd, &err) && q.load(ofd, &err) && q.acoustic().sourceDirectivity == d, "the settings survive a round trip");
    q.acoustic().sourceDirectivity = D();
    check(q.save(ofd, &err) && bytes(side) == before, "back to the defaults, the file is the same again");
    QByteArray bad = before;
    const int at = int(bad.indexOf("\"acoustic\": {")) + int(qstrlen("\"acoustic\": {"));
    bad.insert(at, "\"source_directivity\": { \"kind\": \"piston\", \"pattern\": 9, \"diameter_m\": -1, \"coverage_deg\": [0, 999], \"band\": 99 }, ");
    { QFile f(side); f.open(QIODevice::WriteOnly); f.write(bad); }
    check(q.load(ofd, &err) && q.acoustic().sourceDirectivity.kind == D::Piston && q.acoustic().sourceDirectivity.pattern == 4
              && q.acoustic().sourceDirectivity.diameter_m == 0.001 && q.acoustic().sourceDirectivity.coverageH == 1
              && q.acoustic().sourceDirectivity.coverageV == 360 && q.acoustic().sourceDirectivity.band == 7,
          "values out of range are limited");

    // ── 向きによる差。左右と上下で違う形を使う ──
    acoustics::SpeakerBand shape;
    for (int a = -180; a <= 180; ++a) {
        shape.h.push_back(a > 0 ? -0.1 * a : 0.05 * a);
        shape.v.push_back(a > 0 ? -0.2 * a : 0.02 * a);
    }
    Row r;
    r.kind = Row::Directional;
    r.x_m = 1; r.y_m = 2; r.z_m = 3;
    bool ok = false;
    const auto gain = [&](const char *aim, double x, double y, double z) {
        r.aim = QString::fromUtf8(aim);
        const double to[3] = { 1 + x, 2 + y, 3 + z };
        return pa::sourceGainDb(r, shape, to, &ok);
    };
    check(near(gain("+X", 1, 1, 0), -4.5, 1e-9) && near(gain("+X", 1, -1, 0), -2.25, 1e-9), "+y is the left of a source that faces +x");
    check(near(gain("+X", 1, 0, 1), -9.0, 1e-9) && near(gain("+X", 1, 0, -1), -0.9, 1e-9), "+z is up");
    check(near(gain("+Y", -1, 1, 0), -4.5, 1e-9) && near(gain("-Y", 1, -1, 0), -4.5, 1e-9), "and -x is the left of one that faces +y");
    check(near(gain("-Z", 1, 0, -1), -9.0, 1e-9) && near(gain("-Z", 0, 1, -1), -4.5, 1e-9), "facing straight down, the vertical plane contains x");
    check(ok && near(gain("+X", 5, 0, 0), 0.0, 1e-9), "0 dB on the axis");
    check(gain("over there", 1, 1, 0) == 0.0 && !ok, "an aim that cannot be read is reported");
    r.kind = Row::Cardioid;
    check(near(gain("+X", 0, 3, 0), 20 * std::log10(0.5), 1e-6) && ok && near(gain("+X", -1, 0, 0), -60, 1e-9), "cardioid");
    r.kind = Row::Omni;
    check(gain("over there", 1, 1, 0) == 0.0 && ok, "an omnidirectional source needs no aim");
    r.kind = Row::Bipolar;
    check(gain("+X", 0, 1, 0) == 0.0 && !ok, "bipolar has no single shape");

    // ── ソルバーへ渡すのは一次指向性だけ ──
    Project s;
    QVector<Row> &list = s.acoustic().sources;
    list.clear();
    for (int k : { Row::Omni, Row::Directional, Row::Cardioid }) {
        Row row;
        row.kind = k;
        row.aim = QStringLiteral("+X");
        list << row;
    }
    AcousticSourceTab::SyncReport rep;
    s.acoustic().sourceDirectivity.pattern = 3;
    AcousticSourceTab::syncFeedsFromSources(s, &rep);
    const auto drives = s.acoustic().feedDrives;
    check(drives.size() == 3 && drives[0].directivity.isUndefined() && drives[1].directivity == QJsonValue("hypercardioid") && drives[1].hasAim
              && drives[1].aim[0] == 1 && drives[2].directivity == QJsonValue("cardioid") && rep.unrepresentable == 0,
          "a first-order shape is passed by its name");
    s.acoustic().sourceDirectivity.kind = D::Coverage;
    AcousticSourceTab::syncFeedsFromSources(s, &rep);
    check(s.acoustic().feedDrives[1].directivity.isUndefined() && rep.unrepresentable == 1, "other shapes stay omnidirectional and are counted");

    // ── 画面 ──
    Project w;
    AcousticSourceTab tab(&w);
    auto *kind = tab.findChild<QComboBox *>("asrcDirKind");
    auto *bands = tab.findChild<QTableWidget *>("asrcDirBands");
    auto *drive = tab.findChild<QTableWidget *>("asrcDrive");
    auto *info = tab.findChild<QLabel *>("asrcDirInfo");
    auto *diameter = tab.findChild<QDoubleSpinBox *>("asrcDirDiameter");
    auto *height = tab.findChild<QDoubleSpinBox *>("asrcDirHeight");
    auto *across = tab.findChild<QDoubleSpinBox *>("asrcDirH");
    auto *down = tab.findChild<QDoubleSpinBox *>("asrcDirV");
    check(w.acoustic().sourceDirectivity == D() && bands->rowCount() == 8 && near(number(bands, 0, 3), 3.0, 0.05) && near(number(bands, 7, 1), 180, 1),
          "a cardioid to begin with");
    check(diameter->isHidden() && !tab.findChild<QComboBox *>("asrcDirPattern")->isHidden(), "only the fields of the shape are shown");
    kind->setCurrentIndex(D::Piston);
    check(w.acoustic().sourceDirectivity.kind == D::Piston && !diameter->isHidden() && height->isHidden(), "piston");
    diameter->setValue(300);
    const acoustics::SpeakerBand piston = acoustics::bandFromPiston(0.3, 4000);
    check(near(w.acoustic().sourceDirectivity.diameter_m, 0.3, 1e-12) && near(number(bands, 5, 3), piston.q, 0.051)
              && near(number(bands, 5, 1), piston.coverage_deg(false), 0.51) && near(number(bands, 5, 2), piston.coverage_deg(true), 0.51)
              && near(number(bands, 5, 4), 10 * std::log10(piston.q), 0.051),
          "the table shows the computed values per band");
    kind->setCurrentIndex(D::LineElement);
    across->setValue(110);
    check(!height->isHidden() && !across->isHidden() && down->isHidden() && near(number(bands, 7, 1), 110, 0.51)
              && number(bands, 7, 2) < 10,
          "line element");
    // 見積り: 種類「指向性」の音源は、選んだ形と帯域で変わる
    QVector<Row> &src = w.acoustic().sources;
    src.clear();
    Row front;
    front.kind = Row::Directional;
    front.aim = QStringLiteral("+X");
    front.level_dB = 100;
    src << front;
    w.acoustic().receivers[0].x = 10 * std::cos(M_PI / 6);
    w.acoustic().receivers[0].y = 5;
    w.acoustic().receivers[0].z = 0;
    kind->setCurrentIndex(D::Piston);
    auto *band = tab.findChild<QComboBox *>("asrcDirBand");
    for (int i : { 2, 5 }) {
        band->setCurrentIndex(i);
        check(w.acoustic().sourceDirectivity.band == i
                  && near(number(drive, 0, 4), acoustics::bandFromPiston(0.3, 125.0 * (1 << i)).h[180 + 30], 0.051),
              "the estimate uses the chosen band");
    }
    w.acoustic().sourceDirectivity.diameter_m = 0.3004;
    w.touch();
    band->setCurrentIndex(3);
    check(w.acoustic().sourceDirectivity.diameter_m == 0.3004, "changing the band does not round the diameter");
    diameter->setValue(302);
    check(near(w.acoustic().sourceDirectivity.diameter_m, 0.302, 1e-12), "a small change is stored");
    kind->setCurrentIndex(D::Coverage);
    across->setValue(60);
    check(near(number(drive, 0, 4), -6.0, 0.051) && near(number(drive, 0, 5), 100 - 20 - 6, 0.051), "30 degrees off the axis of a 60 degree horn");
    auto *summary = tab.findChild<QLabel *>("asrcDriveSummary");
    src[0].name = QStringLiteral("BOX7");
    w.touch();
    check(!summary->text().contains("BOX7"), "no warning when the source points at the receiver");
    src[0].aim = QStringLiteral("-X");
    w.touch();
    check(summary->text().contains("BOX7") && near(number(drive, 0, 4), -20, 0.051), "a source that points away is named");
    src[0].aim = QStringLiteral("?");
    w.touch();
    check(drive->item(0, 4)->text() == QString::fromUtf8("—") && near(number(drive, 0, 5), 80, 0.051), "without an aim it is omnidirectional");
    src[0].aim = QStringLiteral("+X");

    // 測定値: 保存した表を読み戻しても同じ
    const QString csv = dir.filePath("box.csv");
    check(tab.saveDirectivity(csv, &err) && !tab.saveDirectivity(dir.filePath("none/x.csv"), &err) && !err.isEmpty(), "the table is saved");
    kind->setCurrentIndex(D::Measured);
    check(drive->item(0, 4)->text() == QString::fromUtf8("—") && bands->item(3, 1)->text() == QString::fromUtf8("—"), "nothing is made up before the data are loaded");
    check(!tab.loadDirectivity({ dir.filePath("missing.csv") }) && info->text().contains("missing.csv") && w.acoustic().pa.models.isEmpty(),
          "a file that is not there is reported");
    check(tab.loadDirectivity({ csv }) && w.acoustic().sourceDirectivity.model == "box" && w.acoustic().pa.models.contains("box")
              && near(number(bands, 3, 1), 60, 0.51) && near(number(bands, 3, 2), 60, 0.51) && near(number(drive, 0, 4), -6.0, 0.051)
              && info->text().contains("361"),
          "the saved table reads back as the same shape");
    kind->setCurrentIndex(D::Piston);
    check(tab.loadDirectivity({ csv }) && w.acoustic().sourceDirectivity.kind == D::Measured && kind->currentIndex() == D::Measured,
          "loading a file selects the measured shape");
    SpeakerSystemPanel hall(&w);
    check(hall.findChild<QTableWidget *>("paTable") && qobject_cast<QComboBox *>(hall.findChild<QTableWidget *>("paTable")->cellWidget(0, 4))->findText("box") >= 0,
          "the hall's loudspeakers can use it too");
    w.acoustic().pa.models.clear();
    w.touch();
    check(bands->item(3, 1)->text() == QString::fromUtf8("—") && tab.findChild<QComboBox *>("asrcDirData")->currentText() == "box",
          "when the data are removed, the page says so");
    std::printf("%d failures\n", g_failures);
    return g_failures;
}
