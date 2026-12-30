// test_heating_panel.cpp — 発熱・SAR・温度の節を、給電の無い平面波の結果ファイルで動かす。
#include "core/Project.h"
#include "io/H5Reader.h"
#include "kernel/FieldHeating.h"
#include "tabs/GeneralTab.h"
#include "tabs/HeatingPanel.h"
#include "tabs/MultiphysicsTab.h"
#include "tabs/SarTab.h"
#include "I18n.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QElapsedTimer>
#include <QFile>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryDir>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <thread>
#include <vector>

#ifdef OFD_USE_HDF5
#include <hdf5.h>
#endif

using namespace ofd;

namespace {
int g_failures = 0;
void check(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    std::fflush(stdout);                  // 落ちたとき、どこまで進んだか分かるように
    if (!ok) ++g_failures;
}
} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTemporaryDir dir;
    Project p;
    SarTab sar(&p);
    MultiphysicsTab multi(&p);
    GeneralTab general(&p);

    // 整合損はポスト処理の matchingloss と同じ項目
    auto *loss = general.findChild<QCheckBox *>("generalMatchingLoss");
    loss->setChecked(true);
    check(p.post().matchingloss, "the matching-loss box sets matchingloss");
    p.post().matchingloss = false;
    p.touch();
    check(!loss->isChecked(), "and follows it");

    // 4 x 4 x 5 セルの組織。上の 1 層は空気
    p.materials().clear();
    p.geometries().clear();
    Material m;
    m.epsr = 40;
    m.esgm = 2;
    p.materials().append(m);
    Geometry g;
    g.shape = 1;
    g.materialId = 2;
    const double q[6] = { 0, 0.04, 0, 0.04, 0, 0.04 };
    for (int i = 0; i < 6; ++i) g.g[i] = q[i];
    p.geometries().append(g);
    for (int d = 0; d < 3; ++d) {
        p.mesh(d).nodes = { 0.0, d == 2 ? 0.05 : 0.04 };
        p.mesh(d).divs = { d == 2 ? 5 : 4 };
    }
    p.planewave().enabled = true;
    QString err;
    check(p.save(dir.filePath("a.ofd"), &err) && p.load(dir.filePath("a.ofd"), &err), "the project is saved next to the result");

    auto *panel = sar.findChild<HeatingPanel *>();
    auto *run = panel->findChild<QPushButton *>("heatingRun");
    auto *status = panel->findChild<QLabel *>("heatingStatus");
    auto *materials = panel->findChild<QTableWidget *>("heatingMaterials");
    auto *table = panel->findChild<QTableWidget *>("heatingTable");
    auto *metrics = sar.findChild<QTableWidget *>("sarMetrics");
    check(multi.findChild<HeatingPanel *>() != nullptr && materials->rowCount() == 2, "both tabs have the section");
    run->click();
    check(!panel->running() && status->text() == I18n::tr(H5Reader::available() ? "ht_e_file" : "ht_e_hdf5"),
          "without a result file it says what to do");
    check(metrics->item(0, 1)->text() == QString::fromUtf8("—"), "no computed SAR yet");

#ifdef OFD_USE_HDF5
    {
        const hid_t f = H5Fcreate(dir.filePath("time_series_data.h5").toLocal8Bit().constData(), H5F_ACC_TRUNC, H5P_DEFAULT, H5P_DEFAULT);
        for (const char *grp : { "/geometry", "/freqdomain", "/metadata" })
            H5Gclose(H5Gcreate2(f, grp, H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT));
        const auto put = [f](const char *name, std::vector<hsize_t> dims, std::vector<double> v) {
            const hid_t sp = dims.empty() ? H5Screate(H5S_SCALAR) : H5Screate_simple(int(dims.size()), dims.data(), nullptr);
            const hid_t ds = H5Dcreate2(f, name, H5T_NATIVE_FLOAT, sp, H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
            H5Dwrite(ds, H5T_NATIVE_DOUBLE, H5S_ALL, H5S_ALL, H5P_DEFAULT, v.data());
            H5Dclose(ds);
            H5Sclose(sp);
        };
        put("/geometry/Xn", { 5 }, { 0, 0.01, 0.02, 0.03, 0.04 });
        put("/geometry/Yn", { 5 }, { 0, 0.01, 0.02, 0.03, 0.04 });
        put("/geometry/Zn", { 6 }, { 0, 0.01, 0.02, 0.03, 0.04, 0.05 });
        put("/freqdomain/freq", { 1 }, { 9e8 });
        put("/freqdomain/E", { 1, 5, 5, 6, 3, 2 }, std::vector<double>(5 * 5 * 6 * 6, 0.0));
        put("/metadata/NFeed", {}, { 0 });
        put("/metadata/IPlanewave", {}, { 1 });
        put("/metadata/Planewave", { 2 }, { 0, 0 });
        put("/metadata/Planewave_pol", {}, { 1 });
        H5Fclose(f);
    }
    // HDF5 はスレッド安全でないので、同時に読んでも順番に呼ばれること
    // (計算を中止してすぐやり直すと、2 つのスレッドが同じファイルを読む)
    {
        std::atomic<int> good{ 0 };
        std::vector<std::thread> crew;
        const QString h5 = dir.filePath("time_series_data.h5");
        for (int k = 0; k < 6; ++k)
            crew.emplace_back([&good, h5] {
                for (int i = 0; i < 200; ++i) {
                    std::vector<float> v;
                    QVector<qlonglong> dims;
                    QVector<double> freq, x, y, z;
                    if (H5Reader::readOuter(h5, "/freqdomain/E", 0, v, dims) && v.size() == 900
                        && H5Reader::readAll(h5, "/freqdomain/freq", freq, dims) && freq.size() == 1
                        && H5Reader::ofdGridCoords(h5, x, y, z) && z.size() == 6)
                        ++good;
                }
            });
        for (std::thread &t : crew) t.join();
        check(good == 1200, "several threads can read results at once");
    }
    int signals_ = 0;
    QObject::connect(panel, &HeatingPanel::resultChanged, [&] { ++signals_; });
    const auto calculate = [&] {
        run->click();
        QElapsedTimer t;
        t.start();
        while (panel->running() && t.elapsed() < 60000) app.processEvents(QEventLoop::AllEvents, 20);
    };
    calculate();
    const HeatingResult *r = panel->result();
    check(r && !r->hasHeat && r->tissue_kg == 0.0 && signals_ == 1 && status->text().contains(I18n::tr("ht_warn_notissue").trimmed()),
          "without a tissue only the heat is known, and it says so");
    // 組織にする: 表の扱い → モデル → 結果は古くなる
    qobject_cast<QComboBox *>(materials->cellWidget(1, 1))->setCurrentIndex(3);
    check(p.materials()[0].thermal.role == 3 && !panel->result() && signals_ == 2, "changing a material drops the old result");
    materials->item(1, 2)->setText("1250");
    materials->item(1, 3)->setText("-5");
    check(p.materials()[0].thermal.density == 1250 && p.materials()[0].thermal.heat == 1000 && materials->item(1, 3)->text() == "1000",
          "a value that makes no sense is put back");
    materials->item(1, 5)->setText("30");
    const bool some = p.materials()[0].thermal.perfusion == 30;
    materials->item(1, 5)->setText("0");
    check(some && p.materials()[0].thermal.perfusion == 0, "a blood flow of zero is allowed");
    calculate();
    r = panel->result();
    // 10 W/m² の平面波: σ|E|²/2ρ = 2·0.5·(2·η0·10)/1250
    const double want = 2 * 376.730313668 * 10 / 1250;
    check(r && std::fabs(r->wholeBody_Wkg / want - 1) < 1e-6 && table->rowCount() >= 6, "SAR of the plane wave");
    check(metrics->item(0, 1)->text() == QString::number(r->sar10g.peak, 'g', 4) + " W/kg"
              && metrics->item(0, 5)->text() == I18n::tr("sar_v_over") && metrics->item(2, 1)->text() != QString::fromUtf8("—"),
          "the metrics table shows the values and the verdict");
    check(panel->findChild<QComboBox *>("heatingQuantity")->count() == 5, "five quantities to draw");
    const QString csv = dir.filePath("d.csv");
    QFile f(csv);
    check(panel->writeCsv(csv, &err) && f.open(QIODevice::ReadOnly), "the distribution is saved");
    const QList<QByteArray> lines = f.readAll().trimmed().split('\n');
    check(lines.size() == 65 && lines[0].trimmed() == "x_m,y_m,z_m,material,heat_W_m3,sar_1g_W_kg,sar_10g_W_kg,rise_after_K,rise_steady_K"
              && std::fabs(lines[1].split(',')[2].toDouble() - 0.005) < 1e-8 && lines[1].split(',')[3] == "2",
          "one line for each cell that is not air");
    check(!panel->writeCsv(dir.filePath("none/d.csv"), &err) && !err.isEmpty(), "a folder that is not there is reported");
    // 代表値。選んだ行だけに入る
    materials->selectRow(0);
    panel->findChild<QPushButton *>("heatingPresetSet")->click();
    check(p.thermal().conductor.role == 3 && p.materials()[0].thermal.density == 1250, "a preset goes to the selected row only");
    // 別の節 (連成解析タブ) も同じ設定を見る
    check(qobject_cast<QComboBox *>(multi.findChild<HeatingPanel *>()->findChild<QTableWidget *>("heatingMaterials")->cellWidget(0, 1))
                  ->currentIndex() == 3,
          "the other tab follows");
    // 実行中にもう一度押すと中止
    run->click();
    check(panel->running(), "running");
    run->click();
    check(!panel->running() && status->text() == I18n::tr("ht_e_cancel") && !panel->result(), "a second click stops it");
    calculate();                          // 止めた計算があとから終わっても、次の計算を終わらせない
    check(panel->result() && panel->result()->hasHeat, "the next calculation is not ended by the stopped one");
    p.clear();
    emit p.loaded();                      // 「新規」と同じ
    check(materials->rowCount() == p.materials().size() + 1, "a new project resets the section");
#endif
    std::printf("%d failures\n", g_failures);
    return g_failures;
}
