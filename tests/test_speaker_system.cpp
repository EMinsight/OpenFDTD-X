// test_speaker_system.cpp — ホール解析タブの拡声用スピーカーの表と自動エイミング。
#include "I18n.h"
#include "core/PaSystem.h"
#include "core/Project.h"
#include "tabs/RoomAcousticsTab.h"
#include "tabs/SpeakerSystemPanel.h"

#include <QApplication>
#include <QComboBox>
#include <QFile>
#include <QLabel>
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
    if (!ok) ++g_failures;
}
enum { On, Id, Kind, Position, Directivity, CoverageH, CoverageV, Q, Azimuth, Elevation, Gain };

QString write(const QTemporaryDir &dir, const QString &name, const QByteArray &text)
{
    QFile f(dir.filePath(name));
    if (!f.open(QIODevice::WriteOnly)) return QString();
    f.write(text);
    return f.fileName();
}
} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTemporaryDir dir;
    Project p;
    AcousticOpts &a = p.acoustic();
    a.roomL = 30; a.roomW = 20; a.roomH = 12;
    a.volume = 7200; a.surface = 2400;
    AbsorptionRow r;
    r.area = 2400;
    r.enabled = true;
    for (double &v : r.alpha) v = 0.2;
    a.absorption = { r };

    RoomAcousticsTab tab(&p);
    auto *panel = tab.findChild<SpeakerSystemPanel *>();
    auto *table = tab.findChild<QTableWidget *>("paTable");
    auto *note = tab.findChild<QLabel *>("paNote");
    auto *aim = tab.findChild<QPushButton *>("paAim");
    auto *reset = tab.findChild<QPushButton *>("paReset");
    auto *remove = tab.findChild<QPushButton *>("paRemove");
    auto *band = tab.findChild<QComboBox *>("paBand");
    auto *what = tab.findChild<QComboBox *>("paQuantity");
    check(panel && table && note && aim && reset && remove && band && what, "the section is there");
    if (!panel || !table) return 1;
    const auto text = [&](int row, int column) { return table->item(row, column)->text(); };
    const auto dirBox = [&](int row) { return qobject_cast<QComboBox *>(table->cellWidget(row, Directivity)); };
    // 画面のどこかに出ている値
    const auto shown = [&](const QString &s) {
        for (QLabel *l : tab.findChildren<QLabel *>()) if (l->text().contains(s)) return true;
        return false;
    };
    const auto mean = [&](int b) { return I18n::tr("rah_sti_avg_v").arg(QString::number(pa::seats(a, pa::layout(a, b), b).stiMean, 'f', 2)); };
    const AcousticOpts::PaSettings none;

    check(table->rowCount() == 5 && text(0, Id) == "L" && dirBox(0)->currentIndex() == 0 && text(0, Q) == "1.0" && !reset->isEnabled()
              && !remove->isEnabled() && a.pa == none && shown(mean(-1)),
          "omnidirectional to start with, and nothing written to the project");
    aim->click();
    check(note->text() == I18n::tr("pas_aim_none") && a.pa == none, "nothing to aim yet");

    // ── 表の編集 ──
    int touched = 0;
    QObject::connect(&p, &Project::changed, [&] { ++touched; });
    table->item(0, CoverageH)->setText("80");
    check(a.pa.speakers["L"].coverageH == 80 && a.pa.speakers["L"].coverageV == 80 && dirBox(0)->currentIndex() == 1 && touched == 1,
          "one angle sets both at first");
    table->item(0, CoverageV)->setText("40");
    check(a.pa.speakers["L"].coverageH == 80 && a.pa.speakers["L"].coverageV == 40 && text(0, Q).toDouble() > 5 && shown(mean(-1)), "then one at a time");
    table->item(0, CoverageV)->setText("abc");
    table->item(0, Gain)->setText("99");
    table->item(0, Azimuth)->setText("200");
    check(a.pa.speakers["L"].coverageV == 40 && a.pa.speakers["L"].gainDb == 0 && !a.pa.speakers["L"].aimed && text(0, CoverageV) == "40"
              && text(0, Gain) == "0",
          "values out of range are put back");
    table->item(0, Gain)->setText("-3.5");
    const QString elevation = text(0, Elevation);
    table->item(0, Azimuth)->setText("15");
    check(a.pa.speakers["L"].gainDb == -3.5 && a.pa.speakers["L"].az == 15 && text(0, Elevation) == elevation && reset->isEnabled(), "gain and aiming");
    table->item(0, CoverageH)->setText("0");
    check(a.pa.speakers["L"].coverageH == 0 && a.pa.speakers["L"].coverageV == 0 && text(0, Q) == "1.0", "0 degrees makes it omnidirectional");
    reset->click();
    check(!a.pa.speakers["L"].aimed && a.pa.speakers["L"].gainDb == -3.5 && !reset->isEnabled(), "back to the default aiming");
    dirBox(0)->setCurrentIndex(0);
    emit dirBox(0)->activated(0);
    table->item(0, Gain)->setText("0");
    check(a.pa == none, "back to the defaults, nothing is left in the project");
    table->item(3, On)->setCheckState(Qt::Checked);
    check(a.pa.speakers["F"].on == 1 && pa::layout(a)[3].on, "the front fill on");
    table->item(3, On)->setCheckState(Qt::Unchecked);
    check(a.pa == none, "and off again");
    emit dirBox(2)->activated(1);
    check(a.pa.speakers["C"].coverageH == 90 && a.pa.speakers["C"].coverageV == 60, "choosing a coverage angle starts at 90 x 60");
    a.pa = none;
    p.touch();
    panel->refresh();

    // ── 測定値の読み込み ──
    QByteArray csv = "plane,angle,500,1000,4000";
    for (int d = 0; d <= 180; d += 15)
        for (const char *plane : { "H", "V" }) {
            const double k = plane[0] == 'V' ? 3 : 1;
            csv += QStringLiteral("\n%1,%2,%3,%4,%5").arg(plane).arg(d).arg(90 - 0.05 * k * d).arg(90 - 0.1 * k * d).arg(90 - 0.12 * k * d).toLatin1();
        }
    const QString box = write(dir, "Box 1.csv", csv);
    table->selectRow(1);
    check(panel->importFiles({ box }) && a.pa.models.contains("Box 1") && a.pa.speakers.size() == 1 && a.pa.speakers["R"].model == "Box 1"
              && dirBox(1)->currentText() == "Box 1" && dirBox(1)->count() == 3 && remove->isEnabled(),
          "a CSV goes to the selected loudspeaker");
    check(note->text().contains("Box 1") && note->text().contains(I18n::tr("pas_v_n").arg(25)) && note->text().contains("500")
              && note->text().contains("4000"),
          "what was read is reported");
    const acoustics::SpeakerBand mid = pa::layout(a)[1].band;
    check(text(1, CoverageH) == QString::number(mid.coverage_deg(false), 'f', 0) && !(table->item(1, CoverageH)->flags() & Qt::ItemIsEditable)
              && (table->item(0, CoverageH)->flags() & Qt::ItemIsEditable),
          "the coverage of measured data is shown, not edited");
    band->setCurrentIndex(6);
    check(text(1, CoverageH) == QString::number(pa::layout(a, 5)[1].band.coverage_deg(false), 'f', 0) && text(1, CoverageH).toDouble() < 105
              && mid.coverage_deg(false) > 120 && shown(mean(5)),
          "the values follow the band");
    band->setCurrentIndex(0);
    table->clearSelection();
    a.pa.speakers.clear();
    panel->refresh();
    check(panel->importFiles({ box }) && a.pa.speakers.size() == 4 && !a.pa.speakers.contains("F"), "with no selection, all active loudspeakers get it");

    QStringList files;
    QDir(dir.path()).mkpath("horn");
    for (int d = 0; d <= 90; d += 45)
        files << write(dir, QStringLiteral("horn/h hor %1.frd").arg(d), QStringLiteral("100 %1 0\n16000 %1 0\n").arg(90 - d / 5).toLatin1());
    check(panel->importFiles(files) && a.pa.models.contains("horn") && a.pa.models["horn"].horizontal.angle_deg.size() == 5
              && note->text().contains(I18n::tr("pas_v_none")),
          "one response per angle, named after the folder");
    const AcousticOpts::PaSettings kept = a.pa;
    check(!panel->importFiles({ write(dir, "bad.csv", "angle,500\n0,1\nx,2\n") }) && note->text().contains("row 2") && a.pa == kept, "a broken file changes nothing");
    check(!panel->importFiles({ dir.filePath("none.csv") }) && note->text().contains("none.csv"), "a missing file");
    remove->click();
    check(a.pa == none && text(1, Q) == "1.0", "removing the data");

    // ── 自動エイミング ──
    for (int row = 0; row < 3; ++row) { table->item(row, CoverageH)->setText("60"); table->item(row, CoverageV)->setText("40"); }
    const double before = pa::seats(a, pa::layout(a)).stiLow;
    aim->click();
    const double after = pa::seats(a, pa::layout(a)).stiLow;
    std::printf("worst tenth %.3f -> %.3f: %s\n", before, after, note->text().toUtf8().constData());
    check(after > before && a.pa.speakers["L"].aimed && a.pa.speakers["C"].aimed && !a.pa.speakers.contains("T")
              && a.pa.speakers["L"].az == -a.pa.speakers["R"].az && note->text().contains(QString::number(after, 'f', 3)),
          "aiming is written to the project");
    const double score = pa::seats(a, pa::layout(a)).score();
    aim->click();
    check(pa::seats(a, pa::layout(a)).score() >= score, "a second time does no harm");
    check(shown(I18n::tr("rah_pa_spread").arg(QString::number(pa::seats(a, pa::layout(a)).stiLow, 'f', 2),
                                              QString::number(pa::seats(a, pa::layout(a)).directStd, 'f', 1))),
          "the map follows");
    // 後ろ向きに置いても客席を向くところまで戻る (今の向きの近くだけを探さない)。
    // 角度は ±180° に収まり、左右の音量が違うときは左右対称に縛らない
    const double good = pa::seats(a, pa::layout(a)).score();
    const auto aimed = [&](double azL, double azR, double gainR) {
        QVector<PaSpeaker> sp = pa::layout(a);
        for (PaSpeaker &s : sp) {
            if (s.id == "L") s.az = azL;
            if (s.id == "R") { s.az = azR; s.gainDb = gainR; }
        }
        pa::optimiseAim(a, &sp, -1);
        return sp;
    };
    const auto backwards = aimed(179, -179, 0);
    check(pa::seats(a, backwards).score() > good - 0.01, "speakers facing the wall find the seats");
    bool wrapped = true;
    for (double az : { 175.0, 179.0, -179.0 }) for (const PaSpeaker &s : aimed(az, -az, 0)) wrapped &= std::fabs(s.az) <= 180;
    check(wrapped, "angles stay within half a turn");
    const auto uneven = aimed(20, -20, -6);
    check(backwards[0].az == -backwards[1].az && (uneven[0].az != -uneven[1].az || uneven[0].el != uneven[1].el),
          "only speakers with the same level are mirrored");

    what->setCurrentIndex(1);
    check(shown(mean(-1)), "the direct sound level can be shown instead");
    // 別のプロジェクトを開いたとき
    a.pa = none;
    emit p.loaded();
    check(text(0, Q) == "1.0" && shown(mean(-1)), "loading refreshes the table");
    std::printf("%d failures\n", g_failures);
    return g_failures ? 1 : 0;
}
