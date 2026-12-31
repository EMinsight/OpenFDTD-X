// MaterialAssign.h — 室の面 (AcousticOpts::absorption の行) に材質を割り当てる表。
// 材質を選ぶと、6 帯域の吸音率をその行へ書く。名前と面積は変えない。散乱係数も面ごとに選べる。
#pragma once
#include "../io/AbsorptionCsv.h"

#include <QWidget>
#include <vector>

class QLabel;
class QTableWidget;

namespace ofd {

class Project;
struct AbsorptionRow;

class MaterialAssign : public QWidget {
    Q_OBJECT
public:
    explicit MaterialAssign(Project *project, QWidget *parent = nullptr);

    void setMaterials(const std::vector<AbsorptionMaterial> &m);   // 選べる材質を入れ替える
    void refresh();                                                // model → widgets

signals:
    void assigned();   // モデルを書き換えた (Project::touch は受け手が呼ぶ)
    void scatteringChanged();   // 散乱係数だけを書き換えた (同上)

private:
    bool eventFilter(QObject *o, QEvent *e) override;   // 表をスクロールしただけで材質が変わらないように
    void assign(int row, int material);
    void addScattering(int tableRow, int row);          // 表の 1 行の、散乱係数の 2 つの欄
    void chooseScattering(int row, int choice);

    Project      *m_p;
    std::vector<AbsorptionMaterial> m_materials;
    QTableWidget *m_table;
    QLabel       *m_note;
};

} // namespace ofd
