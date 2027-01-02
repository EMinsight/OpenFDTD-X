// test_spatial_rir_panel.cpp — 鏡像法の RIR の欄と、音源モデリングタブのレンダリングを動かす。
#include "I18n.h"
#include "acoustics/core/AirAbsorption.h"
#include "acoustics/core/HeadMicrophone.h"
#include "acoustics/qt/QtAcousticAdapter.h"
#include "core/Project.h"
#include "core/RoomAcoustics.h"
#include "io/H5Reader.h"
#include "io/SofaIO.h"
#include "kernel/SpatialRirJob.h"
#include "tabs/SourceMotionBox.h"
#include "tabs/AcousticSourceTab.h"
#include "tabs/AcousticTab.h"
#include "tabs/AuralRender.h"
#include "tabs/SpatialRirPanel.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>

using namespace ofd;
using acoustics::AudioBuffer;

namespace {
int g_failures = 0;
void check(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_failures;
}
bool near(double a, double b, double tol) { return std::fabs(a - b) <= tol; }

AbsorptionRow row(AbsorptionRow::Role role, double area, double a500, bool on = true)
{
    AbsorptionRow r;
    r.role = role;
    r.area = area;
    r.enabled = on;
    for (int b = 0; b < 6; ++b) r.alpha[b] = b == 2 ? a500 : 0.1;
    return r;
}
// 最初に max の 1/10 を越えるサンプル
int onset(const std::vector<double> &x)
{
    double m = 0.0;
    for (double v : x) m = std::max(m, std::fabs(v));
    for (std::size_t i = 0; i < x.size(); ++i) if (std::fabs(x[i]) > 0.1 * m) return int(i);
    return -1;
}

// 合成の SOFA (tests/data/sofa/make.py)。向き d の耳 e のパルスは、大きさ 1 + 0.5c、(24 − 12c) サンプル目 (c = ±y)
void readsSofa(const QString &name, std::size_t nearer, double distance)
{
    const QString file = QStringLiteral(OFDX_TEST_DATA "/sofa/") + name;
    SofaHead h;
    const SofaProblem s = readSofaHead(file, &h);
    if (!H5Reader::available()) { check(s == SofaProblem::NoHdf5, "a build without HDF5 says so"); return; }
    check(s == SofaProblem::None && h.impulses.direction.size() == 61 * 3 && h.nearer.size() == nearer && near(h.distance_m, distance, 1e-9)
              && h.impulses.sampleRateHz == 48000 && h.impulses.taps == 64, "the size of the file");
    double worst = 0, front = 0;
    for (std::size_t i = 0; i < h.impulses.direction.size() / 3; ++i) {
        const double *d = &h.impulses.direction[3 * i], len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        front = std::max(front, d[0] / len);
        for (int e = 0; e < 2; ++e) {
            const double c = (e ? -1 : 1) * d[1] / len, late = h.impulses.delaySamples.empty() ? 0 : h.impulses.delaySamples[2 * i + std::size_t(e)];
            for (int k = 0; k < 64; ++k)
                worst = std::max(worst, std::fabs(h.impulses.impulse[(2 * i + std::size_t(e)) * 64 + std::size_t(k)]
                                                  - (1 + 0.5 * c) * std::exp(-0.5 * std::pow((k - (24 - 12 * c - late)) / 1.5, 2))));
        }
    }
    check(worst < 1e-6 && near(front, 1, 1e-9), "every response belongs to its direction and ear");
}
} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTemporaryDir dir;
    typedef AbsorptionRow R;
    typedef SpatialRirStatus St;

    // ── 面の吸音率 (手計算) ──
    {
        AcousticOpts a;
        a.occupancy = 0;                  // 空席 0.70
        const double size[3] = { 10, 8, 5 };          // 表面積 340 m²
        double f[6][6];
        a.absorption = { row(R::Floor, 60, 0.1), row(R::Audience, 20, 0.8), row(R::Ceiling, 80, 0.3),
                         row(R::SideWall, 100, 0.2), row(R::RearWall, 80, 0.4) };
        check(roomac::faceAbsorption(a, size, f) && near(f[0][2], 0.4, 1e-12) && near(f[1][2], 0.4, 1e-12)
                  && near(f[2][2], 0.2, 1e-12) && near(f[3][2], 0.2, 1e-12) && near(f[5][2], 0.3, 1e-12)
                  && near(f[4][2], (60 * 0.1 + 20 * 0.56) / 80, 1e-12) && near(f[5][0], 0.1, 1e-12),
              "each face gets its own rows, the seats weighted by area and occupancy");
        a.absorption << row(R::Other, 34, 0.5) << row(R::Air, 1000, 1.0) << row(R::Ceiling, 500, 0.9, false);
        check(roomac::faceAbsorption(a, size, f) && near(f[5][2], 0.35, 1e-12) && near(f[2][2], 0.25, 1e-12),
              "'other' surfaces are spread over the room; air and disabled rows are not walls");
        a.absorption = { row(R::Ceiling, 80, 0.3), row(R::Other, 10, 0.6) };
        check(roomac::faceAbsorption(a, size, f) && near(f[5][2], 0.3, 1e-12) && near(f[0][2], 0.6, 1e-12),
              "a face without rows takes 'other'");
        a.absorption = { row(R::Ceiling, 80, 0.3), row(R::Floor, 20, 0.7) };
        check(roomac::faceAbsorption(a, size, f) && near(f[2][2], 0.38, 1e-12), "or the mean of the rows");
        a.absorption = { row(R::Air, 80, 0.3) };
        check(!roomac::faceAbsorption(a, size, f), "nothing to use");
    }

    // ── 室: 原点が角に無い 8 x 6 x 3 m ──
    Project p;
    AcousticTab tab(&p);
    AcousticSourceTab source(&p);
    auto *panel = tab.findChild<SpatialRirPanel *>();
    auto *run = panel->findChild<QPushButton *>("spatialRun");
    auto *status = panel->findChild<QLabel *>("spatialStatus");
    auto *table = panel->findChild<QTableWidget *>("spatialTable");
    const double lo[3] = { -2, 1, 0 }, hi[3] = { 6, 7, 3 };
    for (int d = 0; d < 3; ++d) { p.mesh(d).nodes = { lo[d], hi[d] }; p.mesh(d).divs = { 10 }; }
    p.geometries().clear();
    p.feeds().clear();
    p.probes().clear();
    AcousticOpts &a = p.acoustic();
    a.absorption = { row(R::Other, 100, 0.4) };
    for (double &v : a.absorption[0].alpha) v = 0.4;
    a.sampleRate = 48000;
    const auto fails = [&](const char *key, const char *what) {
        p.touch();
        run->click();
        const QString t = I18n::tr(key);
        check(!panel->running() && status->text() == (t.contains("%1") ? t.arg(1) : t), what);
    };
    fails("srir_e_nosource", "no source");
    Feed f;
    f.x = 4; f.y = 5; f.z = 1.6;
    p.feeds() << f;
    fails("srir_e_norecv", "no receiver");
    Probe r;
    r.x = 0; r.y = 3.2; r.z = 1.3;
    p.probes() << r;
    p.feeds()[0].x = 6.5;
    fails("srir_e_srcout", "a source outside the room");
    p.feeds()[0].x = 4;
    p.probes()[0].y = 0.5;
    fails("srir_e_rcvout", "a receiver outside the room");
    p.probes()[0].y = 3.2;
    a.feedDrives.resize(1);
    a.feedDrives[0].directivity = QJsonValue(0.5);
    fails("srir_e_dir", "a directional source needs an aim");
    a.feedDrives[0].directivity = QJsonValue(1.5);
    fails("srir_e_dir", "and a possible pattern");
    a.feedDrives.clear();
    AcousticOpts::RoomFill fill;
    a.roomFills << fill;
    fails("srir_e_box", "a room that is not a box");
    a.roomFills[0].extra["enabled"] = false;
    SpatialRirJob job;
    check(prepareSpatialRir(p, &job) == St::Ok, "a disabled fill does not matter");
    a.roomFills.clear();
    const QVector<AbsorptionRow> rows = a.absorption;
    a.absorption.clear();
    fails("srir_e_abs", "no absorption");
    a.absorption = rows;

    // ── プロジェクトからの読み方 ──
    a.multiSource = false;
    Feed f2 = f;
    f2.x = 0; f2.y = 6;
    p.feeds() << f2;
    a.feedDrives.resize(2);
    a.feedDrives[1].gain = 0.5;
    a.feedDrives[1].delaySec = 0.01;
    a.feedDrives[1].directivity = QJsonArray{ 1.0, 0.7, 0.5 };
    a.feedDrives[1].hasAim = true;
    a.feedDrives[1].aim[1] = -1;
    a.ga.hasTemp = a.ga.hasHumid = true;
    a.ga.temperatureC = 10;
    a.ga.humidityPct = 30;
    check(prepareSpatialRir(p, &job) == St::Ok && job.sources.size() == 1 && near(job.room.size[0], 8, 1e-12)
              && near(job.sources[0].pos[0], 6, 1e-12) && near(job.sources[0].pos[1], 4, 1e-12) && near(job.receiver[0], 2, 1e-12)
              && near(job.config.facing_deg, std::atan2(1.8, 4) * 180 / 3.14159265358979, 1e-9) && near(job.room.soundSpeed, roomac::soundSpeed(10), 1e-12)
              && near(job.room.airDbPerM[6], acoustics::air::absorptionDbPerM(8000, 10, 30, 101.325), 1e-15)
              && near(job.room.alpha[3][7], 0.4, 1e-12),
          "the room is measured from the corner of the mesh, with the first source only");
    a.multiSource = true;
    a.ga.hasAir = true;
    a.ga.airAbsorption = false;
    check(prepareSpatialRir(p, &job) == St::Ok && job.sources.size() == 2 && job.sources[1].gain == 0.5 && job.sources[1].delaySeconds == 0.01
              && job.sources[1].a[0] == 1.0 && job.sources[1].a[1] == 0.7 && job.sources[1].a[7] == 0.5 && job.sources[1].aim[1] == -1
              && job.room.airDbPerM[7] == 0.0,
          "all sources with their gain, delay, pattern and aim; air absorption can be off");
    check(job.room.scatter[0][0] == 0.1 && job.room.scatter[0][7] == 0.1, "the scattering of the external solver, 0.1 by default");
    {   // 面ごとの散乱係数は、その面だけに効く。結果の古さの判定にも入る
        const QVector<AbsorptionRow> keep = a.absorption;
        const QString was = spatialInputKey(job.room, job.sources);
        a.absorption << row(AbsorptionRow::Ceiling, 80, 0.4) << row(AbsorptionRow::Floor, 80, 0.4);
        const bool plain = prepareSpatialRir(p, &job) == St::Ok && job.room.scatter[5][3] == 0.1;
        const QString before = spatialInputKey(job.room, job.sources);
        a.absorption[a.absorption.size() - 2].extra["scattering"] = 0.6;
        check(plain && prepareSpatialRir(p, &job) == St::Ok && job.room.scatter[5][3] == 0.6
              && job.room.scatter[4][3] == 0.1 && spatialInputKey(job.room, job.sources) != before,
              "a value of the ceiling acts on the ceiling only");
        a.absorption = keep;
        check(prepareSpatialRir(p, &job) == St::Ok && spatialInputKey(job.room, job.sources) == was, "and the room value is back");
    }
    a.ga.scatteringIsArray = true;
    p.ofdxExtra()["acoustic"] = QJsonObject{ { "ga", QJsonObject{ { "scattering", QJsonArray{ 0.1, 0.2, 0.3, 0.4, 0.5, 0.6 } } } } };
    check(prepareSpatialRir(p, &job) == St::Ok && job.room.scatter[0][1] == 0.2 && job.room.scatter[0][5] == 0.6 && job.room.scatter[0][7] == 0.6,
          "or the values per band in the file");
    p.touch();
    auto *scatter = panel->findChild<QDoubleSpinBox *>("spatialScatter");
    check(!scatter->isEnabled(), "which cannot be edited here");
    p.ofdxExtra() = QJsonObject();
    a.feedDrives.clear();
    p.feeds().removeLast();
    a.multiSource = false;
    a.ga = AcousticOpts::GaParams();
    p.touch();
    check(scatter->isEnabled() && scatter->value() == 0.1, "the usual value again");
    scatter->setValue(0.0);
    check(a.ga.scattering == 0.0 && a.ga.hasScattering, "the control writes to the project");

    // ── 計算 ──
    const auto wait = [&](const auto &busy) {
        QElapsedTimer t;
        t.start();
        while (busy() && t.elapsed() < 120000) app.processEvents(QEventLoop::AllEvents, 20);
    };
    const auto calculate = [&] { run->click(); wait([&] { return panel->running(); }); };
    calculate();
    const SpatialRirResult *q = panel->result();
    check(q && q->rir.rir.channelCount() == 2 && q->rir.rir.sampleRateHz == 48000, "binaural by default");
    if (!q) return 1;
    const double c = roomac::soundSpeed(20);
    check(near(q->rir.directSeconds, std::sqrt(16 + 1.8 * 1.8 + 0.09) / c, 1e-9) && std::abs(onset(q->rir.rir.channels[0]) - onset(q->rir.rir.channels[1])) <= 1,
          "facing the source, both ears hear it together");
    double t30 = 0;
    for (const acoustics::BandMetricsResult &b : q->analysis.bands) if (b.band.centerHz == 1000 && !b.band.fullBand) t30 = b.metrics.t30.value;
    // 一様な吸音の Eyring: 0.161 V / (S·−ln(1−α)) = 0.252 s。散乱が無いと、長い方向の往復が残って長くなる
    const double eyring = 24 * std::log(10.0) / c * 144 / (180 * -std::log(0.6));
    // エネルギーを足した見込みよりは少し長い (向かい合う壁の間の往復は、後になるほど波面がそろう)
    const double specular = 2 * (specularDecayTime(q->job.room, 3, 35) - specularDecayTime(q->job.room, 3, 5));
    std::printf("T30 %.3f, specular %.3f, Eyring %.3f\n", t30, specular, eyring);
    check(near(q->job.predictedRt[3], eyring, 0.02 * eyring) && t30 > eyring && t30 > 0.95 * specular && t30 < 1.3 * specular,
          "the reverberation time is the one of specular reflections, longer than Eyring's");
    scatter->setValue(0.5);
    check(!panel->result(), "another scattering drops the result");
    calculate();
    q = panel->result();
    for (const acoustics::BandMetricsResult &b : q->analysis.bands) if (b.band.centerHz == 1000 && !b.band.fullBand) t30 = b.metrics.t30.value;
    check(near(t30, eyring, 0.1 * eyring), "with scattering walls it is Eyring's");
    check(table->rowCount() == 10 && table->item(0, 1)->text().endsWith(" s") && table->item(9, 1)->text() == QString::number(q->spatial.bqi(), 'f', 2)
              && table->item(5, 1)->text() == QString::number(q->spatial.lf, 'f', 2),
          "ten quantities");
    check(status->text() == I18n::tr("srir_done").arg(q->rir.paths).arg(q->rir.maxOrder).arg(QString::number(q->rir.rir.durationSeconds(), 'f', 2)).arg(2),
          "the status line has no warning");

    // 指標は、書き出す RIR と同じ長さのモノラルから
    {
        SpatialRirJob mono = q->job;
        mono.config.format = acoustics::SpatialFormat::Mono;
        mono.config.durationSeconds = q->rir.rir.durationSeconds();
        const SpatialRirResult x = runSpatialRir(mono, false);
        const std::vector<double> &y = x.rir.rir.channels[0];
        const auto z = acoustics::RirAnalyzer().analyze(acoustics::ArrayView<const double>(y.data(), y.size()), 48000);
        bool same = z.success() && z.value().bands.size() == q->analysis.bands.size() && !q->analysis.bands.empty();
        for (std::size_t i = 0; same && i < z.value().bands.size(); ++i)
            same = near(z.value().bands[i].metrics.ts.value, q->analysis.bands[i].metrics.ts.value, 1e-12);
        check(same, "the quantities come from a mono response of the same length");
    }
    SpatialRirResult cut = *q;
    cut.rir.shortened = true;
    check(SpatialRirPanel::warnings(*q).isEmpty() && SpatialRirPanel::warnings(cut).startsWith(I18n::tr("srir_w_short").left(8)),
          "a response that was cut off is reported");

    // 関係の無い変更では残り、関係する変更では消える
    p.materials() << Material();
    p.touch();
    check(panel->result() == q, "an unrelated change keeps the result");
    a.absorption[0].alpha[3] = 0.3;
    p.touch();
    check(!panel->result() && status->text() == I18n::tr("srir_idle"), "a change of the absorption drops it");
    // 音源を左に: +x を向いたまま音源は +y → 左耳が先
    a.imageSource.faceSource = false;
    p.probes()[0].x = 4; p.probes()[0].y = 2;
    Geometry g;
    p.geometries() << g;
    p.touch();
    calculate();
    q = panel->result();
    const double sphereIacc = q ? q->spatial.iaccEarly : 0;
    const int itd = q ? onset(q->rir.rir.channels[1]) - onset(q->rir.rir.channels[0]) : 0;
    check(itd > 25 && itd < 45, "a source on the left reaches the left ear 0.5 to 0.9 ms earlier");
    check(q && status->text().contains(I18n::tr("srir_w_objects").arg(1)), "objects in the room are reported");
    p.geometries().clear();
    p.touch();

    // ── 測定した頭 (SOFA) ──
    readsSofa("plain.sofa", 0, 1.2);
    readsSofa("turned.sofa", 1, 1.0);
    auto *head = panel->findChild<QComboBox *>("spatialHead");
    check(head->currentIndex() == 0, "a rigid sphere at first");
    const auto withHead = [&](const QString &file) {
        a.imageSource.hrtf = file;
        p.touch();
        check(!panel->result() && head->currentIndex() == 1 && head->itemText(1).contains(QFileInfo(file).fileName()), "the chosen file is shown");
        calculate();
        return panel->result();
    };
    const auto problem = [&](const QString &file, int number, const char *what) {
        check(!withHead(file) && status->text() == I18n::tr(qPrintable(QStringLiteral("srir_h_e%1").arg(number))), what);
    };
    const QString data = QStringLiteral(OFDX_TEST_DATA "/sofa/");
    if (H5Reader::available()) {
        q = withHead(data + "plain.sofa");
        {
            // ダミーヘッドのマイクの平坦化は、球ではなく、選んだファイルの頭から作る
            QTemporaryDir d;
            acoustics::AudioBuffer click, got[2];
            click.sampleRateHz = 48000;
            click.channels.assign(1, std::vector<double>(2000, 0.0));
            click.channels[0][0] = 0.5;
            AuralRenderJob job;
            job.dryPath = d.filePath("click.wav");
            check(QtAcousticAdapter::writeWav(job.dryPath, click, acoustics::WavSampleFormat::Float32).success()
                      && prepareSpatialRir(p, &job.spatial, true) == SpatialRirStatus::Ok, "a click for the chosen head");
            job.format = acoustics::WavSampleFormat::Float32;
            job.mic.noise_dBA = 0;
            bool done = true, used = false;
            std::shared_ptr<const acoustics::MeasuredHead> chosenHead;
            for (int i = 0; i < 2; ++i) {
                job.mic.on = i == 1;
                job.outPath = d.filePath(QString::number(i) + ".wav");
                const AuralRenderResult r = renderAural(job);
                const auto w = QtAcousticAdapter::readWav(job.outPath);
                done = done && r.ok && w.success();
                if (w.success()) got[i] = w.value();
                chosenHead = r.rir.job.config.measured;
                used = r.microphone;
            }
            check(done && used && chosenHead, "the microphones work with a measured head");
            const auto fir = acoustics::diffuseFieldEqualizer(acoustics::SphericalHead(), chosenHead, 48000), ball = acoustics::diffuseFieldEqualizer(acoustics::SphericalHead(), nullptr, 48000);
            const auto at = [](const std::vector<double> &x, double f) {
                std::complex<double> s;
                for (std::size_t k = 0; k < x.size(); ++k) s += x[k] * std::polar(1.0, -2 * 3.14159265358979323846 * f / 48000 * double(k));
                return s;
            };
            double worst = 0, other = 0;
            for (double f = 200; done && fir.success() && f < 14000; f *= 1.4)
                for (int e = 0; e < 2; ++e) {
                    const std::complex<double> g = at(got[1].channels[std::size_t(e)], f) / at(got[0].channels[std::size_t(e)], f);
                    worst = std::max(worst, std::abs(g / at(fir.value(), f) - 1.0));
                    other = std::max(other, std::abs(g / at(ball.value(), f) - 1.0));
                }
            std::printf("microphones with the chosen head: %.1e from its filter, %.1e from that of a sphere\n", worst, other);
            check(done && worst < 1e-3 && other > 0.05, "and are equalised for that head");
        }
        // 音源は正面から見て左。c = 向きの y 成分で、左右の差は 24c サンプル、比は (1 + c/2) / (1 − c/2)。
        // パルスの幅は 1.5 サンプルなので、頂点が標本の間に来ると最大の標本は 5 % まで低い
        const double dx = p.feeds()[0].x - p.probes()[0].x, dy = p.feeds()[0].y - p.probes()[0].y, dz = p.feeds()[0].z - p.probes()[0].z;
        const double side = dy / std::sqrt(dx * dx + dy * dy + dz * dz);
        const int lag = q ? onset(q->rir.rir.channels[1]) - onset(q->rir.rir.channels[0]) : 0;
        const double ratio = q ? *std::max_element(q->rir.rir.channels[0].begin(), q->rir.rir.channels[0].begin() + onset(q->rir.rir.channels[0]) + 20)
                                 / *std::max_element(q->rir.rir.channels[1].begin(), q->rir.rir.channels[1].begin() + onset(q->rir.rir.channels[1]) + 20) : 0;
        std::printf("SOFA: lag %d, ratio %.2f, IACC %.3f, side %.3f\n", lag, ratio, q ? q->spatial.iaccEarly : 0, side);
        check(side > 0.9 && std::fabs(lag - 24 * side) <= 1.01 && near(ratio, (1 + side / 2) / (1 - side / 2), 0.17), "the measured head gives its own time and level difference");
        check(status->text().contains(I18n::tr("srir_h_used").arg(61)) && status->text().contains(I18n::tr("srir_h_gap").arg(29))
                  && !status->text().contains(I18n::tr("srir_h_near").section("%1", 0, 0)) && table->item(7, 2)->text() == I18n::tr("srir_n_iacc_m"),
              "and the screen says which head was used");
        const double iacc = q ? q->spatial.iaccEarly : 0;
        std::printf("IACC: sphere %.3f\n", sphereIacc);
        check(std::fabs(iacc - sphereIacc) > 0.01, "the interaural correlation is the one of the measured head");
        q = withHead(data + "turned.sofa");
        check(q && status->text().contains(I18n::tr("srir_h_near").arg(1).arg("50")) && !status->text().contains(I18n::tr("srir_h_skip").section("%1", 0, 0)) && near(q->spatial.iaccEarly, iacc, 1e-4), "the same head, written another way, hears the same");
        problem(data + "room.sofa", 4, "a room response is refused");
        problem(QStringLiteral(OFDX_TEST_DATA "/dipole.ofd"), 3, "another file is refused");
        problem(dir.filePath("none.sofa"), 2, "a missing file is refused");
    } else {
        problem(data + "plain.sofa", 1, "a build without HDF5 says so on the screen");
    }
    // ── 室の応答を SOFA に書く ──
    {
        const AcousticOpts::ImageSource keep = a.imageSource;
        const bool many = a.multiSource;
        const QVector<Feed> feeds = p.feeds();
        const QVector<Probe> probes = p.probes();
        const auto drives = a.feedDrives;
        const AcousticOpts::GaParams ga = a.ga;
        auto *button = panel->findChild<QPushButton *>("spatialSofa");
        a.imageSource.hrtf.clear();
        a.imageSource.faceSource = false;
        a.imageSource.facing_deg = 30;
        a.imageSource.duration_s = 0.2;
        a.multiSource = true;
        Feed second = feeds[0];
        second.x = 0.5 * (p.mesh(0).min() + p.mesh(0).max()) + 0.3;
        p.feeds() = { feeds[0], second };
        Probe other = probes[0];
        other.z += 0.2;
        other.x += 0.1;
        p.probes() = { probes[0], other };
        AcousticOpts::FeedDrive plain, aimed;
        aimed.gain = 0.5;
        aimed.directivity = 0.5;
        aimed.hasAim = true;
        aimed.aim[0] = 0; aimed.aim[1] = 3; aimed.aim[2] = 4;
        a.feedDrives = { plain, aimed };
        const auto write = [&](acoustics::SpatialFormat f, const QString &file) {
            a.imageSource.format = int(f);
            p.touch();
            panel->exportSofa(file);
            QElapsedTimer t;
            t.start();
            while (panel->exporting() && t.elapsed() < 60000) QApplication::processEvents(QEventLoop::AllEvents, 20);
        };
        const QString file = dir.filePath(QString::fromUtf8("out.sofa"));
        const auto get = [&](const char *name, QVector<qlonglong> want) {
            QVector<double> v;
            QVector<qlonglong> dims;
            check(H5Reader::readAll(file, QLatin1Char('/') + QLatin1String(name), v, dims) && dims == want, name);
            return v;
        };
        if (H5Reader::available()) {
            const double d30 = qDegreesToRadians(30.0);
            for (acoustics::SpatialFormat f : { acoustics::SpatialFormat::Ambisonics1, acoustics::SpatialFormat::Binaural, acoustics::SpatialFormat::Mono }) {
                write(f, file);
                const int r = f == acoustics::SpatialFormat::Mono ? 1 : f == acoustics::SpatialFormat::Binaural ? 2 : 4;
                check(status->text().contains(I18n::tr("srir_sofa_done").section("%1", 0, 0)) && QFile::exists(file) && !QFile::exists(file + ".part"), "a SOFA file is written");
                QVector<qlonglong> dims;
                QVector<double> ir;
                check(H5Reader::readAll(file, "/Data.IR", ir, dims) && dims.size() == 3 && dims[0] == 4 && dims[1] == r, "four pairs, and the channels");
                const int n = dims.size() == 3 ? int(dims[2]) : 0;
                const QVector<double> at = get("ListenerPosition", { 4, 3 }), from = get("SourcePosition", { 4, 3 }), view = get("ListenerView", { 4, 3 }),
                                      aim = get("SourceView", { 4, 3 }), up = get("SourceUp", { 4, 3 }), ear = get("ReceiverPosition", { r, 3, 1 }),
                                      low = get("RoomCornerA", { 1, 3 }), high = get("RoomCornerB", { 1, 3 }), rate = get("Data.SamplingRate", { 1 });
                QString kind;
                H5Reader::readStringAttribute(file, "/ReceiverPosition", "Type", &kind);
                check(kind == (r == 4 ? "spherical harmonics" : "spherical"), "what the channels are");
                if (r == 2 && ear.size() == 6) check(near(ear[0], 100, 1e-9) && near(ear[3], -100, 1e-9) && near(ear[2], 0.0875, 1e-9), "the left ear comes first");
                bool places = at.size() == 12 && from.size() == 12 && view.size() == 12 && aim.size() == 12 && up.size() == 12 && low.size() == 3 && high.size() == 3;
                for (int i = 0; places && i < 4; ++i) {
                    const Feed &s = p.feeds()[i / 2];
                    const Probe &q = p.probes()[i % 2];
                    const double want[5][3] = { { q.x, q.y, q.z }, { s.x, s.y, s.z }, { std::cos(d30), std::sin(d30), 0 },
                                                { i < 2 ? 1.0 : 0.0, i < 2 ? 0.0 : 0.6, i < 2 ? 0.0 : 0.8 }, { 0, i < 2 ? 0.0 : -0.8, i < 2 ? 1.0 : 0.6 } };
                    for (int k = 0; k < 3; ++k)
                        places = places && near(at[3 * i + k], want[0][k], 1e-9) && near(from[3 * i + k], want[1][k], 1e-9) && near(view[3 * i + k], want[2][k], 1e-9)
                                 && near(aim[3 * i + k], want[3][k], 1e-9) && near(up[3 * i + k], want[4][k], 1e-9)
                                 && near(low[k], p.mesh(k).min(), 1e-9) && near(high[k], p.mesh(k).max(), 1e-9);
                }
                check(places, "positions and directions, in the coordinates of the project");
                // 音源が 1 つなら、散乱した音も含めて画面の「RIR を計算」と同じ
                a.multiSource = false;
                p.touch();
                calculate();
                const SpatialRirResult *one = panel->result();
                double apart = one && !ir.isEmpty() && int(one->rir.rir.channelCount()) == r ? 0.0 : 1.0;
                for (int c = 0; c < r && apart < 1.0; ++c) for (int k = 0; k < n; ++k)
                    apart = std::max(apart, std::fabs(ir[c * n + k] - one->rir.rir.channels[std::size_t(c)][std::size_t(k)]));
                check(apart == 0.0, "one source is the same as on the screen");
                a.multiSource = true;
                // 散乱が無ければ、音源を足すと画面の和と同じ (散乱した音は、音源の数で乱数の並びが変わる)
                a.ga.scattering = 0.0;
                write(f, file);
                check(H5Reader::readAll(file, "/Data.IR", ir, dims) && dims.size() == 3 && int(dims[2]) == n, "again without scattering");
                double worst = ir.isEmpty() ? 1.0 : 0.0, peak = 0.0;
                for (int i = 0; i < 2 && worst < 1.0; ++i) {
                    a.imageSource.probe = i;
                    p.touch();
                    calculate();
                    const SpatialRirResult *sum = panel->result();
                    if (!sum || int(sum->rir.rir.channelCount()) != r) { worst = 1.0; break; }
                    for (int c = 0; c < r; ++c) for (int k = 0; k < n; ++k) {
                        const std::vector<double> &x = sum->rir.rir.channels[std::size_t(c)];
                        const double want = k < int(x.size()) ? x[std::size_t(k)] : 0.0;
                        worst = std::max(worst, std::fabs(ir[(i * r + c) * n + k] + ir[((2 + i) * r + c) * n + k] - want));
                        peak = std::max(peak, std::fabs(want));
                    }
                }
                a.imageSource.probe = 0;
                a.ga = ga;
                std::printf("SOFA out: %d ch, sum of sources differs by %.1e of %.3f\n", r, worst, peak);
                check(peak > 0.0 && worst < 1e-6 * peak, "the sources add up to the RIR on the screen");
                // 目で確かめる・ほかの道具で読むために、残す場所を指定できる
                const QString to = qEnvironmentVariable("OFDX_KEEP_SOFA");
                if (!to.isEmpty()) QFile::copy(file, to + QStringLiteral("/out%1.sofa").arg(r));
            }
            SofaHead head;
            check(readSofaHead(file, &head) == SofaProblem::NotHeadResponse, "a room response is not taken for a head");
            const QByteArray before = [&] { QFile f(file); f.open(QIODevice::ReadOnly); return f.readAll(); }();
            write(acoustics::SpatialFormat::Mono, dir.filePath("nowhere/x.sofa"));
            check(status->text() == I18n::tr("srir_e_write").arg(dir.filePath("nowhere/x.sofa")), "a folder that does not exist");
            p.probes()[1].x = 1e3;
            write(acoustics::SpatialFormat::Mono, file);
            check(status->text() == I18n::tr("srir_e_rcvout").arg(2), "a receiver outside the room, by its number");
            p.probes()[1] = probes[0];
            p.touch();
            panel->exportSofa(file);
            check(panel->exporting() && button->isEnabled() && button->text() == I18n::tr("srir_stop"), "it can be stopped");
            panel->exportSofa(QString());
            check(!panel->exporting() && status->text() == I18n::tr("srir_e_cancel"), "and stops");
            QFile f(file);
            f.open(QIODevice::ReadOnly);
            check(f.readAll() == before, "the file from before is left alone");
        } else {
            p.touch();
            check(!button->isEnabled() && button->toolTip() == I18n::tr("srir_sofa_nohdf5"), "a build without HDF5 says so on the button");
        }
        a.imageSource.format = int(acoustics::SpatialFormat::Surround51);
        p.touch();
        check(!button->isEnabled(), "loudspeaker signals are not written as SOFA");
        if (H5Reader::available()) check(button->toolTip() == I18n::tr("srir_sofa_speakers"), "and the button says why");
        p.feeds() = feeds;
        p.probes() = probes;
        a.feedDrives = drives;
        a.multiSource = many;
        a.imageSource = keep;
        p.touch();
    }

    const QString chosen = a.imageSource.hrtf;
    panel->findChild<QSpinBox *>("spatialOrder")->setValue(5);
    check(!chosen.isEmpty() && a.imageSource.maxOrder == 5 && a.imageSource.hrtf == chosen, "the other controls keep the chosen head");
    a.imageSource.maxOrder = 0;
    a.imageSource.hrtf.clear();
    p.touch();
    check(head->currentIndex() == 0, "back to the sphere");

    // ── WAV と、ほかのタブへの引き渡し ──
    panel->findChild<QComboBox *>("spatialFormat")->setCurrentIndex(2);
    panel->findChild<QSpinBox *>("spatialOrder")->setValue(3);
    check(a.imageSource.format == 2 && a.imageSource.maxOrder == 3, "the controls write to the project");
    calculate();
    q = panel->result();
    check(q && q->rir.rir.channelCount() == 4 && q->rir.maxOrder == 3, "Ambisonics of the first order");
    const QString wav = dir.filePath("rir.wav");
    QString err;
    check(!panel->save(dir.filePath("none/rir.wav"), true, &err) && !err.isEmpty() && p.operaAcoustic().rirPath.isEmpty(),
          "a folder that is not there is reported");
    check(panel->save(wav, false, &err) && p.operaAcoustic().rirPath.isEmpty(), "saving alone changes nothing else");
    check(panel->save(wav, true, &err) && p.operaAcoustic().rirPath == wav, "or hands the file over");
    const auto read = QtAcousticAdapter::readWav(wav);
    check(q && read.success() && read.value().channelCount() == 4 && read.value().sampleCount() == q->rir.rir.sampleCount()
              && near(read.value().channels[3][onset(q->rir.rir.channels[0])], q->rir.rir.channels[3][onset(q->rir.rir.channels[0])], 1e-7),
          "the file holds the response");
    // 実行中に押すと中止。止めた計算が後から終わっても、次の計算は終わらない
    run->click();
    check(panel->running(), "running");
    run->click();
    check(!panel->running() && status->text() == I18n::tr("srir_e_cancel") && !panel->result(), "a second click stops it");
    calculate();
    check(panel->result() != nullptr, "and the next one runs to its end");

    // ── レンダリング ──
    auto *recv = source.findChild<QComboBox *>("auralReceiver");
    auto *channels = source.findChild<QComboBox *>("auralChannels");
    auto *render = source.findChild<QPushButton *>("auralRender");
    auto *said = source.findChild<QLabel *>("auralStatus");
    auto *output = source.findChild<QLineEdit *>("auralOutput");
    auto *bits = source.findChild<QComboBox *>("auralBits");
    check(recv->count() == 2 && recv->currentData().toString() == wav && !channels->isEnabled(),
          "the loaded RIR comes first, and its channels cannot be chosen");
    p.operaAcoustic().auralizationDryFile.clear();
    render->click();
    check(said->text() == I18n::tr("asrc_r_nodry"), "an input WAV is needed");
    // 入力は大きさ 0.5 の 1 サンプルのパルス → 出力は 0.5 x RIR
    AudioBuffer dry;
    dry.sampleRateHz = 48000;
    dry.channels.assign(1, std::vector<double>(100, 0.0));
    dry.channels[0][0] = 0.5;
    const QString in = dir.filePath("dry.wav");
    acoustics::writeWavFile(in.toStdString(), dry, acoustics::WavSampleFormat::Float32);
    p.operaAcoustic().auralizationDryFile = in;
    p.touch();
    output->setText("dry.wav");
    render->click();
    check(said->text() == I18n::tr("asrc_r_same") && !source.findChild<QPushButton *>("auralRender")->text().isEmpty(), "the input is not overwritten");
    output->setText("wet.wav");
    const auto rendering = [&] { return render->text() == I18n::tr("asrc_r_stop"); };
    render->click();
    wait(rendering);
    const QString wet = dir.filePath("wet.wav");
    auto w = QtAcousticAdapter::readWav(wet);
    bool same = w.success() && w.value().channelCount() == 4;
    for (int k = 0; same && k < 4; ++k)
        for (std::size_t i = 0; i < read.value().sampleCount(); ++i)
            same = same && near(w.value().channels[std::size_t(k)][i], 0.5 * read.value().channels[std::size_t(k)][i], 1.0 / 8388607);
    check(same && p.operaAcoustic().auralizationOutputFile == wet, "an impulse gives the response back, in 24 bits, next to the input");
    // 観測点を選んで計算する
    recv->setCurrentIndex(1);
    check(channels->isEnabled() && recv->currentData().toInt() == 0, "an observation point is computed");
    channels->setCurrentIndex(5);
    check(a.imageSource.format == 5 && recv->currentIndex() == 1 && panel->findChild<QComboBox *>("spatialFormat")->currentIndex() == 5,
          "both tabs share the output format");
    source.findChild<QComboBox *>("auralBits")->setCurrentIndex(0);
    a.sampleRate = 44100;
    p.touch();
    render->click();
    wait(rendering);
    w = QtAcousticAdapter::readWav(wet);
    SpatialRirResult direct;
    if (prepareSpatialRir(p, &job) == St::Ok) direct = runSpatialRir(job, false);
    const int at = w.success() ? onset(w.value().channels[2]) : -1, want = onset(direct.rir.rir.channels[2]);
    check(w.success() && w.value().channelCount() == 6 && w.value().sampleRateHz == 44100 && std::abs(at - want) <= 1
              && *std::max_element(w.value().channels[3].begin(), w.value().channels[3].end()) == 0.0,
          "5.1 at another sampling rate; the LFE is silent");
    check(!source.findChild<QLabel *>("auralStatus")->text().contains(I18n::tr("asrc_r_resampled").arg(48000).arg(44100)),
          "computed at that rate, not converted");
    // 大きすぎる入力は黙って潰さない
    dry.channels[0][0] = 50;
    acoustics::writeWavFile(in.toStdString(), dry, acoustics::WavSampleFormat::Float32);
    render->click();
    wait(rendering);
    check(said->text().contains(I18n::tr("asrc_r_clip").section("%1", 1).trimmed()), "clipping is reported");
    bits->setCurrentIndex(2);
    render->click();
    wait(rendering);
    check(said->text().contains(I18n::tr("asrc_r_clip_float").section("%1", 1).trimmed()), "also for 32-bit float");
    // 止めたら、前のファイルはそのまま
    QFile file(wet);
    file.open(QIODevice::ReadOnly);
    const QByteArray before = file.readAll();
    file.close();
    bits->setCurrentIndex(0);
    render->click();
    check(rendering(), "rendering");
    render->click();
    check(!rendering() && said->text() == I18n::tr("srir_e_cancel"), "a second click stops it");
    {
        AuralRenderJob j;
        j.dryPath = in;
        j.outPath = wet;
        j.spatial = job;
        const std::atomic<bool> stop(true);
        const AuralRenderResult res = renderAural(j, &stop);
        file.open(QIODevice::ReadOnly);
        check(!res.ok && res.status == St::Cancelled && file.readAll() == before, "and the old file stays");
        file.close();
        j.rirPath = dir.filePath("none.wav");
        check(!renderAural(j).ok && renderAural(j).error.startsWith("RIR"), "an RIR that is not there is reported");
    }
    // ── 動く音源 ──
    {
        typedef AcousticOpts::ImageSource::Motion Motion;
        auto *kind = source.findChild<QComboBox *>("motionKind");
        auto *points = source.findChild<QPlainTextEdit *>("motionPoints");
        auto *note = source.findChild<QLabel *>("motionNote");
        check(kind->currentIndex() == 0 && a.imageSource.motion == Motion() && points->isHidden() && kind->isEnabledTo(&source), "still by default");
        dry.channels[0].assign(24000, 0.0);
        for (std::size_t i = 0; i < 24000; ++i) dry.channels[0][i] = 0.05 * std::sin(2 * M_PI * 1000 * double(i) / 48000);
        acoustics::writeWavFile(in.toStdString(), dry, acoustics::WavSampleFormat::Float32);
        a.imageSource.format = int(acoustics::SpatialFormat::Binaural);
        a.imageSource.faceSource = false;
        a.imageSource.facing_deg = 90;
        p.touch();
        const Probe &at = p.probes().first();
        // 正面 (+y) から右 (+x) へ。0.4 s で 1/4 周
        kind->setCurrentIndex(Motion::Around);
        source.findChild<QDoubleSpinBox *>("motionRadius")->setValue(0.2);
        source.findChild<QDoubleSpinBox *>("motionPeriod")->setValue(1.6);
        source.findChild<QCheckBox *>("motionClockwise")->setChecked(true);
        check(a.imageSource.motion.kind == Motion::Around && a.imageSource.motion.radius_m == 0.2 && a.imageSource.motion.clockwise && points->isHidden(),
              "the controls write to the project");
        panel->findChild<QSpinBox *>("spatialOrder")->setValue(3);
        check(a.imageSource.maxOrder == 3 && a.imageSource.motion.kind == Motion::Around, "the other controls keep the motion");
        SpatialRirJob mj;
        double q[3] = { 0, 0, 0 };
        const bool ready = prepareSpatialRir(p, &mj, true) == St::Ok && mj.path;
        if (ready) mj.path(0.4, q);
        check(ready && near(q[0], mj.receiver[0] + 0.2, 1e-9) && near(q[1], mj.receiver[1], 1e-9) && near(q[2], mj.receiver[2], 1e-9),
              "clockwise from the front is to the right");
        check(prepareSpatialRir(p, &mj) == St::Ok && !mj.path, "the RIR itself stays still");
        bits->setCurrentIndex(2);
        render->click();
        wait(rendering);
        auto m = QtAcousticAdapter::readWav(wet);
        const auto level = [&](int ch, double t0, double t1) {
            double s = 0;
            const double fs = m.value().sampleRateHz;
            for (std::size_t i = std::size_t(t0 * fs); i < std::size_t(t1 * fs); ++i) s += std::pow(m.value().channels[std::size_t(ch)][i], 2);
            return 10 * std::log10(s);
        };
        const bool two = m.success() && m.value().channelCount() == 2;
        std::printf("     right - left: %.1f dB, then %.1f dB\n", two ? level(1, 0.01, 0.04) - level(0, 0.01, 0.04) : 0, two ? level(1, 0.38, 0.42) - level(0, 0.38, 0.42) : 0);
        check(two && std::fabs(level(1, 0.01, 0.04) - level(0, 0.01, 0.04)) < 3 && level(1, 0.38, 0.42) - level(0, 0.38, 0.42) > 12,
              "the sound goes from the front to the right ear");
        check(said->text().contains(I18n::tr("smot_done").section("%1", 0, 0)), "and the message says what moved");
        // 点を順に
        kind->setCurrentIndex(Motion::Points);
        check(!points->isHidden(), "points");
        render->click();
        check(said->text() == I18n::tr("smot_none"), "points are needed");
        points->setPlainText("0 1 1\n");
        check(note->text() == I18n::tr("smot_line").arg(1) && a.imageSource.motion.points.isEmpty(), "a bad line is named");
        render->click();
        check(said->text() == I18n::tr("smot_line").arg(1), "and not rendered");
        points->setPlainText(QString("0 %1 %2 %3\n1, %4, %2, %3\n").arg(at.x - 0.5).arg(at.y).arg(at.z).arg(at.x + 0.5));
        check(a.imageSource.motion.points.size() == 2 && note->text() == I18n::tr("smot_note_points"), "spaces or commas");
        render->click();
        wait(rendering);
        check(said->text() == I18n::tr("smot_e_head").arg("0.41"), "a path through the head is refused");
        points->setPlainText(QString("0 %1 %2 %3\n0.4 -99 %2 %3").arg(at.x - 0.5).arg(at.y).arg(at.z));
        render->click();
        wait(rendering);
        check(said->text().startsWith(I18n::tr("smot_e_room").section("%1", 0, 0)) || said->text().startsWith(I18n::tr("smot_e_fast").section("%1", 0, 0)),
              "a path out of the room is refused");
        // 保存
        const QString file2 = dir.filePath("motion.ofd");
        QString err;
        Project back;
        const AcousticOpts::ImageSource set = a.imageSource;
        check(p.save(file2, &err) && back.load(file2, &err) && back.acoustic().imageSource == set, "the motion survives a round trip");
        // 1 番目が動き、2 番目は止まったまま: 別々に鳴らした和と同じ
        kind->setCurrentIndex(Motion::Swing);
        p.feeds().append(p.feeds().first());
        p.feeds().last().x = p.probes().first().x * 0.5;
        a.multiSource = true;
        std::vector<double> x(9600);
        for (std::size_t i = 0; i < x.size(); ++i) x[i] = std::sin(0.05 * double(i));
        SpatialRirJob both;
        bool ok = prepareSpatialRir(p, &both, true) == St::Ok && both.sources.size() == 2;
        both.config.sampleRateHz = 48000;
        both.config.durationSeconds = 0.1;
        SpatialRirJob first = both, second = both;
        first.sources.pop_back();
        second.sources.erase(second.sources.begin());
        const MovingRender b = runMovingSource(both, x), f = runMovingSource(first, x);
        AudioBuffer in2;
        in2.sampleRateHz = 48000;
        in2.channels.assign(1, x);
        const auto s2 = acoustics::ConvolutionEngine().convolve(in2, runSpatialRir(second, false).rir.rir);
        ok = ok && b.rir.status == St::Ok && f.rir.status == St::Ok && s2.success();
        for (std::size_t c = 0; ok && c < 2; ++c) for (std::size_t i = 0; i < b.moving.audio.sampleCount(); ++i) {
            const auto get = [i](const std::vector<double> &v) { return i < v.size() ? v[i] : 0.0; };
            ok = ok && near(b.moving.audio.channels[c][i], get(f.moving.audio.channels[c]) + get(s2.value().audio.channels[c]), 1e-12);
        }
        check(ok, "the other sources stay where they are");
        // 頭を振る。どの音源も、その瞬間の頭の向きで聞こえる
        source.findChild<QCheckBox *>("motionTurn")->setChecked(true);
        source.findChild<QDoubleSpinBox *>("motionTurnAngle")->setValue(90);
        source.findChild<QDoubleSpinBox *>("motionTurnPeriod")->setValue(2);
        source.findChild<QCheckBox *>("motionFaces")->setChecked(true);
        const Motion shaken = a.imageSource.motion;
        check(shaken.headTurns && shaken.turn_deg == 90 && shaken.turnPeriod_s == 2 && shaken.facesListener, "the head has its own controls");
        check(p.save(file2, &err) && back.load(file2, &err) && back.acoustic().imageSource.motion == shaken, "and they are saved");
        SpatialRirJob turned;
        ok = prepareSpatialRir(p, &turned, true) == St::Ok && turned.turn && turned.facesListener && near(turned.turn(0.5).yaw, 180, 1e-9) && near(turned.turn(0).yaw, 90, 1e-9);
        check(ok, "first to the left");
        turned.config.sampleRateHz = 48000;
        turned.config.durationSeconds = 0.1;
        first = second = turned;
        first.sources.pop_back();
        second.sources.erase(second.sources.begin());
        const std::array<double, 3> stay = { second.sources[0].pos[0], second.sources[0].pos[1], second.sources[0].pos[2] };
        second.path = [stay](double, double *v) { std::copy(stay.begin(), stay.end(), v); };
        second.facesListener = false;
        const MovingRender all = runMovingSource(turned, x), one = runMovingSource(first, x), two2 = runMovingSource(second, x);
        ok = all.rir.status == St::Ok && one.rir.status == St::Ok && two2.rir.status == St::Ok;
        for (std::size_t c = 0; ok && c < 2; ++c) for (std::size_t i = 0; i < all.moving.audio.sampleCount(); ++i) {
            const auto get = [i](const std::vector<double> &v) { return i < v.size() ? v[i] : 0.0; };
            ok = ok && near(all.moving.audio.channels[c][i], get(one.moving.audio.channels[c]) + get(two2.moving.audio.channels[c]), 1e-12);
        }
        check(ok, "every source is heard by the turning head");
        p.feeds().removeLast();
        a.multiSource = false;
        kind->setCurrentIndex(Motion::Still);
        render->click();
        wait(rendering);
        check(said->text().contains(I18n::tr("smot_done_turn").section("%1", 0, 0)) && !said->text().contains(I18n::tr("smot_done").section("%1", 0, 0)),
              "a still source can be rendered for a turning head");
        // 向きを順にたどる。書いても、記録のファイルから読んでもよい
        auto *how = source.findChild<QComboBox *>("motionTurnKind");
        auto *poses = source.findChild<QPlainTextEdit *>("motionHeadPoints");
        auto *headNote = source.findChild<QLabel *>("motionHeadNote");
        auto *box = source.findChild<SourceMotionBox *>();
        check(poses->isHidden() && !a.imageSource.motion.headListed, "a sweep by default");
        how->setCurrentIndex(1);
        check(!poses->isHidden() && box->problem() == I18n::tr("smot_head_none"), "a list has to be given");
        render->click();
        check(said->text() == I18n::tr("smot_head_none"), "and the render says so");
        poses->setPlainText("0 10\n1 20 95");
        check(headNote->text() == I18n::tr("smot_head_line").arg(2) && a.imageSource.motion.headPoints.isEmpty(), "a nod over 90 degrees is refused");
        poses->setPlainText("0 170\n1, -170, 20, -30\n");
        check(a.imageSource.motion.headPoints.size() == 2 && box->problem().isEmpty(), "two to four numbers");
        SpatialRirJob led;
        ok = prepareSpatialRir(p, &led, true) == St::Ok && led.turn;
        const acoustics::HeadPose half = ok ? led.turn(0.5) : acoustics::HeadPose(), end = ok ? led.turn(9) : acoustics::HeadPose();
        const double front = led.config.facing_deg;
        check(ok && near(half.yaw, front + 180, 1e-9) && near(half.pitch, 10, 1e-9) && near(half.roll, -15, 1e-9), "the shorter way across the back");
        check(ok && near(std::remainder(end.yaw - front + 170, 360), 0, 1e-9) && near(end.pitch, 20, 1e-9), "it stays at the last direction");
        const Motion listed = a.imageSource.motion;
        check(p.save(file2, &err) && back.load(file2, &err) && back.acoustic().imageSource.motion == listed, "the list is saved");
        const QString track = dir.filePath("track.csv");
        const auto put = [&](const QByteArray &text) { QFile f(track); return f.open(QIODevice::WriteOnly) && f.write(text) == text.size(); };
        check(put("\xEF\xBB\xBFtime,yaw,pitch,roll\r\n0.00,1.5,0,0\r\n0.01,2.5,-3,4\r\n") && box->readHead(track).isEmpty() && a.imageSource.motion.headPoints.size() == 2
                  && a.imageSource.motion.headPoints[1].roll == 4, "a record with column names");
        const Motion kept = a.imageSource.motion;
        check(put("time,yaw\n0,1\nx,2\n") && box->readHead(track) == I18n::tr("smot_head_line").arg(3) && a.imageSource.motion == kept, "a bad record changes nothing");
        check(!box->readHead(dir.filePath("none.csv")).isEmpty() && a.imageSource.motion == kept, "nor does a missing one");
        render->click();
        wait(rendering);
        check(said->text().contains(I18n::tr("smot_done_turn").section("%1", 0, 0)), "rendered with the record");
        a.imageSource = AcousticOpts::ImageSource();
        p.touch();
        check(kind->currentIndex() == 0, "back to still");
        // ファイルの RIR を使うときは選べない
        recv->setCurrentIndex(0);
        check(recv->currentData().userType() == QMetaType::Int || !kind->isEnabledTo(&source), "not with an RIR from a file");
    }
    p.probes().clear();
    p.operaAcoustic().rirPath.clear();
    p.touch();
    check(recv->count() == 1 && !recv->currentData().isValid(), "nothing to choose without an RIR and a point");
    render->click();
    check(said->text() == I18n::tr("srir_e_norecv"), "and it says so");
    p.clear();
    emit p.loaded();
    check(panel->findChild<QComboBox *>("spatialFormat")->currentIndex() == 1, "a new project resets the section");
    std::printf("%d failures\n", g_failures);
    {   // 耳元の音源 (両耳)。正面は +x なので、+y の音源は左
        Project n;
        n.setActiveDomain(Domain::Acoustic);
        for (int k = 0; k < 3; ++k) { n.mesh(k).nodes = { 0, 4 }; n.mesh(k).divs = { 10 }; }
        Feed f;
        f.x = 2; f.y = 2.15; f.z = 1.5;
        Probe r;
        r.x = 2; r.y = 2; r.z = 1.5;
        n.feeds() = { f };
        n.probes() = { r };
        AcousticOpts &o = n.acoustic();
        o.absorption = { row(AbsorptionRow::Other, 96, 0.5) };
        o.imageSource.format = int(acoustics::SpatialFormat::Binaural);
        o.imageSource.faceSource = false;
        o.imageSource.facing_deg = 0;
        o.imageSource.duration_s = 0.1;
        SpatialRirJob j;
        check(prepareSpatialRir(n, &j) == SpatialRirStatus::Ok, "a source 15 cm from the centre of the head");
        const SpatialRirResult q = runSpatialRir(j, false);
        double e[2] = { 0, 0 };
        for (int c = 0; c < 2 && q.status == SpatialRirStatus::Ok; ++c)
            for (std::size_t i = 0; i < 200; ++i) e[c] += std::pow(q.rir.rir.channels[std::size_t(c)][i], 2);
        check(10 * std::log10(e[0] / e[1]) > 15.0, "is much louder in the near ear");
        check(near(q.rir.nearestMeters, 0.15, 1e-9) && SpatialRirPanel::warnings(q).contains("15.0 cm"), "and the panel says how near it is");
        n.feeds()[0].y = 2.05;
        check(prepareSpatialRir(n, &j) == SpatialRirStatus::SourceInHead && j.number == 1
              && !SpatialRirPanel::statusText(SpatialRirStatus::SourceInHead, 1).isEmpty(), "a source inside the head is refused");
        o.imageSource.format = int(acoustics::SpatialFormat::Mono);
        check(prepareSpatialRir(n, &j) == SpatialRirStatus::Ok, "but not without a head");
    }
    return g_failures;
}
