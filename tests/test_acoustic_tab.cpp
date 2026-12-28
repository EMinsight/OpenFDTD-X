// test_acoustic_tab.cpp — 音響タブの音源・受音点が計算の読むデータであることと、選んだ指標だけが出ること。
#include "I18n.h"
#include "acoustics/qt/QtAcousticAdapter.h"
#include "acoustics/io/WavWriter.h"
#include "core/Project.h"
#include "io/OfdIO.h"
#include "tabs/AcousticSourceTab.h"
#include "tabs/AcousticTab.h"
#include "core/RoomAcoustics.h"
#include "tabs/RirSummaryPanel.h"
#include "tabs/RoomAcousticsTab.h"
#include "widgets/MiniPlot.h"

#include <QApplication>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryDir>
#include <cmath>
#include <cstdio>
#include <random>

using namespace ofd;

namespace {
int g_failures = 0;
void check(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_failures;
}
QStringList metrics(const QTableWidget *t)      // 「指標@帯域」
{
    QStringList l;
    for (int r = 0; r < t->rowCount(); ++r) l << t->item(r, 0)->text() + '@' + t->item(r, 1)->text();
    return l;
}
QString value(const QTableWidget *t, const QString &metric, const QString &band)
{
    for (int r = 0; r < t->rowCount(); ++r)
        if (t->item(r, 0)->text() == metric && t->item(r, 1)->text() == band) return t->item(r, 2)->text();
    return QString();
}
template <class T> T *byText(QWidget &w, const char *key)
{
    for (T *b : w.findChildren<T *>()) if (b->text() == I18n::tr(key)) return b;
    return nullptr;
}
} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTemporaryDir dir;
    Project p;
    AcousticTab tab(&p);
    AcousticOpts &a = p.acoustic();

    // ── 音源 = 音源一覧の最初の有効な行 ──
    a.sources[0].enabled = false;
    const double oldX = a.srcX_m;
    p.touch();
    auto *note = tab.findChild<QLabel *>("acousticSourceNote");
    check(note && note->text().contains(a.sources[1].name), "the section names the row it edits");
    QLineEdit *pos = nullptr, *aim = nullptr;
    for (QLineEdit *e : tab.findChildren<QLineEdit *>()) {
        if (e->text() == "3, 4.5, 5") pos = e;
        if (e->text() == a.sources[1].aim) aim = e;
    }
    check(pos && aim, "position and aim of that row are shown");
    if (!pos || !aim) return 1;
    pos->setText("1, 2, 1.5");
    emit pos->editingFinished();
    aim->setText("+Y 10");
    emit aim->editingFinished();
    check(a.sources[1].x_m == 1 && a.sources[1].y_m == 2 && a.sources[1].z_m == 1.5 && a.sources[1].aim == "+Y 10" && a.sources[0].x_m == -3,
          "editing changes that row only");
    aim->setText("nowhere");
    emit aim->editingFinished();
    check(a.sources[1].aim == "+Y 10" && aim->text() == "+Y 10", "an aim that cannot be read is put back");
    AcousticSourceTab::syncFeedsFromSources(p);
    check(!p.feeds().isEmpty() && p.feeds()[0].x == 1 && p.feeds()[0].z == 1.5, "and it is what reaches the solver");
    check(a.srcX_m == oldX, "the old key is left as it was read");
    for (AcousticSourceRow &r : a.sources) r.enabled = false;
    p.touch();
    check(!pos->isEnabled() && note->text() == I18n::tr("ac2_src_empty"), "no enabled source");

    // ── 受音点 → 観測点 ──
    a.receivers = { ReceiverRow(), ReceiverRow(), ReceiverRow() };
    a.receivers[0].enabled = false;
    a.receivers[1].x = 2; a.receivers[1].y = 3; a.receivers[1].z = 1.2;
    a.micCount = 3;
    check(AcousticTab::syncProbesFromReceivers(p) == 2 && p.probes().size() == 2 && p.probes()[0].x == 2 && p.probes()[0].y == 3
              && p.probes()[0].z == 1.2 && p.probes()[0].propagation == "+X" && p.probes()[1].propagation.isEmpty(),
          "enabled receivers become the observation points");
    Project back;
    check(OfdIO::parse(OfdIO::serialize(p), back) && back.probes().size() == 2 && back.probes()[1].y == 1.2, "and are written to the .ofd");
    a.receivers[1].enabled = a.receivers[2].enabled = false;
    check(AcousticTab::syncProbesFromReceivers(p) == 0 && p.probes().size() == 2, "nothing enabled changes nothing");

    // ── 選んだ指標の結果: T = 1.0 s の指数減衰する雑音 ──
    auto *run = tab.findChild<QPushButton *>("rirSummaryRun");
    auto *status = tab.findChild<QLabel *>("rirSummaryStatus");
    auto *table = tab.findChild<QTableWidget *>("rirSummaryTable");
    auto *panel = tab.findChild<RirSummaryPanel *>();
    if (!run || !status || !table || !panel) return 1;
    auto *plot = panel->findChild<MiniPlot *>();
    check(!run->isEnabled() && status->text() == I18n::tr("rsum_none") && table->isHidden(), "no RIR is set");
    const int fs = 48000;
    std::mt19937 gen(1);
    acoustics::AudioBuffer wav;
    wav.sampleRateHz = fs;
    wav.channels.assign(1, std::vector<double>(std::size_t(1.6 * fs), 0.0));
    std::vector<double> &x = wav.channels[0];
    const int at = fs / 50;
    for (std::size_t i = at; i < x.size(); ++i)
        x[i] = 0.2 * (double(gen()) / 4294967295.0 - 0.5) * std::pow(10.0, -3.0 * double(i - at) / fs);
    x[at] = 0.9;
    const QString path = dir.filePath("room.wav");
    acoustics::writeWavFile(path.toStdString(), wav);
    p.operaAcoustic().rirPath = path;
    a.rt60 = a.c80 = true;
    a.edt = a.d50 = a.sti = a.lf = false;
    a.thirdOctave = false;
    a.bandRange = 1;
    p.touch();
    check(run->isEnabled() && status->text().contains("room.wav"), "the file to be read is named");
    run->click();
    std::printf("%s\n", qPrintable(metrics(table).join(' ')));
    check(metrics(table) == QStringList({ "T20@500 Hz", "T30@500 Hz", "C80@500 Hz", "T20@1 kHz", "T30@1 kHz", "C80@1 kHz", "T20@2 kHz", "T30@2 kHz", "C80@2 kHz" }),
          "only the chosen metrics in the chosen bands");
    const double t30 = value(table, "T30", "1 kHz").section(' ', 0, 0).toDouble();
    std::printf("T30 %.3f\n", t30);
    check(std::fabs(t30 - 1.0) < 0.05, "T30 of a 1 s decay");
    a.sti = a.edt = a.d50 = a.lf = true;
    a.rt60 = a.c80 = false;
    a.bandRange = 0;
    p.touch();
    check(metrics(table).filter("T30").isEmpty() && metrics(table).contains("EDT@125 Hz") && metrics(table).contains("D50@8 kHz")
              && !metrics(table).join(' ').contains("@63 Hz") && metrics(table).last() == "STI@" + I18n::tr("rsum_wide"),
          "the choice changes the table without a new calculation");
    check(status->text().contains(I18n::tr("rsum_lf")), "where to find LF");
    a.impulseResponse = false;
    p.touch();
    check(plot->isHidden() && !table->isHidden(), "the plot can be left out");
    a.thirdOctave = true;
    p.touch();
    check(table->isHidden() && status->text().contains("room.wav"), "another band width needs a new calculation");
    run->click();
    check(metrics(table).contains("EDT@1.25 kHz"), "one-third octaves");
    QFile::remove(path);
    p.touch();
    check(table->isHidden(), "a file that is gone clears the result");
    run->click();
    check(table->isHidden() && status->text() != I18n::tr("rsum_none") && !status->text().isEmpty(), "and is reported");
    check(RirSummaryPanel::bandInRange(0, 125) && !RirSummaryPanel::bandInRange(0, 100) && !RirSummaryPanel::bandInRange(1, 2500)
              && RirSummaryPanel::bandInRange(2, 16000), "band limits");

    // ── 騒音源の内訳 ──
    {
        Project q;
        AcousticOpts &n = q.acoustic();
        // IEC 61672-1 の表の A 特性: 63 Hz -26.2 / 125 -16.1 / 250 -8.6 / 500 -3.2 / 1k 0 / 2k +1.2 / 4k +1.0
        const double w[7] = { -26.2, -16.1, -8.6, -3.2, 0, 1.2, 1.0 };
        double e = 0;
        for (int b = 0; b < 7; ++b) e += std::pow(10, (n.noiseLevels[b] + w[b]) / 10);
        NoiseSourceRow s;
        s.level_dBA = 20;
        n.noiseSources = { s, s, s };
        n.noiseSources[1].level_dBA = 60;
        n.noiseSources[1].enabled = false;
        roomac::NoiseBudget b = roomac::noiseBudget(n);
        const double two = 20 + 10 * std::log10(2.0);
        check(std::fabs(b.listed_dBA - two) < 1e-9 && b.share[0] == 0.5 && b.share[1] == 0 && std::fabs(b.without_dBA[0] - 20) < 1e-9
                  && std::fabs(b.without_dBA[1] - two) < 1e-9, "two equal sources add 3 dB, a row that is off does not count");
        check(std::fabs(b.measured_dBA - 10 * std::log10(e)) < 0.05 && b.hasUnlisted
                  && std::fabs(std::pow(10, b.unlisted_dBA / 10) + 200 - std::pow(10, b.measured_dBA / 10)) < 1e-6, "the measured A level and what is missing");
        RoomAcousticsTab room(&q);
        auto *list = room.findChild<QTableWidget *>("noiseSourceTable");
        auto *sum = room.findChild<QLabel *>("noiseSourceSum");
        check(list && sum && list->item(0, 4)->text() == "50 %" && list->item(0, 5)->text() == "20.0 dB(A)" && list->item(1, 4)->text() != "0 %"
                  && sum->text().contains("23.0 dB(A)"), "and they are shown");
        if (list) list->item(1, 0)->setCheckState(Qt::Checked);
        check(n.noiseSources[1].enabled && list && list->item(1, 4)->text() == "100 %" && sum->text().contains(I18n::tr("rah_ns_less")), "checking a row updates them");
        for (NoiseSourceRow &r : n.noiseSources) r.enabled = false;
        check(!roomac::noiseBudget(n).any, "nothing checked");
    }
    std::printf("%d failures\n", g_failures);
    return g_failures ? 1 : 0;
}
