// test_ocean_export.cpp — 海洋環境タブの .env 書き出しが、BELLHOP の読むファイルをそろえること。
#include "core/Project.h"
#include "tabs/OceanEnvironmentTab.h"
#include "tabs/UnderwaterTab.h"

#include <QApplication>
#include <QCheckBox>
#include <QFile>
#include <QLabel>
#include <QTemporaryDir>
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
} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Project p;
    UnderwaterOpts &u = p.underwater();
    OceanEnvironmentTab tab(&p);
    auto *note = tab.findChild<QLabel *>("oe_export_note");
    QTemporaryDir dir;
    const auto has = [&](const char *name) { return QFile::exists(dir.filePath(name)); };

    check(note->isHidden(), "nothing is said before the export");
    check(tab.exportEnv(dir.filePath("a.b.env")) && has("a.b.env") && !has("a.b.bty") && !has("a.b.trc") && !note->isHidden()
              && note->text().contains("a.b.env"),
          "a flat case is one file");
    u.bathymetry = { { 0, 100 }, { 5, 150 } };
    u.surfSpecular = false;
    u.surfBragg = true;
    u.sonarDir = 1;
    u.sbpPattern = true;
    check(tab.exportEnv(dir.filePath("c.env")) && has("c.env") && has("c.bty") && has("c.sbp") && has("c.trc")
              && note->text().contains("c.bty") && note->text().contains("c.sbp") && note->text().contains("c.trc"),
          "the files that the .env refers to are written too");
    check(!tab.exportEnv(dir.filePath("none/c.env")) && note->text().contains(".env"), "a failure is reported");

    // 水中音響タブ: 選んだ粗さの損失を数字で出す
    UnderwaterTab uw(&p);
    auto *surf = uw.findChild<QLabel *>("uwx_surf_note");
    u.sonarFreq_kHz = 1.0;
    u.waveHeight_m = 1.0;
    u.ssp = { { 0, 1500 }, { 100, 1500 } };
    p.touch();
    emit p.loaded();
    // k σ = 2π·1000/1500 · 0.25 = 1.0472。15° で 8.686 · 2 · (1.0472 · 0.25882)² = 1.28 dB
    check(surf->text().contains("0.250") && surf->text().contains("1.3 dB"), "the loss per reflection is shown");
    u.surfSpecular = true;
    emit p.loaded();
    check(!surf->text().contains("1.3 dB"), "and not for a specular surface");
    std::printf("%d failures\n", g_failures);
    return g_failures;
}
