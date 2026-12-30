// FieldHeatmap.h — 2D 断面の界分布ヒートマップ (app.jsx FieldHeatmap 相当)。
//
// 近傍界の面上分布を jet カラーマップで表示する。カーネルの近傍界出力を
// まだ読み込んでいない状態ではモックと同じ解析パターン
//   v = |sin(4r) · exp(-0.4r)|
// をプレースホルダとして描く (モックの見た目をそのまま再現)。
// 右側にカラーバー (0.0〜1.0, |E| V/m) を添える。
#pragma once
#include <QLineF>
#include <QVector>
#include <QWidget>

namespace ofd {

class FieldHeatmap : public QWidget {
    Q_OBJECT
public:
    explicit FieldHeatmap(QWidget *parent = nullptr);

    // 実データ (row-major, rows×cols, 0..1 正規化済み) を与えると
    // 解析パターンを置換しデモ表示バナーを消す
    void setData(const QVector<double> &cells, int cols, int rows);
    // 実データを捨ててプレースホルダ表示へ戻す (プロジェクト切替時)
    void clearData();
    void setTitle(const QString &t) { m_title = t; update(); }
    // カラーバーの凡例を差し替える (既定は |E| / V/m / 上端 "1.0")。
    // 正規化して渡したデータの実スケールを添えたいときに使う
    void setLegend(const QString &quantity, const QString &unit,
                   const QString &topLabel,
                   const QString &bottomLabel = QStringLiteral("0.0"))
    {
        m_quantity = quantity; m_unit = unit; m_topLabel = topLabel;
        m_bottomLabel = bottomLabel; update();
    }
    // 図に重ねる印と折れ線。座標は図の左上 (0, 0) 〜 右下 (1, 1)。範囲の外の
    // ものは描かない。clearData() で消える
    struct Mark {
        QPointF pos;
        QString label;
        bool    ap = true;      // true = 三角 (送信局) / false = 丸 (受信点)
    };
    void setOverlay(const QVector<Mark> &marks, const QVector<QPointF> &path = {})
    { m_marks = marks; m_path = path; update(); }
    // 図に重ねる線分 (間取りの壁など)。座標は setOverlay と同じ
    void setLines(const QVector<QLineF> &lines) { m_lines = lines; update(); }
    // 図を正方形に描く (縦横とも同じ長さの範囲を描く図で、距離が歪まないように)
    void setSquare(bool on) { m_square = on; update(); }
    bool hasRealData() const { return !m_demo; }

    static QColor jet(double t);      // 0..1 → jet 色

protected:
    void paintEvent(QPaintEvent *) override;

private:
    void fillDemoPattern();

    QVector<double> m_cells;
    int      m_cols = 50, m_rows = 50;
    QString  m_title;
    QString  m_quantity = QStringLiteral("|E|");
    QString  m_unit = QStringLiteral("V/m");
    QString  m_topLabel = QStringLiteral("1.0");
    QString  m_bottomLabel = QStringLiteral("0.0");
    QVector<Mark>    m_marks;
    QVector<QPointF> m_path;
    QVector<QLineF>  m_lines;
    bool     m_square = false;
    bool     m_demo = true;   // まだ setData されていない = プレースホルダ表示中
};

} // namespace ofd
