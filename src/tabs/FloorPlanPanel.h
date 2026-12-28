// FloorPlanPanel.h — 電波伝搬タブの「間取り」の欄。
//
// 壁の表 (図面・3D モデルから取り込める) と、床・天井・反射の回数の設定。計算は
// ChannelTab が em/FloorPlan で行い、選んだ受信点までの経路をここの平面図に描く。
// 設定は Project::channel().plan (.ofdx "channel.floor_plan")。
#pragma once
#include "../em/FloorPlan.h"

#include <QWidget>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QSpinBox;
class QTableWidget;

namespace ofd {

class Project;
struct FloorPlanOpts;

// 材料の名前 (画面の言葉) と、.ofdx の key → 番号 (知らない key と空は −1)
QString floorPlanMaterialName(int material);
int floorPlanMaterialIndex(const QString &key);
em::floorplan::Plan floorPlanOf(const FloorPlanOpts &o);

class FloorPlanPanel : public QWidget {
    Q_OBJECT
public:
    explicit FloorPlanPanel(Project *project, QWidget *parent = nullptr);

    void refresh();                       // model → widgets
    // 図面か 3D モデルから壁を読む。読めたら表を置き換える。message に結果か理由
    bool importFile(const QString &path, QString *message);
    // 平面図に描くもの: 局と、調べている受信点までの経路 (強い順でなくてよい)
    void setPicture(const std::vector<em::propagation::AccessPoint> &aps,
                    const std::vector<em::floorplan::Path> &paths);
    void setMessage(const QString &text, bool error);

signals:
    void edited();                        // 計算に効く設定が変わった
    void exampleLoaded();                 // 例を入れた (局とアンテナの高さも変わった)

private:
    void fillWalls();
    void onCell(int row, int column);
    void store();
    void loadExample();

    Project        *m_p;
    bool            m_updating = false;
    QCheckBox      *m_use, *m_coherent, *m_merge;
    QWidget        *m_body;
    QComboBox      *m_unit, *m_material, *m_floor, *m_ceiling;
    QDoubleSpinBox *m_cut, *m_thickness, *m_height, *m_loss, *m_linkX, *m_linkY;
    QSpinBox       *m_order;
    QTableWidget   *m_walls;
    QLabel         *m_note, *m_imported;
    QWidget        *m_view;
};

} // namespace ofd
