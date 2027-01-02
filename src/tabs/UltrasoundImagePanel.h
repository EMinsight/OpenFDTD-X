// UltrasoundImagePanel.h — 超音波タブの「画像の合成」。点散乱体を並べた被検体を、
// アレイで走査した画像 (B モード / セクタ走査 / 平面波 / SAFT / TFM) にする。
// 計算は acoustics/core/UltrasoundImage、アレイの設定は親のタブが渡す。
#pragma once
#include <QImage>
#include <QWidget>

#include "../acoustics/core/UltrasoundImage.h"

#include <functional>
#include <memory>

class QCheckBox;
class QComboBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QTimer;

namespace ofd {

class MiniPlot;
class SavedInputs;

// 縦横の比を保った白黒の画像と、mm の目盛り。クリックした横位置を返す
class UltrasoundImageView : public QWidget {
    Q_OBJECT
public:
    explicit UltrasoundImageView(QWidget *parent = nullptr);
    // 最大を 0 dB として、−range dB までを白黒で描く
    void setImage(const acoustics::ultrasound::UltrasoundImage &image, double range_dB);
    void setColumn(int column) { m_column = column; update(); }
    QImage image() const { return m_image; }

signals:
    void columnPicked(int column);

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *event) override;

private:
    QRectF area() const;           // 画像を描く範囲
    QImage m_image;
    double m_x0 = 0.0, m_x1 = 1.0, m_z0 = 0.0, m_z1 = 1.0, m_range = 60.0;   // [mm], [dB]
    int    m_column = -1;
};

class UltrasoundImagePanel : public QWidget {
    Q_OBJECT
public:
    // アレイの設定を入れて返す。使えなければ空でない文を返す
    using ArraySource = std::function<QString(acoustics::ultrasound::ArrayBeamInput *)>;
    explicit UltrasoundImagePanel(ArraySource source, QWidget *parent = nullptr);
    ~UltrasoundImagePanel() override;

    // sector = 向きを変えて走査する (フェーズドアレイ、斜角の PAUT)
    void setUse(bool testing, bool sector);
    void clear();                  // 設定が変わった: 計算を止めて、結果を消す
    void addInputs(SavedInputs &s);

private:
    struct Job;
    void start();
    void showResult(const Job &job);
    void drawColumn(int column);
    void syncInputs();
    QString report(const Job &job) const;

    ArraySource m_source;
    bool m_testing = false, m_sector = false;
    QFormLayout *m_form;
    QComboBox *m_mode, *m_phantom;
    QLineEdit *m_from, *m_to, *m_half, *m_angle, *m_lines, *m_cyst, *m_wall, *m_crack, *m_tilt, *m_range;
    QCheckBox *m_tgc;
    QPushButton *m_run, *m_save;
    QLabel *m_status;
    UltrasoundImageView *m_view;
    MiniPlot *m_line;
    QTimer *m_poll;
    std::shared_ptr<acoustics::ultrasound::ImageControl> m_control;    // 計算中だけある
    acoustics::ultrasound::UltrasoundImage m_image;
    double m_floor = 70.0;         // A スキャンに描く下限 [−dB]
};

} // namespace ofd
