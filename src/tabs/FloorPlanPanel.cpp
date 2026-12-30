// FloorPlanPanel.cpp — 詳細は .h
#include "FloorPlanPanel.h"
#include "../core/Project.h"
#include "../io/FloorPlanImport.h"
#include "../io/MeshImporter.h"
#include "../I18n.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>

using namespace ofd;
namespace plan = ofd::em::floorplan;

namespace {
const bool s_reg = [] {
    I18n::reg("fpl_use", "間取り (壁) の反射と透過を計算する", "Compute reflections and penetration from the floor plan (walls)");
    I18n::reg("fpl_hint",
              "▸ 壁・床・天井での鏡面反射と、壁の透過を追います。壁の端での回折と、家具や人での"
              "散乱は含まないので、壁の陰の電力は小さめに出ます。",
              "▸ Follows mirror reflections from walls, floor and ceiling and penetration through walls. "
              "Diffraction at wall ends and scattering from furniture or people are not included, so power "
              "in the shadow of walls comes out low.");
    I18n::reg("fpl_import", "取り込みの単位", "Import unit");
    I18n::reg("fpl_u_file", "ファイルの単位", "Unit in the file");
    I18n::reg("fpl_cut", "3D モデルを切る高さ [m]", "Cut height for 3D models [m]");
    I18n::reg("fpl_merge", "二重線を 1 枚の壁にまとめる", "Merge double lines into one wall");
    I18n::reg("fpl_merge_tip",
              "間隔 0.5 m 以下の平行な 2 本の線を、中心線と厚さの 1 枚の壁にします。壁を 1 本の線で"
              "描いた図では外してください。",
              "Two parallel lines up to 0.5 m apart become one wall with a centre line and a thickness. "
              "Turn this off for drawings that show each wall as a single line.");
    I18n::reg("fpl_newwall", "新しい壁", "New walls");
    I18n::reg("fpl_apply_all", "選んだ行 (無ければ全部) に適用", "Apply to selected rows (or all)");
    I18n::reg("fpl_add", "壁を追加", "Add wall");
    I18n::reg("fpl_del", "選んだ壁を削除", "Delete selected walls");
    I18n::reg("fpl_example", "例を入れる", "Load an example");
    I18n::reg("fpl_example_tip",
              "20 × 12 m の事務所の壁と、2 台の AP を入れます。今の壁・局の配置・アンテナの高さは"
              "置き換わります。",
              "Loads the walls of a 20 x 12 m office and two APs. The current walls, AP layout and antenna "
              "heights are replaced.");
    I18n::reg("fpl_c_mat", "材料", "Material");
    I18n::reg("fpl_c_thick", "厚さ [mm]", "Thickness [mm]");
    I18n::reg("fpl_c_height", "高さ [m]", "Height [m]");
    I18n::reg("fpl_c_height_tip", "0 = 天井まで。低い間仕切りは高さを入れてください",
              "0 = up to the ceiling. Enter a height for low partitions");
    I18n::reg("fpl_loss", "壁 1 枚の損失", "Loss per wall");
    I18n::reg("fpl_loss_tip",
              "材料の表を使わないとき、直進する経路が壁を 1 枚通るごとに引く量です。反射は計算しません",
              "Used when the material table is off: the direct path loses this much per wall crossed. "
              "Reflections are not computed");
    I18n::reg("fpl_floor", "床", "Floor");
    I18n::reg("fpl_ceiling", "天井", "Ceiling");
    I18n::reg("fpl_none", "無し", "None");
    I18n::reg("fpl_ch", "天井の高さ", "Ceiling height");
    I18n::reg("fpl_order", "反射の回数", "Reflections");
    I18n::reg("fpl_order_suffix", " 回まで", " at most");
    I18n::reg("fpl_coherent", "経路の位相も入れて足す", "Add paths with their phase");
    I18n::reg("fpl_coherent_tip",
              "外すと電力の和で、数波長の範囲で平均した受信電力になります。入れると、その 1 点・"
              "その周波数での強め合いと弱め合いが出ます。",
              "Off: sum of powers, i.e. the received power averaged over a few wavelengths. On: constructive "
              "and destructive interference at that exact point and frequency.");
    I18n::reg("fpl_link", "経路を調べる受信点", "Receiver for the path analysis");
    I18n::reg("fpl_link_hint", "図をクリックしても動かせます", "or click the drawing");
    I18n::reg("fpl_walls", "%1 枚の壁", "%1 walls");
    I18n::reg("fpl_i_ok", "%1: 線 %2 本から壁 %3 枚。大きさ %4 × %5 m。中心を原点に移しました。",
              "%1: %3 walls from %2 lines. Size %4 x %5 m. The centre was moved to the origin.");
    I18n::reg("fpl_i_skip", "読まなかった要素が %1 個あります (円・曲線・文字・部品など)。",
              "%1 elements were not read (circles, curves, text, blocks and so on).");
    I18n::reg("fpl_i_arc", "円弧 %1 か所は直線で近似しました。", "%1 arcs were replaced by straight lines.");
    I18n::reg("fpl_i_many", "壁は %1 枚までです (このファイルは %2 枚)。間取り以外の線を除いてから読んでください。",
              "At most %1 walls are supported (this file gives %2). Remove lines that are not walls first.");
    I18n::reg("fpl_e_unit", "ファイルに長さの単位がありません。「取り込みの単位」を選んで読み直してください。",
              "The file has no length unit. Choose an import unit and load it again.");
    I18n::reg("fpl_e_lines", "線が見つかりません。", "No lines were found.");
    I18n::reg("fpl_e_cut", "高さ %1 m で切った断面に線がありません (モデルの高さは %2 m)。",
              "The section at %1 m is empty (the model is %2 m tall).");
    I18n::reg("fpl_e_read", "読めませんでした: %1", "Could not be read: %1");
    I18n::reg("fpl_m_concrete", "コンクリート", "Concrete");
    I18n::reg("fpl_m_brick", "レンガ", "Brick");
    I18n::reg("fpl_m_plasterboard", "石膏ボード", "Plasterboard");
    I18n::reg("fpl_m_wood", "木", "Wood");
    I18n::reg("fpl_m_glass", "ガラス", "Glass");
    I18n::reg("fpl_m_ceiling", "天井板", "Ceiling board");
    I18n::reg("fpl_m_chipboard", "パーティクルボード", "Chipboard");
    I18n::reg("fpl_m_plywood", "合板", "Plywood");
    I18n::reg("fpl_m_marble", "大理石", "Marble");
    I18n::reg("fpl_m_floorboard", "床板", "Floorboard");
    I18n::reg("fpl_m_metal", "金属", "Metal");
    return true;
}();

const int kMaxWalls = 2000;
const double kUnits[] = { 0.0, 1.0, 1e-2, 1e-3, 0.0254, 0.3048 };

QColor wallColor(int material)
{
    static const char *const colors[] = { "#4A4A4A", "#A4442E", "#8E8CD8", "#A06A2C", "#2B9FD9", "#7A8F6A",
                                          "#B98B4E", "#C9A15A", "#7D7D8C", "#8A5A2B", "#101010" };
    return QColor(material >= 0 && material < 11 ? colors[material] : "#4A4A4A");
}

// 平面図。壁・局・受信点・経路。クリックした位置を渡す
class PlanView : public QWidget {
public:
    explicit PlanView(QWidget *parent) : QWidget(parent) { setMinimumHeight(300); setCursor(Qt::CrossCursor); }
    std::vector<plan::Wall> walls;
    std::vector<em::propagation::AccessPoint> aps;
    std::vector<plan::Path> paths;
    QPointF link;
    std::function<void(double, double)> clicked;

protected:
    // 図の範囲 (中心と、1 m あたりの画素)
    void frame(double *cx, double *cy, double *scale) const
    {
        double lo[2] = { link.x(), link.y() }, hi[2] = { link.x(), link.y() };
        auto grow = [&](double x, double y) {
            lo[0] = std::min(lo[0], x); hi[0] = std::max(hi[0], x);
            lo[1] = std::min(lo[1], y); hi[1] = std::max(hi[1], y);
        };
        for (const plan::Wall &w : walls) { grow(w.x1, w.y1); grow(w.x2, w.y2); }
        for (const em::propagation::AccessPoint &a : aps) grow(a.x_m, a.y_m);
        *cx = 0.5 * (lo[0] + hi[0]);
        *cy = 0.5 * (lo[1] + hi[1]);
        *scale = std::min((width() - 40) / std::max(1.0, hi[0] - lo[0]), (height() - 50) / std::max(1.0, hi[1] - lo[1]));
    }
    void mousePressEvent(QMouseEvent *e) override
    {
        double cx, cy, s;
        frame(&cx, &cy, &s);
        if (e->button() == Qt::LeftButton && clicked)
            clicked(cx + (e->position().x() - 0.5 * width()) / s, cy - (e->position().y() - 0.5 * height()) / s);
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(), Qt::white);
        double cx, cy, s;
        frame(&cx, &cy, &s);
        auto at = [&](double x, double y) { return QPointF(0.5 * width() + (x - cx) * s, 0.5 * height() - (y - cy) * s); };
        double best = 0.0;
        for (const plan::Path &q : paths) best = std::max(best, std::norm(q.gain));
        for (const plan::Path &q : paths) {
            // 最も強い経路から 40 dB で薄く消える
            const double level = best > 0.0 ? 1.0 + 10.0 * std::log10(std::max(1e-30, std::norm(q.gain)) / best) / 40.0 : 0.0;
            if (level <= 0.02) continue;
            QColor c(q.reflections == 0 ? "#D83B01" : "#107C10");
            c.setAlphaF(float(0.15 + 0.85 * level));
            p.setPen(QPen(c, 0.8 + 1.4 * level));
            for (std::size_t k = 3; k + 2 < q.points.size(); k += 3)
                p.drawLine(at(q.points[k - 3], q.points[k - 2]), at(q.points[k], q.points[k + 1]));
        }
        for (const plan::Wall &w : walls) {
            QPen pen(wallColor(w.material), std::max(2.0, w.thickness_m * s), w.height_m > 0.0 ? Qt::DashLine : Qt::SolidLine, Qt::FlatCap);
            p.setPen(pen);
            p.drawLine(at(w.x1, w.y1), at(w.x2, w.y2));
        }
        p.setPen(QPen(Qt::black, 1));
        p.setBrush(QColor("#FFD54F"));
        for (std::size_t k = 0; k < aps.size(); ++k) {
            const QPointF c = at(aps[k].x_m, aps[k].y_m);
            p.drawPolygon(QPolygonF({ c + QPointF(0, -7), c + QPointF(7, 5), c + QPointF(-7, 5) }));
            p.drawText(c + QPointF(9, 5), QStringLiteral("AP%1").arg(k + 1));
        }
        p.setBrush(QColor("#0078D4"));
        p.drawEllipse(at(link.x(), link.y()), 5, 5);
        // 縮尺
        double bar = std::pow(10.0, std::floor(std::log10(100.0 / s)));
        for (double m : { 5.0, 2.0 }) if (bar * m * s <= 110.0) { bar *= m; break; }
        p.setPen(QPen(Qt::black, 2));
        p.drawLine(QPointF(12, height() - 10), QPointF(12 + bar * s, height() - 10));
        p.drawText(QPointF(16 + bar * s, height() - 6), QStringLiteral("%1 m").arg(bar));
        p.setPen(QColor("#d4d4d4"));
        p.setBrush(Qt::NoBrush);
        p.drawRect(rect().adjusted(0, 0, -1, -1));
    }
};

QComboBox *materialBox(QWidget *parent, bool none)
{
    auto *c = new QComboBox(parent);
    if (none) c->addItem(I18n::tr("fpl_none"), QString());
    for (std::size_t k = 0; k < plan::materials().size(); ++k)
        c->addItem(floorPlanMaterialName(int(k)), QString::fromLatin1(plan::materials()[k].key));
    return c;
}

QDoubleSpinBox *spin(QWidget *parent, double lo, double hi, double step, int decimals, const char *unit)
{
    auto *s = new QDoubleSpinBox(parent);
    s->setRange(lo, hi);
    s->setSingleStep(step);
    s->setDecimals(decimals);
    s->setKeyboardTracking(false);
    if (*unit) s->setSuffix(QLatin1Char(' ') + QString::fromLatin1(unit));
    return s;
}
} // namespace

QString ofd::floorPlanMaterialName(int material)
{
    if (material < 0 || material >= int(plan::materials().size())) return I18n::tr("fpl_none");
    return I18n::tr(QByteArray("fpl_m_") + plan::materials()[std::size_t(material)].key);
}

int ofd::floorPlanMaterialIndex(const QString &key)
{
    for (std::size_t k = 0; k < plan::materials().size(); ++k)
        if (key == QLatin1String(plan::materials()[k].key)) return int(k);
    return -1;
}

plan::Plan ofd::floorPlanOf(const FloorPlanOpts &o)
{
    plan::Plan p;
    for (const FloorPlanOpts::Wall &w : o.walls)
        p.walls.push_back({ w.x1, w.y1, w.x2, w.y2, std::max(0, floorPlanMaterialIndex(w.material)),
                            w.thickness_mm * 1e-3, w.height_m });
    p.floor = floorPlanMaterialIndex(o.floor);
    p.ceiling = floorPlanMaterialIndex(o.ceiling);
    p.ceilingHeight_m = o.ceiling_m;
    p.wallLossDb = o.materials ? -1.0 : o.wallLoss_dB;
    return p;
}

FloorPlanPanel::FloorPlanPanel(Project *project, QWidget *parent)
    : QWidget(parent), m_p(project)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    m_use = new QCheckBox(I18n::tr("fpl_use"), this);
    m_use->setObjectName("fpl_use");
    v->addWidget(m_use);
    m_body = new QWidget(this);
    v->addWidget(m_body);
    auto *b = new QVBoxLayout(m_body);
    b->setContentsMargins(0, 0, 0, 0);
    auto *hint = new QLabel(I18n::tr("fpl_hint"), m_body);
    hint->setWordWrap(true);
    b->addWidget(hint);

    auto row = [&](std::initializer_list<QWidget *> items) {
        auto *h = new QHBoxLayout();
        for (QWidget *w : items) h->addWidget(w);
        h->addStretch(1);
        b->addLayout(h);
    };
    auto label = [&](const char *key) { return new QLabel(I18n::tr(key), m_body); };

    m_unit = new QComboBox(m_body);
    m_unit->addItems({ I18n::tr("fpl_u_file"), "m", "cm", "mm", "inch", "ft" });
    m_unit->setObjectName("fpl_unit");
    m_cut = spin(m_body, 0.01, 100.0, 0.1, 2, "");
    m_cut->setValue(1.2);
    m_merge = new QCheckBox(I18n::tr("fpl_merge"), m_body);
    m_merge->setObjectName("fpl_merge");
    m_merge->setToolTip(I18n::tr("fpl_merge_tip"));
    m_merge->setChecked(true);
    row({ label("fpl_import"), m_unit, label("fpl_cut"), m_cut, m_merge });
    m_imported = new QLabel(m_body);
    m_imported->setWordWrap(true);
    m_imported->hide();
    b->addWidget(m_imported);

    m_material = materialBox(m_body, false);
    m_material->setObjectName("fpl_material");
    m_material->setCurrentIndex(2);
    m_thickness = spin(m_body, 0.1, 2000.0, 10.0, 1, "mm");
    m_thickness->setValue(100.0);
    m_height = spin(m_body, 0.0, 100.0, 0.1, 2, "m");
    m_height->setToolTip(I18n::tr("fpl_c_height_tip"));
    auto *applyAll = new QPushButton(I18n::tr("fpl_apply_all"), m_body);
    applyAll->setObjectName("fpl_apply_all");
    row({ label("fpl_newwall"), m_material, m_thickness, label("fpl_c_height"), m_height, applyAll });

    m_walls = new QTableWidget(0, 7, m_body);
    m_walls->setObjectName("fpl_table");
    m_walls->setHorizontalHeaderLabels({ "x1 [m]", "y1 [m]", "x2 [m]", "y2 [m]", I18n::tr("fpl_c_mat"),
                                         I18n::tr("fpl_c_thick"), I18n::tr("fpl_c_height") });
    m_walls->horizontalHeaderItem(6)->setToolTip(I18n::tr("fpl_c_height_tip"));
    m_walls->verticalHeader()->setDefaultSectionSize(24);
    m_walls->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_walls->setMinimumHeight(190);
    b->addWidget(m_walls);
    auto *add = new QPushButton(I18n::tr("fpl_add"), m_body);
    auto *del = new QPushButton(I18n::tr("fpl_del"), m_body);
    auto *example = new QPushButton(I18n::tr("fpl_example"), m_body);
    add->setObjectName("fpl_add");
    del->setObjectName("fpl_del");
    example->setObjectName("fpl_example");
    example->setToolTip(I18n::tr("fpl_example_tip"));
    row({ add, del, example });

    m_floor = materialBox(m_body, true);
    m_ceiling = materialBox(m_body, true);
    m_floor->setObjectName("fpl_floor");
    m_ceiling->setObjectName("fpl_ceiling");
    auto *ceilingHeight = spin(m_body, 0.5, 100.0, 0.1, 2, "m");
    ceilingHeight->setObjectName("fpl_ceiling_m");
    m_loss = spin(m_body, 0.0, 100.0, 1.0, 1, "dB");
    m_loss->setToolTip(I18n::tr("fpl_loss_tip"));
    row({ label("fpl_floor"), m_floor, label("fpl_ceiling"), m_ceiling, label("fpl_ch"), ceilingHeight });
    m_order = new QSpinBox(m_body);
    m_order->setObjectName("fpl_order");
    m_order->setRange(0, 5);
    m_order->setSuffix(I18n::tr("fpl_order_suffix"));
    m_coherent = new QCheckBox(I18n::tr("fpl_coherent"), m_body);
    m_coherent->setToolTip(I18n::tr("fpl_coherent_tip"));
    row({ label("fpl_order"), m_order, m_coherent, label("fpl_loss"), m_loss });
    m_linkX = spin(m_body, -1e5, 1e5, 0.5, 2, "m");
    m_linkY = spin(m_body, -1e5, 1e5, 0.5, 2, "m");
    m_linkX->setObjectName("fpl_link_x");
    m_linkY->setObjectName("fpl_link_y");
    row({ label("fpl_link"), new QLabel("x", m_body), m_linkX, new QLabel("y", m_body), m_linkY, label("fpl_link_hint") });
    m_note = new QLabel(m_body);
    m_note->setObjectName("fpl_note");
    m_note->setWordWrap(true);
    b->addWidget(m_note);
    auto *view = new PlanView(m_body);
    view->clicked = [this](double x, double y) {
        m_updating = true;
        m_linkX->setValue(std::round(x * 100.0) / 100.0);
        m_linkY->setValue(std::round(y * 100.0) / 100.0);
        m_updating = false;
        store();
    };
    m_view = view;
    b->addWidget(view);

    // 天井の高さは 1 か所でしか使わないので、欄そのものはここで結ぶ
    connect(ceilingHeight, &QDoubleSpinBox::valueChanged, this, [this](double value) {
        if (m_updating) return;
        m_p->channel().plan.ceiling_m = value;
        store();
    });
    connect(m_use, &QCheckBox::toggled, this, [this](bool on) {
        m_body->setVisible(on);
        store();
    });
    connect(m_coherent, &QCheckBox::toggled, this, &FloorPlanPanel::store);
    for (QComboBox *c : { m_floor, m_ceiling }) connect(c, &QComboBox::currentIndexChanged, this, &FloorPlanPanel::store);
    for (QDoubleSpinBox *s : { m_loss, m_linkX, m_linkY }) connect(s, &QDoubleSpinBox::valueChanged, this, &FloorPlanPanel::store);
    connect(m_order, &QSpinBox::valueChanged, this, &FloorPlanPanel::store);
    connect(m_walls, &QTableWidget::cellChanged, this, &FloorPlanPanel::onCell);
    connect(add, &QPushButton::clicked, this, [this] {
        if (m_p->channel().plan.walls.size() >= kMaxWalls) return;
        m_p->channel().plan.walls.push_back({ -2.0, 0.0, 2.0, 0.0, m_material->currentData().toString(),
                                              m_thickness->value(), m_height->value() });
        fillWalls();
        m_walls->selectRow(m_walls->rowCount() - 1);
        store();
    });
    auto selected = [this] {
        QVector<int> rows;
        for (const QModelIndex &i : m_walls->selectionModel()->selectedRows()) rows << i.row();
        std::sort(rows.begin(), rows.end(), std::greater<int>());
        return rows;
    };
    connect(del, &QPushButton::clicked, this, [this, selected] {
        for (int r : selected()) m_p->channel().plan.walls.remove(r);
        fillWalls();
        store();
    });
    connect(applyAll, &QPushButton::clicked, this, [this, selected] {
        QVector<FloorPlanOpts::Wall> &walls = m_p->channel().plan.walls;
        QVector<int> rows = selected();
        if (rows.isEmpty()) for (int k = 0; k < walls.size(); ++k) rows << k;
        for (int r : rows) {
            walls[r].material = m_material->currentData().toString();
            walls[r].thickness_mm = m_thickness->value();
            walls[r].height_m = m_height->value();
        }
        fillWalls();
        store();
    });
    connect(example, &QPushButton::clicked, this, &FloorPlanPanel::loadExample);
    refresh();
}

void FloorPlanPanel::refresh()
{
    const FloorPlanOpts &o = m_p->channel().plan;
    m_updating = true;
    m_use->setChecked(o.use);
    m_body->setVisible(o.use);
    m_floor->setCurrentIndex(std::max(0, m_floor->findData(o.floor)));
    m_ceiling->setCurrentIndex(std::max(0, m_ceiling->findData(o.ceiling)));
    findChild<QDoubleSpinBox *>("fpl_ceiling_m")->setValue(o.ceiling_m);
    m_loss->setValue(o.wallLoss_dB);
    m_loss->setEnabled(!o.materials);
    m_order->setValue(o.order);
    m_order->setEnabled(o.materials);
    m_coherent->setChecked(o.coherent);
    m_coherent->setEnabled(o.materials);
    m_linkX->setValue(o.linkX_m);
    m_linkY->setValue(o.linkY_m);
    m_updating = false;
    fillWalls();
}

void FloorPlanPanel::fillWalls()
{
    const QVector<FloorPlanOpts::Wall> &walls = m_p->channel().plan.walls;
    m_updating = true;
    m_walls->setRowCount(0);
    m_walls->setRowCount(int(walls.size()));
    for (int r = 0; r < walls.size(); ++r) {
        const FloorPlanOpts::Wall &w = walls[r];
        const double v[7] = { w.x1, w.y1, w.x2, w.y2, 0.0, w.thickness_mm, w.height_m };
        for (int c = 0; c < 7; ++c)
            if (c != 4) m_walls->setItem(r, c, new QTableWidgetItem(QString::number(v[c], 'g', 6)));
        QComboBox *box = materialBox(m_walls, false);
        box->setCurrentIndex(std::max(0, box->findData(w.material)));
        connect(box, &QComboBox::currentIndexChanged, this, [this, r, box] {
            m_p->channel().plan.walls[r].material = box->currentData().toString();
            store();
        });
        m_walls->setCellWidget(r, 4, box);
    }
    m_updating = false;
    setPicture({}, {});
}

void FloorPlanPanel::onCell(int row, int column)
{
    if (m_updating) return;
    FloorPlanOpts::Wall &w = m_p->channel().plan.walls[row];
    double *const field[7] = { &w.x1, &w.y1, &w.x2, &w.y2, nullptr, &w.thickness_mm, &w.height_m };
    bool ok = false;
    const double v = m_walls->item(row, column)->text().trimmed().toDouble(&ok);
    ok = ok && std::isfinite(v) && std::fabs(v) < 1e6 && (column < 4 || v >= 0.0) && (column != 5 || v > 0.0);
    if (!ok) {                                   // 読めない値は元に戻す
        m_updating = true;
        m_walls->item(row, column)->setText(QString::number(*field[column], 'g', 6));
        m_updating = false;
        return;
    }
    *field[column] = v;
    store();
}

// 壁と天井の高さ以外の欄を取り込んで、計算し直してもらう
void FloorPlanPanel::store()
{
    if (m_updating) return;
    FloorPlanOpts &o = m_p->channel().plan;
    o.use = m_use->isChecked();
    o.floor = m_floor->currentData().toString();
    o.ceiling = m_ceiling->currentData().toString();
    o.wallLoss_dB = m_loss->value();
    o.order = m_order->value();
    o.coherent = m_coherent->isChecked();
    o.linkX_m = m_linkX->value();
    o.linkY_m = m_linkY->value();
    m_p->touch();
    setPicture({}, {});
    emit edited();
}

void FloorPlanPanel::setPicture(const std::vector<em::propagation::AccessPoint> &aps,
                                const std::vector<plan::Path> &paths)
{
    auto *view = static_cast<PlanView *>(m_view);
    const FloorPlanOpts &o = m_p->channel().plan;
    view->walls = floorPlanOf(o).walls;
    view->link = QPointF(o.linkX_m, o.linkY_m);
    if (!aps.empty()) view->aps = aps;           // 計算を待つ間は、局は前のまま
    view->paths = paths;
    view->update();
}

void FloorPlanPanel::setMessage(const QString &text, bool error)
{
    m_note->setText(text);
    m_note->setStyleSheet(error ? "color:#C50F1F;" : "color:#666;");
    m_note->setVisible(!text.isEmpty());
}

bool FloorPlanPanel::importFile(const QString &path, QString *message)
{
    FloorPlanFile f;
    QString err;
    auto done = [&](bool ok, const QString &text) {
        if (message) *message = text;
        m_imported->setText(text);
        m_imported->setStyleSheet(ok ? "color:#107C10;" : "color:#C50F1F;");
        m_imported->show();
        return ok;
    };
    if (!loadFloorPlan(path, kUnits[m_unit->currentIndex()], m_cut->value(), &f, &err)) {
        if (!m_use->isChecked()) m_use->setChecked(true);         // 単位の欄を見せる
        return done(false, f.needsUnit ? I18n::tr("fpl_e_unit") : I18n::tr("fpl_e_read").arg(err));
    }
    const std::vector<plan::Wall> walls = plan::wallsFromLines(
        f.lines, m_merge->isChecked() ? 0.5 : 0.0, m_thickness->value() * 1e-3, m_material->currentIndex());
    if (walls.empty()) {
        if (!m_use->isChecked()) m_use->setChecked(true);
        return done(false, f.zMax_m > f.zMin_m
                               ? I18n::tr("fpl_e_cut").arg(m_cut->value()).arg(f.zMax_m - f.zMin_m, 0, 'g', 4)
                               : I18n::tr("fpl_e_lines"));
    }
    if (walls.size() > std::size_t(kMaxWalls))
        return done(false, I18n::tr("fpl_i_many").arg(kMaxWalls).arg(walls.size()));
    FloorPlanOpts &o = m_p->channel().plan;
    o.walls.clear();
    auto mm = [](double v) { return std::round(v * 1e4) / 1e4; };     // 0.1 mm より細かい端数は落とす
    for (const plan::Wall &w : walls)
        o.walls.push_back({ mm(w.x1), mm(w.y1), mm(w.x2), mm(w.y2), m_material->currentData().toString(),
                            std::round(w.thickness_m * 1e4) / 10.0, m_height->value() });
    o.use = true;
    refresh();
    QString text = I18n::tr("fpl_i_ok").arg(QFileInfo(path).fileName()).arg(f.lines.size()).arg(walls.size())
                       .arg(f.width_m, 0, 'f', 2).arg(f.depth_m, 0, 'f', 2);
    if (f.skipped > 0) text += QLatin1Char('\n') + I18n::tr("fpl_i_skip").arg(f.skipped);
    if (f.arcs > 0) text += QLatin1Char('\n') + I18n::tr("fpl_i_arc").arg(f.arcs);
    done(true, text);
    store();
    return true;
}

void FloorPlanPanel::loadExample()
{
    ChannelOpts &c = m_p->channel();
    FloorPlanOpts o;
    o.use = true;
    const QString concrete = QStringLiteral("concrete"), glass = QStringLiteral("glass"),
                  board = QStringLiteral("plasterboard"), wood = QStringLiteral("wood");
    o.walls = {
        { -10, -6, 10, -6, glass, 12, 0 },     { 10, -6, 10, 6, concrete, 200, 0 },
        { 10, 6, -10, 6, concrete, 200, 0 },   { -10, 6, -10, -6, concrete, 200, 0 },
        { -10, 1, -6.5, 1, board, 100, 0 },    { -5.6, 1, 2, 1, board, 100, 0 },      // 会議室 2 つ
        { -3, 1, -3, 6, board, 100, 0 },       { 2, 1, 2, 2, board, 100, 0 },
        { 2, 2.9, 2, 6, board, 100, 0 },       { 6, 6, 6, 1.5, concrete, 200, 0 },    // 階段室
        { 6, 1.5, 10, 1.5, concrete, 200, 0 }, { -6, -3, -1, -3, wood, 30, 1.4 },     // 低い間仕切り
        { 1, -3, 6, -3, wood, 30, 1.4 },
    };
    o.linkX_m = 8.0;
    o.linkY_m = -4.0;
    c.plan = o;
    c.apLayout = 1;
    c.apCoords = QStringLiteral("-5, 0\n5, -1");
    c.hTx_m = 2.5;
    c.hRx_m = 1.2;
    c.eirp_dBm = 20.0;
    c.threshold_dBm = -65.0;
    c.rxCoords = QStringLiteral("-8, 3\n-6, 0\n4, 0\n4, 4");
    m_imported->hide();
    refresh();
    m_p->touch();
    emit exampleLoaded();
}
