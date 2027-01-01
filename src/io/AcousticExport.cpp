// AcousticExport.cpp — 室内音響のモデルを、無償のツールが読める形で書き出す
#include "AcousticExport.h"

#include "../core/Project.h"
#include "../core/RoomAcoustics.h"
#include "../core/RoomMesh.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QtMath>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace ofd {
namespace acexport {

namespace {

typedef std::array<double, 3> V3;

QString num(double v) { return QString::number(v, 'g', 10); }

// OBJ の名前は空白で切れるので、空白と制御文字を _ にする。重なれば番号を足す
QString objName(const QString &wanted, QSet<QString> *used)
{
    QString s = wanted.simplified();
    for (QChar &c : s)
        if (c.isSpace() || c == QLatin1Char('#') || c == QLatin1Char('\\')) c = QLatin1Char('_');
    if (s.isEmpty()) s = QStringLiteral("object");
    QString out = s;
    for (int i = 2; used->contains(out); ++i) out = s + QLatin1Char('_') + QString::number(i);
    used->insert(out);
    return out;
}

// 立体の面の受け取り手。面は外から見て反時計回り
struct FaceSink {
    int round = kRound;                              // 円・楕円の角の数
    virtual ~FaceSink() {}
    virtual void face(const std::vector<V3> &points) = 0;
};

// 1 つの物体。同じ点は 1 つの頂点にまとめる (閉じた形のまま渡すため)
class ObjWriter : public FaceSink {
public:
    explicit ObjWriter(QString *out) : m_out(out) {}

    // 物体の始まり。使った名前を返す
    QString begin(const QString &name)
    {
        const QString used = objName(name, &m_objects);
        *m_out += QStringLiteral("o %1\n").arg(used);
        m_index.clear();
        return used;
    }
    void material(const QString &name) { *m_out += QStringLiteral("usemtl %1\n").arg(name); }
    // つぶれた辺は除く
    void face(const std::vector<V3> &points) override
    {
        std::vector<int> id;
        for (const V3 &p : points) {
            const int i = vertex(p);
            if (id.empty() || id.back() != i) id.push_back(i);
        }
        while (id.size() > 1 && id.front() == id.back()) id.pop_back();
        if (id.size() < 3) return;
        *m_out += QLatin1Char('f');
        for (int i : id) *m_out += QLatin1Char(' ') + QString::number(i);
        *m_out += QLatin1Char('\n');
    }

private:
    int vertex(const V3 &p)
    {
        const QString key = QStringLiteral("v %1 %2 %3\n").arg(num(p[0]), num(p[1]), num(p[2]));
        int &i = m_index[key];
        if (i == 0) { i = ++m_count; *m_out += key; }
        return i;
    }

    QString *m_out;
    QSet<QString> m_objects;
    QHash<QString, int> m_index;
    int m_count = 0;
};

// 軸 own に沿った 2 つの断面 (同じ点数) をつないだ立体。断面は (own+1)%3, (own+2)%3 の座標
typedef std::vector<std::array<double, 2>> Ring;

void loft(FaceSink *w, int own, double from, const Ring &a, double to, const Ring &b)
{
    const auto at = [own](double along, const std::array<double, 2> &q) {
        V3 p;
        p[std::size_t(own)] = along;
        p[std::size_t((own + 1) % 3)] = q[0];
        p[std::size_t((own + 2) % 3)] = q[1];
        return p;
    };
    double turn = 0.0;                               // 2 つの断面の符号つき面積の和
    for (const Ring *r : { &a, &b })
        for (std::size_t i = 0; i < r->size(); ++i) {
            const std::array<double, 2> &p = (*r)[i], &q = (*r)[(i + 1) % r->size()];
            turn += p[0] * q[1] - q[0] * p[1];
        }
    const bool flip = (turn < 0.0) != (to < from);
    const auto add = [&](std::vector<V3> f) {
        if (flip) std::reverse(f.begin(), f.end());
        w->face(f);
    };
    const std::size_t n = a.size();
    std::vector<V3> lower, upper;
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t j = (i + 1) % n;
        add({ at(from, a[i]), at(from, a[j]), at(to, b[j]), at(to, b[i]) });
        lower.push_back(at(from, a[n - 1 - i]));
        upper.push_back(at(to, b[i]));
    }
    add(lower);
    add(upper);
}

Ring rectangle(double u, double v, double width, double height)
{
    const double a = std::fabs(width) / 2, b = std::fabs(height) / 2;
    return { { { u - a, v - b } }, { { u + a, v - b } }, { { u + a, v + b } }, { { u - a, v + b } } };
}

Ring ellipse(int round, double u, double v, double width, double height)
{
    Ring r;
    for (int i = 0; i < round; ++i) {
        const double t = 2.0 * M_PI * i / round;
        r.push_back({ { u + width / 2 * std::cos(t), v + height / 2 * std::sin(t) } });
    }
    return r;
}

void ellipsoid(FaceSink *w, const double *q)
{
    const int round = w->round, rows = round / 2;
    const auto at = [q, rows, round](int i, int j) {
        const double t = M_PI * i / rows, f = 2.0 * M_PI * (j % round) / round;
        const double s = i == 0 || i == rows ? 0.0 : std::sin(t);
        const double d[3] = { s * std::cos(f), s * std::sin(f), -std::cos(t) };
        V3 p;
        for (std::size_t k = 0; k < 3; ++k)
            p[k] = (q[2 * k] + q[2 * k + 1]) / 2 + std::fabs(q[2 * k + 1] - q[2 * k]) / 2 * d[k];
        return p;
    };
    for (int i = 0; i < rows; ++i)
        for (int j = 0; j < round; ++j)
            w->face({ at(i, j), at(i, j + 1), at(i + 1, j + 1), at(i + 1, j) });
}

bool knownShape(const Geometry &g)
{
    const int own = g.shape % 10 - 1;
    return g.shape == 1 || g.shape == 2
        || (own >= 0 && own < 3 && (g.shape / 10 == 1 || (g.shape / 10 >= 3 && g.shape / 10 <= 5)));
}

bool writeGeometry(FaceSink *w, const Geometry &g)
{
    if (!knownShape(g)) return false;
    const double *q = g.g;
    const int own = g.shape % 10 - 1;
    if (g.shape == 2) { ellipsoid(w, q); return true; }
    if (g.shape == 1) {
        const Ring r = rectangle((q[0] + q[1]) / 2, (q[2] + q[3]) / 2, q[1] - q[0], q[3] - q[2]);
        loft(w, 2, q[4], r, q[5], r);
        return true;
    }
    if (g.shape / 10 == 1) {
        const int u = (own + 1) % 3, v = (own + 2) % 3;
        const Ring r = ellipse(w->round, (q[2 * u] + q[2 * u + 1]) / 2, (q[2 * v] + q[2 * v + 1]) / 2,
                               q[2 * u + 1] - q[2 * u], q[2 * v + 1] - q[2 * v]);
        loft(w, own, q[2 * own], r, q[2 * own + 1], r);
        return true;
    }
    if (g.shape / 10 == 3) {
        const Ring r = { { { q[2], q[5] } }, { { q[3], q[6] } }, { { q[4], q[7] } } };
        loft(w, own, q[0], r, q[1], r);
        return true;
    }
    const auto ring = [&](double width, double height) {
        return g.shape / 10 == 4 ? rectangle(q[2], q[3], width, height)
                                 : ellipse(w->round, q[2], q[3], width, height);
    };
    loft(w, own, q[0], ring(q[4], q[5]), q[1], ring(q[6], q[7]));
    return true;
}

// ADR-0014 の指向性 → D = a + (1 − a) cosθ の a。帯域ごとの値は平均する。読めなければ −1
double directivity(const QJsonValue &v)
{
    if (v.isUndefined() || v.isNull()) return 1.0;
    if (v.isString()) {
        static const struct { const char *name; double a; } known[] = {
            { "omni", 1.0 }, { "subcardioid", 0.7 }, { "cardioid", 0.5 },
            { "supercardioid", 0.36602540378443865 }, { "hypercardioid", 0.25 }, { "figure8", 0.0 } };
        for (const auto &k : known) if (v.toString() == QLatin1String(k.name)) return k.a;
        return -1.0;
    }
    const QJsonArray q = v.isArray() ? v.toArray() : QJsonArray{ v };
    if (q.isEmpty() || q.size() > 6) return -1.0;
    double sum = 0.0;
    for (int b = 0; b < 6; ++b) {                    // 足りない帯域は最後の値
        const double x = q.at(std::min(b, int(q.size()) - 1)).toDouble(-1.0);
        if (!(x >= 0.0 && x <= 1.0)) return -1.0;
        sum += x;
    }
    return sum / 6.0;
}

// 障害物の吸音率。行が無ければ剛体。幾何音響だけの行 (acoustic.ga.obstacles) があればそちらを使う
QJsonArray obstacleAlpha(const Project &p, int geometry)
{
    const QJsonArray own = p.ofdxExtra().value("acoustic").toObject().value("ga").toObject().value("obstacles").toArray();
    for (const QJsonValue &v : own) {
        const QJsonObject o = v.toObject();
        const QJsonArray a = o.value("alpha").toArray();
        if (o.value("geometry").toInt() == geometry && o.value("enabled").toBool(true) && a.size() == 6) return a;
    }
    const AcousticOpts::ObstacleMaterial *m = p.acoustic().obstacleRow(geometry);
    QJsonArray out;
    for (int b = 0; b < 6; ++b) out.append(m && m->extra.value("enabled").toBool(true) ? m->alpha[b] : 0.0);
    return out;
}

bool roomBox(const Project &p, double lo[3], double hi[3])
{
    for (int k = 0; k < 3; ++k) {
        if (!p.mesh(k).isValid()) return false;
        lo[k] = p.mesh(k).min();
        hi[k] = p.mesh(k).max();
        if (!(hi[k] > lo[k])) return false;
    }
    return true;
}

Text failed(Problem why, int number = 0)
{
    Text t;
    t.problem = why;
    t.number = number;
    return t;
}

QJsonArray list(const double *v, int n)
{
    QJsonArray a;
    for (int i = 0; i < n; ++i) a.append(v[i]);
    return a;
}

// 設定の後ろに付ける台本の本体。{ } の中身は変えない
const char kBody[] = R"PY(

def material(alpha):
    return pra.Material(energy_absorption={"coeffs": alpha, "center_freqs": BANDS},
                        scattering={"coeffs": SCATTERING, "center_freqs": BANDS})


def wall(corners, m):
    return pra.wall_factory(np.array(corners, dtype=float).T, m.energy_absorption["coeffs"],
                            m.scattering["coeffs"])


def resampled(alpha):
    m = material(alpha)
    m.resample(pra.acoustics.OctaveBandsFactory(fs=FS))
    return m


def box_walls():
    x, y, z = BOX
    faces = ([(0, 0, 0), (0, 0, z), (0, y, z), (0, y, 0)], [(x, 0, 0), (x, y, 0), (x, y, z), (x, 0, z)],
             [(0, 0, 0), (x, 0, 0), (x, 0, z), (0, 0, z)], [(0, y, 0), (0, y, z), (x, y, z), (x, y, 0)],
             [(0, 0, 0), (0, y, 0), (x, y, 0), (x, 0, 0)], [(0, 0, z), (x, 0, z), (x, y, z), (0, y, z)])
    return [wall(f, resampled(a)) for f, a in zip(faces, ALPHA)]


def mesh_walls():
    v = np.array(VERTICES, dtype=float).reshape(-1, 3)
    # 法線を室の外へ向ける
    volume = sum(np.dot(v[t[0]], np.cross(v[t[1]], v[t[2]]))
                 for part in PARTS for t in np.reshape(part, (-1, 3)))
    walls = []
    for part, alpha in zip(PARTS, ALPHA):
        m = resampled(alpha)
        for t in np.reshape(part, (-1, 3)):
            walls.append(wall(v[t if volume > 0 else t[::-1]], m))
    return walls


def build(rays):
    options = dict(fs=FS, max_order=ORDER, ray_tracing=rays, air_absorption=AIR,
                   temperature=TEMPERATURE, humidity=HUMIDITY)
    if BOX and not OBSTACLES:
        names = ("west", "east", "south", "north", "floor", "ceiling")
        room = pra.ShoeBox(BOX, materials={n: material(a) for n, a in zip(names, ALPHA)}, **options)
    else:
        walls = box_walls() if BOX else mesh_walls()
        for o in OBSTACLES:
            # 面は立体の外から見て反時計回り。室から見た外側は立体の中なので、逆に回す
            m = resampled(o["alpha"])
            walls += [wall(f[::-1], m) for f in o["faces"]]
        room = pra.Room(walls, **options)
    room.set_sound_speed(SOUND_SPEED)
    for s in SOURCES:
        pattern = None
        if s["a"] < 1.0:                         # D = a + (1 - a) cos(theta)
            pattern = pra.directivities.CardioidFamily(orientation=np.array(s["aim"], dtype=float), p=s["a"])
        room.add_source(s["pos"], directivity=pattern)
    room.add_microphone_array(np.array(RECEIVERS, dtype=float).T)
    return room


def main():
    room = build(True)
    print("pyroomacoustics", pra.__version__, "/ volume %.1f m3" % room.get_volume(), flush=True)
    room.compute_rir()
    # 分数遅延の余白を捨てて、t = 0 を発音の時刻にそろえる。
    # pyroomacoustics の直接音は 1/r なので、1/(4 pi r) に直す
    lead = pra.constants.get("frac_delay_length") // 2
    script = pathlib.Path(__file__).resolve()
    for m in range(len(RECEIVERS)):
        parts = []
        for s, src in enumerate(SOURCES):
            h = np.asarray(room.rir[m][s], dtype=float)[lead:] * src["gain"] / (4.0 * np.pi)
            parts.append(np.concatenate([np.zeros(int(round(src["delay"] * FS))), h]))
        out = np.zeros(max(len(h) for h in parts))
        for h in parts:
            out[:len(h)] += h
        path = script.with_name("%s_R%d.wav" % (script.stem, m + 1))
        wavfile.write(str(path), FS, out.astype(np.float32))
        print("T30 %.2f s" % pra.experimental.measure_rt60(out, fs=FS, decay_db=30), path, flush=True)


if __name__ == "__main__":
    main()
)PY";

} // namespace

Text roomObj(const Project &p)
{
    Text t;
    double lo[3], hi[3];
    if (!roomBox(p, lo, hi)) return failed(Problem::NoRoom);
    t.text = QStringLiteral("# OpenFDTD-X room model\n# unit: metre, Z up (import with forward = Y, up = Z)\n");
    ObjWriter w(&t.text);
    const AcousticOpts &a = p.acoustic();
    w.begin(QStringLiteral("room"));
    if (!a.roomMesh.isEmpty()) {
        if (!roommesh::Model(a.roomMesh).check().ok()) return failed(Problem::BadRoom);
        const QVector<double> &v = a.roomMesh.vertices;
        QSet<QString> names;
        for (const AcousticOpts::RoomMeshPart &part : a.roomMesh.parts) {
            w.material(objName(part.name, &names));
            for (int i = 0; i + 2 < part.triangles.size(); i += 3) {
                std::vector<V3> f;
                for (int k = 0; k < 3; ++k) {
                    const int j = 3 * part.triangles[i + k];
                    f.push_back({ { v[j], v[j + 1], v[j + 2] } });
                }
                w.face(f);
            }
        }
    } else {
        // 名前は吸音表の並び (x の両端 = 後壁、y の両端 = 側壁) と同じ
        static const char *const face[6] = { "wall_x_min", "wall_x_max", "wall_y_min", "wall_y_max", "floor", "ceiling" };
        for (int f = 0; f < 6; ++f) {
            const int k = f / 2, u = (k + 1) % 3, v = (k + 2) % 3;
            std::vector<V3> q(4);
            for (int i = 0; i < 4; ++i) {
                V3 &c = q[std::size_t(i)];
                c[std::size_t(k)] = f % 2 ? hi[k] : lo[k];
                c[std::size_t(u)] = i == 1 || i == 2 ? hi[u] : lo[u];
                c[std::size_t(v)] = i >= 2 ? hi[v] : lo[v];
            }
            if (f % 2 == 0) std::reverse(q.begin(), q.end());
            w.material(QLatin1String(face[f]));
            w.face(q);
        }
    }
    for (int i = 0; i < p.geometries().size(); ++i) {
        const Geometry &g = p.geometries().at(i);
        const QString name = g.name.trimmed().isEmpty() ? QStringLiteral("geometry_%1").arg(i + 1) : g.name;
        if (!knownShape(g)) { ++t.omitted; continue; }
        // OBJ の材料は次の物体へ引き継がれる。書かないと、室の最後の部位と同じ材料になる
        w.material(w.begin(name));
        writeGeometry(&w, g);
        ++t.objects;
    }
    return t;
}

Text pyroomScript(const Project &p)
{
    const AcousticOpts &a = p.acoustic();
    double lo[3], hi[3];
    if (!roomBox(p, lo, hi)) return failed(Problem::NoRoom);
    for (const AcousticOpts::RoomFill &f : a.roomFills)
        if (f.extra.value(QLatin1String("enabled")).toBool(true)) return failed(Problem::FilledRoom);
    if (p.feeds().isEmpty()) return failed(Problem::NoSource);
    if (p.probes().isEmpty()) return failed(Problem::NoReceiver);

    const bool mesh = !a.roomMesh.isEmpty();
    const roommesh::Model model(a.roomMesh);
    if (mesh && !model.check().ok()) return failed(Problem::BadRoom);
    const auto inside = [&](const double v[3]) {
        if (mesh) return model.contains(v[0], v[1], v[2]);
        for (int k = 0; k < 3; ++k)
            if (!(v[k] > lo[k] && v[k] < hi[k])) return false;
        return true;
    };
    // 直方体は隅を原点に、メッシュの室は .ofd の座標のまま渡す
    const auto placed = [&](const double v[3]) {
        double q[3];
        for (int k = 0; k < 3; ++k) q[k] = mesh ? v[k] : v[k] - lo[k];
        return list(q, 3);
    };

    // 部位ごとの吸音率。役割の行から決める値は、同じ表面積の立方体で求める
    double size[3], alpha[6][6];
    for (int k = 0; k < 3; ++k) size[k] = mesh ? std::sqrt(model.check().surface / 6.0) : hi[k] - lo[k];
    const bool table = roomac::faceAbsorption(a, size, alpha);
    QJsonArray walls, parts;
    if (mesh) {
        static const int faceOf[5] = { -1, 5, 2, 0, 4 };       // 役割 → alpha の行
        for (const AcousticOpts::RoomMeshPart &part : a.roomMesh.parts) {
            const int f = part.role >= 1 && part.role <= 4 ? faceOf[part.role] : -1;
            if (!part.hasAlpha && (!table || f < 0)) return failed(Problem::NoAbsorption);
            walls.append(list(part.hasAlpha ? part.alpha : alpha[f], 6));
            QJsonArray tri;
            for (int i : part.triangles) tri.append(i);
            parts.append(tri);
        }
    } else {
        if (!table) return failed(Problem::NoAbsorption);
        for (const double *row : alpha) walls.append(list(row, 6));
    }

    QJsonArray sources, receivers;
    for (int i = 0; i < (a.multiSource ? int(p.feeds().size()) : 1); ++i) {
        const Feed &f = p.feeds().at(i);
        const double v[3] = { f.x, f.y, f.z };
        if (!inside(v)) return failed(Problem::SourceOutside, i + 1);
        QJsonObject s;
        s["pos"] = placed(v);
        s["gain"] = i < a.feedDrives.size() ? a.feedDrives.at(i).gain : 1.0;
        s["delay"] = i < a.feedDrives.size() ? a.feedDrives.at(i).delaySec : 0.0;
        const AcousticOpts::FeedDrive drive = i < a.feedDrives.size() ? a.feedDrives.at(i) : AcousticOpts::FeedDrive();
        const double pattern = directivity(drive.directivity);
        if (pattern < 0.0 || (pattern < 1.0 && drive.aimIsZero())) return failed(Problem::BadDirectivity, i + 1);
        s["a"] = pattern;
        if (pattern < 1.0) s["aim"] = list(drive.aim, 3);
        sources.append(s);
    }
    for (int i = 0; i < p.probes().size(); ++i) {
        const Probe &r = p.probes().at(i);
        const double v[3] = { r.x, r.y, r.z };
        if (!inside(v)) return failed(Problem::ReceiverOutside, i + 1);
        receivers.append(placed(v));
    }

    Text t;
    QJsonArray obstacles;
    for (int i = 0; i < p.geometries().size(); ++i) {
        struct Faces : FaceSink {
            std::vector<std::vector<V3>> all;
            void face(const std::vector<V3> &q) override { all.push_back(q); }
        } w;
        w.round = kRoundScript;
        Geometry g = p.geometries().at(i);
        bool fits = true;
        if (!mesh && g.shape == 1)                   // 直方体は、室に入っている部分だけにする
            for (int k = 0; k < 3; ++k) {
                const double from = std::min(g.g[2 * k], g.g[2 * k + 1]), to = std::max(g.g[2 * k], g.g[2 * k + 1]);
                g.g[2 * k] = std::max(from, lo[k]);
                g.g[2 * k + 1] = std::min(to, hi[k]);
                fits = fits && g.g[2 * k + 1] > g.g[2 * k];
            }
        fits = fits && writeGeometry(&w, g);
        V3 mid = { { 0, 0, 0 } };
        int count = 0;
        for (const auto &f : w.all) for (const V3 &v : f) { ++count; for (std::size_t k = 0; k < 3; ++k) mid[k] += v[k]; }
        const double eps = 1e-6;
        QJsonArray faces;
        for (const auto &f : w.all) {
            QJsonArray face;
            bool onWall[6] = { true, true, true, true, true, true };
            for (const V3 &v : f) {
                double q[3];                         // 壁に触れる角は中とみなす
                for (std::size_t k = 0; k < 3; ++k) {
                    q[k] = v[k] + 1e-4 * (mid[k] / count - v[k]);
                    onWall[2 * k] = onWall[2 * k] && std::fabs(v[k] - lo[k]) < eps;
                    onWall[2 * k + 1] = onWall[2 * k + 1] && std::fabs(v[k] - hi[k]) < eps;
                }
                fits = fits && inside(q);
                const QJsonArray at = placed(v.data());
                if (face.isEmpty() || (face.last() != at && face.first() != at)) face.append(at);
            }
            // 室の壁に重なる面は音が届かない。残すと、同じ平面に壁が 2 枚できる
            const bool hidden = !mesh && std::any_of(onWall, onWall + 6, [](bool b) { return b; });
            if (!hidden && face.size() >= 3) faces.append(face);
        }
        if (!fits) { ++t.omitted; continue; }
        ++t.objects;
        QJsonObject o;
        o["alpha"] = obstacleAlpha(p, i + 1);
        o["faces"] = faces;
        obstacles.append(o);
    }
    // 数と配列だけなので、JSON の書き方がそのまま Python の式になる
    const auto put = [&t](const char *name, const QJsonArray &v) {
        t.text += QLatin1String(name) + QStringLiteral(" = ")
                + QString::fromUtf8(QJsonDocument(v).toJson(QJsonDocument::Compact)) + QLatin1Char('\n');
    };
    const auto set = [&t](const char *name, const QString &v) {
        t.text += QLatin1String(name) + QStringLiteral(" = ") + v + QLatin1Char('\n');
    };
    const AcousticOpts::GaParams &g = a.ga;
    QJsonArray scatter;
    if (g.scatteringIsArray)
        scatter = p.ofdxExtra().value("acoustic").toObject().value("ga").toObject().value("scattering").toArray();
    if (scatter.isEmpty()) scatter.append(g.scattering);
    while (scatter.size() < 6) scatter.append(scatter.last());
    while (scatter.size() > 6) scatter.removeLast();

    t.text = QStringLiteral(
        "# OpenFDTD-X が書いた、pyroomacoustics で RIR を計算する台本\n"
        "#   pip install pyroomacoustics scipy\n"
        "#   python <このファイル>      → 同じ場所に <名前>_R1.wav … (受音点ごと、32 bit 浮動小数点)\n"
        "# 鏡像法と光線追跡。吸音率は入射角によらない扱い。円や球の障害物は 16 角形の平らな面で表す。\n"
        "# 音源の指向性の a は、帯域の平均。次のものは入っていない :\n"
        "#   回折、面ごとの散乱係数 (室の値だけを使う)、室からはみ出す障害物\n"
        "import pathlib\n\n"
        "import numpy as np\n"
        "import pyroomacoustics as pra\n"
        "from scipy.io import wavfile\n\n");
    set("FS", QStringLiteral("48000"));
    set("SOUND_SPEED", QStringLiteral("343.0"));
    set("ORDER", QString::number(g.hasImageOrder ? g.imageOrder : 2));
    set("AIR", QLatin1String(!g.hasAir || g.airAbsorption ? "True" : "False"));
    set("TEMPERATURE", num(g.hasTemp ? g.temperatureC : 20.0));
    set("HUMIDITY", num(g.hasHumid ? g.humidityPct : 50.0));
    set("BANDS", QStringLiteral("[125, 250, 500, 1000, 2000, 4000]"));
    put("SCATTERING", scatter);
    put("SOURCES", sources);
    put("RECEIVERS", receivers);
    put("ALPHA", walls);
    put("BOX", mesh ? QJsonArray() : list(size, 3));
    put("VERTICES", mesh ? list(a.roomMesh.vertices.constData(), int(a.roomMesh.vertices.size())) : QJsonArray());
    put("PARTS", parts);
    put("OBSTACLES", obstacles);
    t.text += QString::fromUtf8(kBody);
    return t;
}

} // namespace acexport
} // namespace ofd
