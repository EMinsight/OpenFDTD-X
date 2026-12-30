// NoiseEvents.cpp — 詳細は NoiseEvents.h
#include "NoiseEvents.h"

#include <cmath>

namespace ofd {
namespace acoustics {
namespace events {

Level equivalentLevel(double laeDb, double count, double periodSeconds)
{
    if (!std::isfinite(laeDb) || !std::isfinite(count) || !std::isfinite(periodSeconds)
        || !(count > 0.0) || !(periodSeconds > 0.0))
        return Level();
    return Level(laeDb + 10.0 * std::log10(count / periodSeconds));
}

Level dayEveningNight(double laeDb, double nDay, double nEvening, double nNight)
{
    if (!(nDay >= 0.0) || !(nEvening >= 0.0) || !(nNight >= 0.0)) return Level();
    // +5 dB・+10 dB は、回数を 10^0.5 倍・10 倍するのと同じ
    return equivalentLevel(laeDb, nDay + std::sqrt(10.0) * nEvening + 10.0 * nNight, 86400.0);
}

Level operatingTime(double hours, double periodHours)
{
    if (!(hours > 0.0) || !(hours <= periodHours) || !std::isfinite(periodHours)) return Level();
    return Level(10.0 * std::log10(hours / periodHours));
}

Level multipleSources(double count)
{
    if (!(count >= 1.0) || !std::isfinite(count)) return Level();
    return Level(10.0 * std::log10(count));
}

} // namespace events
} // namespace acoustics
} // namespace ofd
