#include "RirPhase.h"

#include "../acoustics/qt/QtAcousticAdapter.h"

namespace ofd {

acoustics::ExcessPhaseConfig directWindow(const OperaAcousticSettings &settings)
{
    acoustics::ExcessPhaseConfig c;
    c.postSeconds = settings.phaseWindowMs / 1000.0;
    return c;
}

double peakInsideWindow(const acoustics::RirAnalysisResult &r, const OperaAcousticSettings &settings)
{
    for (const acoustics::ReflectionEvent &e : r.reflections)   // 時刻昇順
        if (e.delayFromDirect > 0.0)
            return e.delayFromDirect <= settings.phaseWindowMs / 1000.0 ? e.delayFromDirect : 0.0;
    return 0.0;
}

bool writeCorrectedRir(const OperaAcousticSettings &settings, const QString &outPath,
                       int *channels, QString *error)
{
    const auto fail = [error](const std::string &m) {
        if (error) *error = QString::fromStdString(m);
        return false;
    };
    std::vector<double> ref;
    double fs = 0.0;
    const auto res = QtAcousticAdapter::analyzeFile(settings, &ref, &fs);
    if (!res.success()) return fail(res.message());

    acoustics::AudioBuffer buf;
    if (settings.sweepDeconvolve) {
        buf.sampleRateHz = fs;
        buf.channels.push_back(ref);
    } else {
        const auto wav = QtAcousticAdapter::readWav(settings.rirPath);
        if (!wav.success()) return fail(wav.message());
        buf = wav.value();
    }
    const auto out = acoustics::correctExcessPhase(acoustics::ArrayView<const double>(ref.data(), ref.size()),
                                                   buf.channels, fs, res.value().directSound.sampleIndex,
                                                   directWindow(settings));
    if (!out.success()) return fail(out.message());
    buf.channels = out.value();
    const auto w = QtAcousticAdapter::writeWav(outPath, buf);
    if (!w.success()) return fail(w.message());
    if (channels) *channels = int(buf.channels.size());
    return true;
}

} // namespace ofd
