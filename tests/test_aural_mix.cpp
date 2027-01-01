// test_aural_mix.cpp — 音源リストの音源を、それぞれの位置から同時に鳴らす可聴化。
#include "I18n.h"
#include "acoustics/qt/QtAcousticAdapter.h"
#include "core/Project.h"
#include "io/OfdIO.h"
#include "kernel/SpatialRirJob.h"
#include "tabs/AcousticSourceTab.h"
#include "tabs/AuralRender.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QElapsedTimer>
#include <QFile>
#include <QLabel>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryDir>
#include <algorithm>
#include <cmath>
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

// 先頭の 1 サンプルだけが amp の WAV。2ch なら右は無音
QString pulse(const QString &path, double amp, int length, int channels)
{
    AudioBuffer b;
    b.sampleRateHz = 48000;
    b.channels.assign(std::size_t(channels), std::vector<double>(std::size_t(length), 0.0));
    b.channels[0][0] = amp;
    check(acoustics::writeWavFile(path.toStdString(), b, acoustics::WavSampleFormat::Float32).success(), "a WAV for the test");
    return path;
}
} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTemporaryDir dir;

    Project p;
    AcousticOpts &a = p.acoustic();
    for (int k = 0; k < 3; ++k) {             // 6 x 5 x 3 m。原点は室の角でない
        const double lo[3] = { -1, 2, 0 }, size[3] = { 6, 5, 3 };
        p.mesh(k).nodes = { lo[k], lo[k] + size[k] };
        p.mesh(k).divs = { 10 };
    }
    AbsorptionRow wall;
    wall.role = AbsorptionRow::Other;
    wall.area = 126;
    wall.enabled = true;
    for (double &x : wall.alpha) x = 0.6;
    a.absorption = { wall };
    a.ga.scattering = 0.0;
    p.feeds().clear();
    Probe r;
    r.x = 3; r.y = 4; r.z = 1.2;
    p.probes() = { r };
    a.imageSource.format = int(acoustics::SpatialFormat::Surround51);

    // 強さ (RMS) の違う WAV に、レベルを付ける。2 番目は 2ch (1ch の平均は半分)、3 番目は無効
    const auto source = [](const char *name, int kind, double x, double y, double z, const char *aim, const QString &wav, double level) {
        AcousticSourceRow s;
        s.name = name;
        s.kind = kind;
        s.x_m = x; s.y_m = y; s.z_m = z;
        s.aim = aim;
        s.signal = wav;
        s.level_dB = level;
        return s;
    };
    typedef AcousticSourceRow K;
    const QString w1 = pulse(dir.filePath("a.wav"), 0.2, 200, 2), w2 = pulse(dir.filePath("b.wav"), 0.5, 100, 1);
    a.sources = { source("off", K::Omni, 0, 3, 1, "", w1, 120), source("left", K::Cardioid, 0, 6, 1.5, "+X", w1, 84),
                  source("right", K::Omni, 0.5, 2.5, 1.5, "", w2, 90), source("hum", K::Omni, 1, 3, 1, "", "chirp 3-5kHz", 100) };
    a.sources[0].enabled = false;
    const double rms1 = 0.1 / std::sqrt(200.0), rms2 = 0.5 / std::sqrt(100.0);
    const double left = 0.1 * std::pow(10.0, -6.0 / 20.0) * rms2 / rms1, right = 0.5;   // 混ぜた後のパルスの高さ

    AcousticSourceTab tab(&p);
    auto *mix = tab.findChild<QCheckBox *>("auralMix");
    auto *note = tab.findChild<QLabel *>("auralMixNote");
    auto *render = tab.findChild<QPushButton *>("auralRender");
    auto *said = tab.findChild<QLabel *>("auralStatus");
    auto *recv = tab.findChild<QComboBox *>("auralReceiver");
    tab.findChild<QComboBox *>("auralBits")->setCurrentIndex(2);
    tab.findChild<QLineEdit *>("auralOutput")->setText("mix.wav");
    const auto run = [&] {
        render->click();
        QElapsedTimer t;
        t.start();
        while (render->text() == I18n::tr("asrc_r_stop") && t.elapsed() < 60000) app.processEvents(QEventLoop::AllEvents, 20);
    };

    // ── 切っていれば従来どおり ──
    check(!mix->isChecked() && note->isHidden(), "off by default");
    run();
    check(said->text() == I18n::tr("asrc_r_nodry"), "then an input WAV is needed");
    const QByteArray plain = OfdxIO::serialize(p);
    check(!plain.contains("mix_sources"), "and the file has no new key");

    // ── 入れる ──
    mix->setChecked(true);
    check(a.imageSource.mixSources && !note->isHidden() && note->text().contains("left (a.wav") && note->text().contains("right (b.wav")
              && note->text().contains(I18n::tr("asrc_mix_skip").arg("hum")) && !note->text().contains("off"),
          "the screen lists what is played and what is not");
    check(recv->currentData().toInt() == 0, "an observation point is computed");
    run();
    std::printf("%s\n", qPrintable(said->text()));
    const auto got = QtAcousticAdapter::readWav(dir.filePath("mix.wav"));
    check(got.success() && got.value().channelCount() == 6 && got.value().sampleRateHz == 48000 && said->text().contains(I18n::tr("asrc_mix_done").arg(2).arg("right")),
          "both are played; the louder one is the reference");

    // 別の経路: 2 音源を同時に駆動した 1 つの RIR (多音源の feed)。利得は手計算のパルスの高さ
    {
        Project q;
        for (int k = 0; k < 3; ++k) q.mesh(k) = p.mesh(k);
        q.acoustic() = a;
        q.probes() = p.probes();
        q.acoustic().sources = { a.sources[1], a.sources[2] };
        check(AcousticSourceTab::syncFeedsFromSources(q) == 2 && q.acoustic().feedDrives.size() == 2, "the same sources as feeds");
        q.acoustic().multiSource = true;
        q.acoustic().feedDrives[0].gain = left;
        q.acoustic().feedDrives[1].gain = right;
        q.acoustic().sampleRate = 48000;
        SpatialRirJob job;
        const SpatialRirStatus st = prepareSpatialRir(q, &job);
        const SpatialRirResult want = runSpatialRir(job, false);
        double worst = 0.0, peak = 0.0;
        std::size_t where = 0;
        for (std::size_t c = 0; got.success() && st == SpatialRirStatus::Ok && c < 6; ++c) {
            const std::vector<double> &x = got.value().channels[c], &y = want.rir.rir.channels[c];
            const std::size_t n = std::min({ x.size(), y.size(), std::size_t(9000) });   // 応答を切る長さは音源の数で少し変わる
            for (std::size_t i = 0; i < n; ++i) {
                if (std::fabs(x[i] - y[i]) > worst) { worst = std::fabs(x[i] - y[i]); where = i; }
                peak = std::max(peak, std::fabs(y[i]));
            }
        }
        std::printf("mix against one response of both: %.2e of %.3f, at sample %d of %d\n", worst, peak, int(where), int(want.rir.rir.sampleCount()));
        check(peak > 0.05 && worst < 1e-5 * peak, "the mix is the sum of both sources at their places and levels");
    }

    // ── 1 音源だけなら、入力 WAV を選んだときと同じ ──
    {
        SpatialRirJob spatial;
        SpatialVoice v;
        v.pos[0] = 0.5; v.pos[1] = 2.5; v.pos[2] = 1.5;
        check(prepareSpatialRir(p, &spatial, false, { v }) == SpatialRirStatus::Ok && spatial.sources.size() == 1 && std::fabs(spatial.sources[0].pos[0] - 1.5) < 1e-12,
              "a place in the coordinates of the project");
        AuralRenderJob one, many;
        one.spatial = many.spatial = spatial;
        one.rate = many.rate = 44100;
        one.format = many.format = acoustics::WavSampleFormat::Float32;
        for (const QString &wav : { w1, w2 }) {      // 2ch と 1ch
            one.outPath = dir.filePath("one.wav");
            one.dryPath = wav;
            many.voices = { AuralVoice{ wav, "x", 40 } };
            many.outPath = dir.filePath("many.wav");
            const bool ok = renderAural(one).ok && renderAural(many).ok;
            const auto x = QtAcousticAdapter::readWav(one.outPath), y = QtAcousticAdapter::readWav(many.outPath);
            double worst = 0.0;
            if (ok && x.success() && y.success() && x.value().sampleCount() == y.value().sampleCount())
                for (std::size_t c = 0; c < 6; ++c)
                    for (std::size_t i = 0; i < x.value().sampleCount(); ++i)
                        worst = std::max(worst, std::fabs(x.value().channels[c][i] - y.value().channels[c][i]));
            else worst = 1.0;
            check(worst < 1e-6, "one source alone sounds as the ordinary rendering, at another rate too");
        }
        // 無音の WAV はレベルを合わせられない。どの音源かを言う
        many.voices = { AuralVoice{ w2, "x", 40 }, AuralVoice{ pulse(dir.filePath("zero.wav"), 0.0, 50, 1), "quiet one", 40 } };
        many.spatial.sources.push_back(many.spatial.sources[0]);
        AuralRenderResult bad = renderAural(many);
        check(!bad.ok && bad.status == SpatialRirStatus::Ok && bad.error.contains("quiet one"), "a silent WAV is refused by name");
        many.voices[1].path = dir.filePath("none.wav");
        bad = renderAural(many);
        check(!bad.ok && bad.error.contains("quiet one"), "so is one that is not there");
        const std::atomic<bool> stop(true);
        many.voices[1].path = w1;
        check(renderAural(many, &stop).status == SpatialRirStatus::Cancelled, "it can be stopped");
    }

    // ── 音源ごとの開始時刻 ──
    {
        auto *table = tab.findChild<QTableWidget *>("asrcSourceTable");
        check(table && table->columnCount() == 10 && table->item(2, 9)->text() == "0" && !plain.contains("start_s"), "every source starts at zero");
        for (const char *bad : { "x", "-1", "601", "nan" }) table->item(2, 9)->setText(bad);
        check(a.sources[2].start_s == 0 && table->item(2, 9)->text() == "0", "a time that cannot be used is put back");
        const auto old = QtAcousticAdapter::readWav(dir.filePath("mix.wav"));
        a.imageSource.faceSource = false;             // 正面が、最初に鳴らす音源で変わらないように
        a.sources[1].enabled = false;                 // right だけを鳴らして、ずれを見る
        const auto alone = [&](const char *text) {
            table->item(2, 9)->setText(text);
            run();
            const auto w = QtAcousticAdapter::readWav(dir.filePath("mix.wav"));
            return w.success() ? w.value() : AudioBuffer();
        };
        const AudioBuffer zero = alone("0"), late = alone("0.25");
        check(note->text().contains(I18n::tr("asrc_mix_from").arg(0.25)), "the start is listed");
        double off = zero.sampleCount() > 0 && late.sampleCount() == zero.sampleCount() + 12000 ? 0.0 : 1.0;
        for (std::size_t c = 0; off < 1.0 && c < 6; ++c)
            for (std::size_t i = 0; i < late.sampleCount(); ++i)
                off = std::max(off, std::fabs(late.channels[c][i] - (i < 12000 ? 0.0 : zero.channels[c][i - 12000])));
        std::printf("moved by 12000 samples: %.2e\n", off);
        check(off < 1e-7, "0.25 s later is the same sound 12000 samples later");
        // 1 サンプルの半分のずれ: 低い周波数の位相が、時刻どおりに遅れる
        const AudioBuffer half = alone(qPrintable(QString::number(0.25 + 0.5 / 48000, 'g', 6)));
        const auto phase = [](const AudioBuffer &b) {
            double re = 0, im = 0;
            for (std::size_t i = 0; i < b.sampleCount(); ++i) {
                const double w = 2 * 3.14159265358979 * 1000 * double(i) / 48000;
                re += b.channels[0][i] * std::cos(w); im -= b.channels[0][i] * std::sin(w);
            }
            return std::atan2(im, re);
        };
        const double want = -2 * 3.14159265358979 * 1000 * (a.sources[2].start_s - 0.25);
        const double shift = std::remainder(phase(half) - phase(late) - want, 2 * 3.14159265358979);
        std::printf("start %.9f s, phase error at 1 kHz %.2e rad\n", a.sources[2].start_s, shift);
        check(a.sources[2].start_s > 0.25 && std::fabs(shift) < 1e-3, "a fraction of a sample counts too");
        // 2 つの和でも、それぞれの時刻で鳴る
        a.sources[1].enabled = true;
        const AudioBuffer both = alone("0.25");
        a.sources[2].enabled = false;
        p.touch();
        run();
        const auto first = QtAcousticAdapter::readWav(dir.filePath("mix.wav"));
        a.sources[2].enabled = true;
        double worst = first.success() && both.sampleCount() == late.sampleCount() ? 0.0 : 1.0;
        // left だけのときは left が大きさの基準になるので、その分を戻す
        const double back = left / 0.1;
        for (std::size_t i = 0; worst < 1.0 && i < both.sampleCount(); ++i) {
            const double l = i < first.value().sampleCount() ? first.value().channels[0][i] * back : 0.0;
            worst = std::max(worst, std::fabs(both.channels[0][i] - l - late.channels[0][i]));
        }
        std::printf("two sources: %.2e\n", worst);
        check(worst < 1e-7, "with two sources, only the later one is moved");
        QString err;
        Project q;
        const QString file = dir.filePath("start.ofdx");
        check(OfdxIO::save(file, p, &err) && OfdxIO::load(file, q, &err) && q.acoustic().sources[2].start_s == 0.25 && q.acoustic().sources[1].start_s == 0,
              "the start is saved");
        a.imageSource.faceSource = true;
        table->item(2, 9)->setText("0");
        check(!OfdxIO::serialize(p).contains("start_s"), "and zero leaves nothing behind");
        run();
        const auto again = QtAcousticAdapter::readWav(dir.filePath("mix.wav"));
        check(old.success() && again.success() && again.value().channels == old.value().channels, "back to where it was");
    }

    // ── 「音源の動き」で動くのは、最初に鳴らす音源だけ ──
    {
        typedef AcousticOpts::ImageSource::Motion Motion;
        auto *motion = tab.findChild<QComboBox *>("motionKind");
        const auto play = [&] {
            p.touch();
            run();
            const auto w = QtAcousticAdapter::readWav(dir.filePath("mix.wav"));
            return w.success() ? w.value() : AudioBuffer();
        };
        const AudioBuffer still = play();
        a.imageSource.faceSource = false;
        a.imageSource.motion.kind = Motion::Points;
        p.touch();
        check(motion && motion->isEnabled() && note->text().contains(I18n::tr("asrc_mix_moves").arg("left")), "the screen names the one that moves");
        run();
        check(said->text() == "left: " + I18n::tr("smot_none"), "points are needed, for the source named");
        a.imageSource.motion.points = { Motion::Point{ 0, { 0, 6, 1.5 } }, Motion::Point{ 0.002, { 0.1, 6, 1.5 } } };
        a.sources[1].start_s = 0.1;                   // 動きの時刻は、その音源が鳴り始めてから
        const AudioBuffer both = play();
        check(said->text().contains(I18n::tr("smot_done").section("%1", 0, 0)) && said->text().contains(I18n::tr("asrc_mix_done").arg(2).arg("right")),
              "the message says so");
        // 別の経路: 動く音源だけを今までの「1 音源」の書き出しで、もう 1 つを止まった混合で作って足す
        a.sources[1].enabled = false;
        a.imageSource.motion.kind = Motion::Still;
        const AudioBuffer rest = play();
        a.sources[1].enabled = true;
        a.sources[1].start_s = 0;
        a.imageSource.motion.kind = Motion::Points;
        mix->setChecked(false);
        SpatialVoice v;
        v.pos[0] = 0; v.pos[1] = 6; v.pos[2] = 1.5;
        v.drive.directivity = 0.5;
        v.drive.hasAim = true;
        v.drive.aim[0] = 1;
        AuralRenderJob one;
        const bool ready = prepareSpatialRir(p, &one.spatial, true, { v }) == SpatialRirStatus::Ok && one.spatial.path;
        mix->setChecked(true);
        one.dryPath = w1;
        one.outPath = dir.filePath("moving.wav");
        one.format = acoustics::WavSampleFormat::Float32;
        const AuralRenderResult moved = renderAural(one);
        const auto m = QtAcousticAdapter::readWav(one.outPath);
        double worst = ready && moved.ok && moved.moving && m.success() && both.sampleCount() > 0 && rest.sampleCount() > 0 ? 0.0 : 1.0, change = 0.0;
        for (std::size_t c = 0; worst < 1.0 && c < 6; ++c)
            for (std::size_t i = 0; i < both.sampleCount(); ++i) {
                const auto at = [&](const AudioBuffer &b, std::size_t k) { return k < b.sampleCount() ? b.channels[c][k] : 0.0; };
                const double l = i >= 4800 ? at(m.value(), i - 4800) * left / 0.1 : 0.0;
                worst = std::max(worst, std::fabs(both.channels[c][i] - l - at(rest, i)));
                change = std::max(change, std::fabs(l));
            }
        std::printf("moving + still: %.2e of %.3f\n", worst, change);
        check(worst < 1e-6 && change > 1e-3, "the mix is the moving one plus the still one");
        a.imageSource.motion.points[1].pos[0] = -50;
        p.touch();
        run();
        check(said->text().startsWith("left: " + I18n::tr("smot_e_room").section("%1", 0, 0)) || said->text().startsWith("left: " + I18n::tr("smot_e_fast").section("%1", 0, 0)),
              "a path that cannot be used is refused");
        QString err;
        Project q;
        const QString file = dir.filePath("both.ofdx");
        check(OfdxIO::save(file, p, &err) && OfdxIO::load(file, q, &err) && q.acoustic().imageSource == a.imageSource, "both settings are saved together");
        a.imageSource.motion = Motion();
        a.imageSource.faceSource = true;
        check(play().channels == still.channels, "without motion, the sound is as before");
        // 頭の中の音源も、音源リストの行番号で言う
        a.imageSource.format = int(acoustics::SpatialFormat::Binaural);
        const AcousticSourceRow was = a.sources[2];
        a.sources[2].x_m = r.x; a.sources[2].y_m = r.y; a.sources[2].z_m = r.z;
        p.touch();
        run();
        check(said->text() == I18n::tr("srir_e_inhead").arg(3), "a source inside the head, by its row");
        a.sources[2] = was;
        a.imageSource.format = int(acoustics::SpatialFormat::Surround51);
    }

    // ── 音源ごとの動き ──
    {
        auto *which = tab.findChild<QComboBox *>("motionSource");
        auto *kind = tab.findChild<QComboBox *>("motionKind");
        auto *points = tab.findChild<QPlainTextEdit *>("motionPoints");
        auto *start = tab.findChild<QDoubleSpinBox *>("motionStart");
        auto *turn = tab.findChild<QCheckBox *>("motionTurn");
        const auto play = [&] {
            p.touch();
            run();
            const auto w = QtAcousticAdapter::readWav(dir.filePath("mix.wav"));
            return w.success() ? w.value() : AudioBuffer();
        };
        // gain の付いた和との差
        const auto apart = [](const AudioBuffer &sum, const AudioBuffer &x, double gx, const AudioBuffer &y, double gy) {
            if (sum.sampleCount() == 0 || x.sampleCount() == 0 || y.sampleCount() == 0) return 1.0;
            double worst = 0.0;
            for (std::size_t c = 0; c < sum.channelCount(); ++c)
                for (std::size_t i = 0; i < sum.sampleCount(); ++i) {
                    const auto at = [&](const AudioBuffer &b) { return i < b.sampleCount() ? b.channels[c][i] : 0.0; };
                    worst = std::max(worst, std::fabs(sum.channels[c][i] - gx * at(x) - gy * at(y)));
                }
            return worst;
        };
        a.imageSource.faceSource = false;             // 正面が、最初に鳴らす音源で変わらないように
        const AudioBuffer still = play();
        const QByteArray before = OfdxIO::serialize(p);
        check(which && !which->isHidden() && which->count() == 2 && which->itemText(0) == "left" && which->itemText(1) == "right", "each mixed source can be chosen");
        which->setCurrentIndex(1);
        check(kind->currentIndex() == 0 && OfdxIO::serialize(p) == before, "looking changes nothing");
        kind->setCurrentIndex(1);
        tab.findChild<QDoubleSpinBox *>("motionRadius")->setValue(0.8);
        tab.findChild<QDoubleSpinBox *>("motionPeriod")->setValue(1.5);
        start->setValue(90);
        check(a.sources[2].hasMotion && a.sources[2].motion.kind == SourceMotion::Around && a.sources[2].motion.start_deg == 90
                  && a.imageSource.motion == SourceMotion() && !a.sources[1].hasMotion && note->text().contains(I18n::tr("asrc_mix_moves").arg("right")),
              "the second source moves, and only that one");
        which->setCurrentIndex(0);
        check(kind->currentIndex() == 0, "the first one is still at rest");
        kind->setCurrentIndex(3);
        points->setPlainText("0 0 6 1.5\n0.002 0.1 6 1.5");
        check(a.imageSource.motion.points.size() == 2 && !a.sources[1].hasMotion && note->text().contains(I18n::tr("asrc_mix_moves").arg("left / right")),
              "the first one keeps the setting it always had");
        which->setCurrentIndex(1);
        check(points->toPlainText().isEmpty() && a.imageSource.motion.points.size() == 2, "the points shown are those of the chosen source");

        // 90° (受音点の +y 側) 0.8 m から回り始める
        SpatialRirJob job;
        SpatialVoice v;
        v.pos[0] = 0.5; v.pos[1] = 2.5; v.pos[2] = 1.5;
        v.hasMotion = true;
        v.motion = a.sources[2].motion;
        double at[3] = { 0, 0, 0 };
        check(prepareSpatialRir(p, &job, true, { v, v }) == SpatialRirStatus::Ok && job.moves.size() == 2 && job.moves[1].path, "a path for each source");
        if (job.moves.size() == 2 && job.moves[1].path) job.moves[1].path(0.0, at);
        check(std::fabs(at[0] - 4) < 1e-9 && std::fabs(at[1] - 2.8) < 1e-9 && std::fabs(at[2] - 1.2) < 1e-9, "it starts where it was told to");

        // 2 つとも動き、頭も動く。1 つずつ鳴らした和に等しい (1 つだけのときは、それが大きさの基準になる)
        const auto pair = [&](const char *what) {
            const AudioBuffer both = play();
            check(said->text().contains(I18n::tr("asrc_mix_done").arg(2).arg("right")), "both are played");
            a.sources[2].enabled = false;
            const AudioBuffer one = play();
            a.sources[2].enabled = true;
            a.sources[1].enabled = false;
            const AudioBuffer two = play();
            a.sources[1].enabled = true;
            const double d = apart(both, one, left / 0.1, two, 1.0), change = apart(both, still, 1.0, still, 0.0);
            std::printf("%s: %.2e, against the still mix %.3f\n", what, d, change);
            check(d < 1e-6 && change > 1e-3, what);
            return both;
        };
        // left を消すと right が最初になるが、自分の動きがあるのでそれで動く
        const AudioBuffer moved = pair("two moving sources are the sum of each alone");
        turn->setChecked(true);
        tab.findChild<QDoubleSpinBox *>("motionTurnAngle")->setValue(90);
        tab.findChild<QDoubleSpinBox *>("motionTurnPeriod")->setValue(1);
        check(a.imageSource.motion.headTurns && !a.sources[2].motion.headTurns, "there is one head, whichever source is shown");
        check(apart(pair("so are they for a moving head"), moved, 1.0, moved, 0.0) > 1e-3, "which is heard");

        // 使えない道筋は、どの音源のものかを言う
        a.imageSource.motion = SourceMotion();
        a.sources[2].motion.kind = SourceMotion::Points;
        play();
        check(said->text() == "right: " + I18n::tr("smot_none"), "missing points, by name");
        a.sources[2].motion.points = { SourceMotion::Point{ 0, { 50, 3, 1 } } };
        play();
        check(said->text() == "right: " + I18n::tr("smot_e_room").arg("0.00"), "a path outside the room, by name");
        a.sources[2].motion.points = { SourceMotion::Point{ 0, { r.x, r.y, r.z } } };
        a.imageSource.format = int(acoustics::SpatialFormat::Binaural);
        play();
        check(said->text() == "right: " + I18n::tr("smot_e_head").arg("0.00"), "a path into the head, by name");
        a.imageSource.format = int(acoustics::SpatialFormat::Surround51);

        // 保存
        SourceMotion &m = a.sources[2].motion;
        m.kind = SourceMotion::Swing;
        m.start_deg = -30;
        m.clockwise = m.facesListener = true;
        QString err;
        Project q;
        const QString file = dir.filePath("each.ofdx");
        check(OfdxIO::save(file, p, &err) && OfdxIO::load(file, q, &err) && q.acoustic().sources[2].hasMotion && q.acoustic().sources[2].motion == m
                  && !q.acoustic().sources[1].hasMotion && OfdxIO::serialize(q) == OfdxIO::serialize(p),
              "each motion is saved with its source");
        mix->setChecked(false);
        check(which->isHidden() && kind->currentIndex() == 0, "without mixing, there is one source to move");
        mix->setChecked(true);
        a.sources[2].hasMotion = false;
        m = SourceMotion();
        check(play().channels == still.channels && OfdxIO::serialize(p) == before, "without motion, the sound and the file are as before");
        a.imageSource.faceSource = true;
    }

    // ── 頭の動きは全部の音源に効く。頭は 1 つなので、時刻も 1 つ ──
    {
        const AcousticOpts::ImageSource keep = a.imageSource;
        a.imageSource.faceSource = false;
        a.imageSource.motion.headTurns = true;
        a.imageSource.motion.turn_deg = 90;
        a.imageSource.motion.turnPeriod_s = 0.4;
        p.touch();
        check(note->text().contains(I18n::tr("asrc_mix_turns").arg("left")) && !note->text().contains(I18n::tr("asrc_mix_moves").arg("left")),
              "the screen says that the head serves every source");
        SpatialVoice v[2];
        v[0].pos[0] = 0; v[0].pos[1] = 6; v[0].pos[2] = 1.5;
        v[1].pos[0] = 4.5; v[1].pos[1] = 5; v[1].pos[2] = 1.5;
        const auto wav = [&](AuralRenderJob job, const char *name) {
            job.outPath = dir.filePath(name);
            job.format = acoustics::WavSampleFormat::Float32;
            const AuralRenderResult r = renderAural(job);
            const auto w = QtAcousticAdapter::readWav(job.outPath);
            check(r.ok && w.success(), name);
            return w.success() ? w.value() : AudioBuffer();
        };
        for (double second : { 0.3, 0.05 }) {              // 最初の音源 (0.2 s) より後と前
            const double start[2] = { 0.2, second };
            AuralRenderJob mixed;
            check(prepareSpatialRir(p, &mixed.spatial, true, { v[0], v[1] }) == SpatialRirStatus::Ok && mixed.spatial.turn, "two sources and a turning head");
            for (double at : start) {
                AuralVoice q;
                q.path = w1;
                q.name = "voice";
                q.start_s = at;
                mixed.voices.push_back(q);
            }
            const AudioBuffer both = wav(mixed, "turn_mix.wav");
            // 1 台ずつ、頭の向きを式で与えて鳴らし、足す。fixed は 2 番目の音源だけ頭を止めたもの
            AudioBuffer part[2], fixed;
            for (int i = 0; i < 3; ++i) {
                AuralRenderJob one;
                check(prepareSpatialRir(p, &one.spatial, true, { v[std::min(i, 1)] }) == SpatialRirStatus::Ok, "one source");
                one.dryPath = w1;
                const double ahead = i == 0 ? 0.0 : start[1] - start[0], front = a.imageSource.facing_deg;
                if (i < 2) one.spatial.turn = [ahead, front](double t) {
                    return acoustics::HeadPose(front + 90 * std::sin(2 * 3.14159265358979323846 / 0.4 * std::max(t + ahead, 0.0)));
                };
                else { one.spatial.turn = nullptr; one.spatial.path = nullptr; }
                (i < 2 ? part[i] : fixed) = wav(one, "turn_one.wav");
            }
            double worst = 0.0, change = 0.0, peak = 0.0;
            const std::size_t from[2] = { std::size_t(start[0] * 48000 + 0.5), std::size_t(start[1] * 48000 + 0.5) };
            for (std::size_t c = 0; c < both.channelCount(); ++c)
                for (std::size_t i = 0; i < both.sampleCount(); ++i) {
                    const auto at = [&](const AudioBuffer &b, std::size_t o) {
                        return c < b.channelCount() && i >= o && i - o < b.sampleCount() ? b.channels[c][i - o] : 0.0;
                    };
                    worst = std::max(worst, std::fabs(both.channels[c][i] - at(part[0], from[0]) - at(part[1], from[1])));
                    change = std::max(change, std::fabs(at(part[1], from[1]) - at(fixed, from[1])));
                    peak = std::max(peak, std::fabs(both.channels[c][i]));
                }
            std::printf("turning head, second source at %.2f s: %.2e of %.3f (head effect %.3f)\n", second, worst, peak, change);
            check(peak > 0.0 && worst < 1e-6, "every source is heard by the same turning head");
            if (second > start[0]) check(change > 0.1 * peak, "and the second source does change with it");
        }
        a.imageSource = keep;
        p.touch();
    }

    // ── 断る理由は、音源リストの行番号で言う ──
    a.sources[2].x_m = 50;
    p.touch();
    run();
    check(said->text() == I18n::tr("srir_e_srcout").arg(3), "a source outside the room, by its row");
    a.sources[2].x_m = 0.5;
    a.sources[1].aim = "?";
    p.touch();
    run();
    check(said->text() == I18n::tr("asrc_mix_aim").arg(2), "an aim that cannot be read, by its row");
    a.sources[1].aim = "+X";
    a.sources[1].kind = K::Bipolar;
    p.touch();
    check(note->text().contains(I18n::tr("asrc_mix_omni").arg(1)), "a directivity that cannot be computed is said to be omnidirectional");
    tab.findChild<QLineEdit *>("auralOutput")->setText("b.wav");
    run();
    check(said->text() == I18n::tr("asrc_r_same"), "an input is not overwritten");
    p.operaAcoustic().rirPath = w1;                 // RIR のファイルは 1 つの位置のもの
    p.touch();
    check(recv->currentData().toString() == w1 && note->text().contains(I18n::tr("asrc_mix_point")), "one RIR file cannot serve several places");
    run();
    check(said->text() == I18n::tr("asrc_mix_point"), "and it is refused");
    for (AcousticSourceRow &s : a.sources) s.signal.clear();
    p.touch();
    run();
    check(said->text() == I18n::tr("asrc_mix_none") && note->text().contains(I18n::tr("asrc_mix_none")), "nothing to play");

    // 無い入力と、まだ無い出力を「同じファイル」と言わない
    mix->setChecked(false);
    p.operaAcoustic().rirPath.clear();
    Feed f;
    f.x = 1; f.y = 3; f.z = 1;
    p.feeds() << f;
    p.operaAcoustic().auralizationDryFile = dir.filePath("none.wav");
    p.touch();
    tab.findChild<QLineEdit *>("auralOutput")->setText("never.wav");
    run();
    check(said->text().startsWith(I18n::tr("asrc_r_error").section("%1", 0, 0)), "a missing input is reported as such");
    mix->setChecked(true);

    // ── 保存 ──
    {
        QString err;
        const QString file = dir.filePath("p.ofdx");
        Project q;
        check(OfdxIO::save(file, p, &err) && OfdxIO::load(file, q, &err) && q.acoustic().imageSource.mixSources, "the choice is saved");
        a.imageSource.mixSources = false;
        check(!OfdxIO::serialize(p).contains("mix_sources"), "and leaves nothing behind when it is off");
    }
    std::printf("%d failures\n", g_failures);
    return g_failures;
}
