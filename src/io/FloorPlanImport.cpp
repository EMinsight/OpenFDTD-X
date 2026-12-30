// FloorPlanImport.cpp — 詳細は .h
#include "FloorPlanImport.h"
#include "DxfOutline.h"
#include "MeshImporter.h"

#include <QFileInfo>

#include <algorithm>
#include <cmath>

namespace ofd {

std::vector<em::floorplan::Segment> sliceTriangles(const QVector<float> &v, double z)
{
    std::vector<em::floorplan::Segment> lines;
    for (int t = 0; t + 9 <= v.size(); t += 9) {
        double x[2], y[2];
        int n = 0;
        for (int k = 0; k < 3 && n < 2; ++k) {
            const float *a = v.constData() + t + 3 * k, *b = v.constData() + t + 3 * ((k + 1) % 3);
            // 面にちょうど乗る頂点は「上」とみなす (同じ線を 2 度作らない)
            if ((a[2] >= z) == (b[2] >= z)) continue;
            const double s = (z - a[2]) / (double(b[2]) - a[2]);
            x[n] = a[0] + s * (double(b[0]) - a[0]);
            y[n] = a[1] + s * (double(b[1]) - a[1]);
            ++n;
        }
        if (n == 2 && std::hypot(x[1] - x[0], y[1] - y[0]) > 0.0) lines.push_back({ x[0], y[0], x[1], y[1] });
    }
    return lines;
}

bool loadFloorPlan(const QString &path, double unit_m, double cut_m, FloorPlanFile *out, QString *err)
{
    *out = FloorPlanFile();
    if (QFileInfo(path).suffix().compare(QLatin1String("dxf"), Qt::CaseInsensitive) == 0) {
        DxfOutline d;
        if (!loadDxfOutline(path, &d, err)) return false;
        if (!(unit_m > 0.0)) unit_m = dxfUnitToMeter(d.unit);
        if (!(unit_m > 0.0)) { out->needsUnit = true; return false; }
        for (const DxfLine &l : d.lines) out->lines.push_back({ l.x1, l.y1, l.x2, l.y2 });
        out->skipped = d.skippedEntities - d.oldPolylines;
        out->arcs = d.arcEdges;
    } else {
        ImportedMesh m;
        if (!MeshImporter::load(path, m, err)) return false;
        if (m.inMetres) unit_m = 1.0;
        if (!(unit_m > 0.0)) { out->needsUnit = true; return false; }
        out->zMin_m = m.bbox[2] * unit_m;
        out->zMax_m = m.bbox[5] * unit_m;
        out->lines = sliceTriangles(m.vertices, m.bbox[2] + cut_m / unit_m);
    }
    if (out->lines.empty()) return true;
    double lo[2] = { 1e300, 1e300 }, hi[2] = { -1e300, -1e300 };
    for (em::floorplan::Segment &l : out->lines) {
        for (double *q : { &l.x1, &l.x2, &l.y1, &l.y2 }) *q *= unit_m;
        lo[0] = std::min({ lo[0], l.x1, l.x2 });
        hi[0] = std::max({ hi[0], l.x1, l.x2 });
        lo[1] = std::min({ lo[1], l.y1, l.y2 });
        hi[1] = std::max({ hi[1], l.y1, l.y2 });
    }
    out->width_m = hi[0] - lo[0];
    out->depth_m = hi[1] - lo[1];
    out->shiftX_m = 0.5 * (lo[0] + hi[0]);
    out->shiftY_m = 0.5 * (lo[1] + hi[1]);
    for (em::floorplan::Segment &l : out->lines) {
        l.x1 -= out->shiftX_m;
        l.x2 -= out->shiftX_m;
        l.y1 -= out->shiftY_m;
        l.y2 -= out->shiftY_m;
    }
    return true;
}

} // namespace ofd
