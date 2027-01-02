// UltrasoundImagePanel.cpp
#include "UltrasoundImagePanel.h"
#include "SavedInputs.h"
#include "Worker.h"

#include "../I18n.h"
#include "../widgets/MiniPlot.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace ofd {

using namespace acoustics::ultrasound;

namespace {

const bool s_i18n = [] {
    I18n::reg("usi_hint",
              "点の散乱体を並べた被検体から、各素子の受信波形を作り、整相加算で画像にします。アレイ・媒質・"
              "ビームフォーミングは上の設定を使います。",
              "Builds the signal received by each element from a set of point scatterers and beamforms them "
              "into an image, using the array, medium and beamforming settings above.");
    I18n::reg("usi_mode", "画像の作り方", "Imaging method");
    I18n::reg("usi_m_lines", "走査線ごとに送信の焦点を作る", "Focused transmit for every scan line");
    I18n::reg("usi_m_plane", "平面波を重ねる (コンパウンディング)", "Plane-wave compounding");
    I18n::reg("usi_m_saft", "SAFT (1 素子ずつ送り、同じ素子で受ける)", "SAFT (each element sends and receives alone)");
    I18n::reg("usi_m_tfm", "TFM (1 素子ずつ送り、全素子で受ける)", "TFM (each element sends, all receive)");
    I18n::reg("usi_phantom", "被検体", "Object");
    I18n::reg("usi_p_points", "点の反射体の列 (分解能)", "Point targets (resolution)");
    I18n::reg("usi_p_cyst", "組織の中の嚢胞 (コントラスト)", "Cyst in tissue (contrast)");
    I18n::reg("usi_p_holes", "横穴の列 (点の反射体)", "Side-drilled holes (as point reflectors)");
    I18n::reg("usi_p_crack", "裏面から伸びる割れ", "Crack from the back wall");
    I18n::reg("usi_depth", "深さの範囲", "Depth range");
    I18n::reg("usi_half", "横の範囲 (中央から)", "Lateral range (from the centre)");
    I18n::reg("usi_angle", "走査の角度 (中央から)", "Scan angle (from the centre)");
    I18n::reg("usi_lines", "走査線の本数", "Scan lines");
    I18n::reg("usi_cyst", "嚢胞の直径", "Cyst diameter");
    I18n::reg("usi_wall", "裏面の深さ", "Back-wall depth");
    I18n::reg("usi_crack", "割れの長さ / 面の垂線からの傾き", "Crack length / tilt from the normal");
    I18n::reg("usi_range", "表示する範囲", "Displayed range");
    I18n::reg("usi_tgc", "吸収で弱まる分を深さに応じて戻す (TGC)", "Compensate absorption with depth (TGC)");
    I18n::reg("usi_run", "🖼 画像を合成", "🖼 Form image");
    I18n::reg("usi_stop", "中断", "Stop");
    I18n::reg("usi_save", "画像を保存…", "Save image…");
    I18n::reg("usi_png", "PNG 画像 (*.png)", "PNG image (*.png)");
    I18n::reg("usi_save_failed", "%1 に書けませんでした", "Could not write %1");
    I18n::reg("usi_idle", "「🖼 画像を合成」を押すと計算します。", "Press “🖼 Form image” to calculate.");
    I18n::reg("usi_running", "計算しています… %1 %", "Calculating… %1 %");
    I18n::reg("usi_stopped", "計算を止めました", "The calculation was stopped");
    I18n::reg("usi_bad",
              "⚠ 計算できません (深さは 0 より深く 1000 mm まで、横の範囲・割れ・嚢胞は正の値、走査の角度は "
              "±1〜60°、走査線は 2〜1024 本、表示は 10〜120 dB。横の範囲は 1 素子の幅から 512 素子の幅まで。コンベックスの走査ではステアリングを 0° に)",
              "⚠ Cannot be calculated (depths above 0 and up to 1000 mm; positive lateral range, crack and "
              "cyst; scan angle ±1–60°; 2–1024 scan lines; 10–120 dB display; lateral range of 1 to 512 element widths; zero steering for a convex scan)");
    I18n::reg("usi_failed", "⚠ メモリが足りないため計算できませんでした", "⚠ Not enough memory for the calculation");
    I18n::reg("usi_r_head", "散乱体 %1 個、最大を 0 dB として表示。", "%1 scatterers, shown with the maximum at 0 dB.");
    I18n::reg("usi_r_probe", "この走査には %1 素子のアレイが要ります (%2 素子ずつ使い、1 素子ずつ横に移します)。",
              "This scan needs an array of %1 elements (%2 are used at a time, shifted by one element per line).");
    I18n::reg("usi_r_point", "\n深さ %1 mm の点: −6 dB 幅は横 %2 mm、深さ %3 mm",
              "\nTarget at %1 mm: −6 dB widths %2 mm lateral, %3 mm axial");
    I18n::reg("usi_r_cyst",
              "\n嚢胞の中は周りより %1 dB 低く、コントラスト対雑音比 (CNR) は %2。周りの明るさの平均 / 標準偏差は "
              "%3 (多くの散乱体が重なったときの理論値は 1.91)。",
              "\nThe cyst is %1 dB below its surroundings, contrast-to-noise ratio (CNR) %2. Mean over standard "
              "deviation of the surroundings: %3 (1.91 in theory for many overlapping scatterers).");
    I18n::reg("usi_r_thin",
              "\n⚠ 計算量を抑えるため散乱体を減らしました (−6 dB の範囲 1 つに約 %1 個)。10 個より少ないと、"
              "周りの粒状の模様が実際と変わります。",
              "\n⚠ The scatterers were thinned to limit the calculation (about %1 per −6 dB cell). Below 10 the "
              "speckle differs from the real one.");
    I18n::reg("usi_r_crack",
              "\n割れの先端の像: 横 %1 mm、深さ %2 mm。裏面からの高さは %3 mm (置いた割れは %4 mm)。",
              "\nCrack tip in the image: %1 mm across, %2 mm deep, i.e. %3 mm above the back wall (the crack "
              "is %4 mm high).");
    I18n::reg("usi_r_no_tip", "\n割れの先端は、割れの面や裏面の像と分かれて見えません。",
              "\nThe crack tip cannot be separated from the crack face and the back wall.");
    I18n::reg("usi_r_note",
              "\n▸ 画像をクリックすると、その横位置の深さ方向の波形 (A スキャン) を下に描きます。アレイの高さ方向、"
              "散乱体どうしの多重反射と影、音速のむら、雑音は含みません。",
              "\n▸ Click the image to draw the echo along depth (A-scan) at that position. The elevation "
              "direction, multiple scattering, shadowing, sound-speed variations and noise are not included.");
    I18n::reg("usi_r_note_ndt",
              " 裏面と割れは細かく並べた点で、割れの根元と裏面の間の 2 回反射 (コーナーエコー) と横波への変換は"
              "含みません。",
              " The back wall and the crack are rows of points; the double reflection between the crack root and "
              "the back wall (corner echo) and mode conversion are not included.");
    I18n::reg("usi_x", "横位置 [mm]", "Lateral position [mm]");
    I18n::reg("usi_z", "深さ [mm]", "Depth [mm]");
    I18n::reg("usi_y", "エコー [dB]", "Echo [dB]");
    I18n::reg("usi_a", "A スキャン (横位置 %1 mm)", "A-scan (at %1 mm)");
    return true;
}();

QString num(double v, int digits)
{
    const double unit = std::pow(10.0, -digits);
    return QString::number(std::fabs(v) < 0.5 * unit ? 0.0 : v, 'f', digits);     // 「−0.0」を出さない
}

// 目盛りの間隔 (1, 2, 5 × 10^n)
double tick(double span, int count)
{
    const double raw = span / std::max(1, count), p = std::pow(10.0, std::floor(std::log10(raw))), m = raw / p;
    return p * (m <= 1.0 ? 1.0 : m <= 2.0 ? 2.0 : m <= 5.0 ? 5.0 : 10.0);
}

} // namespace

// ── 画像 ────────────────────────────────────────────────────────────────────

UltrasoundImageView::UltrasoundImageView(QWidget *parent) : QWidget(parent)
{
    setMinimumHeight(420);
    setCursor(Qt::CrossCursor);
}

void UltrasoundImageView::setImage(const UltrasoundImage &image, double range)
{
    m_image = QImage(image.cols, image.rows, QImage::Format_RGB32);
    for (int r = 0; r < image.rows; ++r) {
        auto *line = reinterpret_cast<QRgb *>(m_image.scanLine(r));
        for (int c = 0; c < image.cols; ++c) {
            const double v = image.value(c, r);
            if (v < 0.0) { line[c] = qRgb(38, 50, 68); continue; }      // 走査していない所
            const double db = v > 0.0 ? 20.0 * std::log10(v / image.peak) : -1e3;
            const int g = int(std::lround(255.0 * qBound(0.0, 1.0 + db / range, 1.0)));
            line[c] = qRgb(g, g, g);
        }
    }
    m_x0 = image.x0_m * 1e3;
    m_z0 = image.z0_m * 1e3;
    m_x1 = m_x0 + (image.cols - 1) * image.dx_m * 1e3;
    m_z1 = m_z0 + (image.rows - 1) * image.dz_m * 1e3;
    m_range = range;
    m_column = -1;
    update();
}

QRectF UltrasoundImageView::area() const
{
    const QRectF room(58, 8, width() - 58 - 74, height() - 8 - 44);
    const double k = std::min(room.width() / (m_x1 - m_x0), room.height() / (m_z1 - m_z0));
    return QRectF(room.left() + 0.5 * (room.width() - k * (m_x1 - m_x0)), room.top(), k * (m_x1 - m_x0),
                  k * (m_z1 - m_z0));
}

void UltrasoundImageView::paintEvent(QPaintEvent *)
{
    if (m_image.isNull()) return;
    QPainter p(this);
    const QRectF a = area();
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.drawImage(a, m_image);
    const QColor ink = palette().color(QPalette::WindowText);
    p.setPen(ink);
    p.drawRect(a);
    QFont f = p.font();
    f.setPixelSize(11);
    p.setFont(f);
    const double dx = tick(m_x1 - m_x0, std::max(4, int(a.width() / 60))), dz = tick(m_z1 - m_z0, std::max(2, int(a.height() / 40)));
    for (double x = std::ceil(m_x0 / dx) * dx; x <= m_x1 + 1e-9; x += dx) {
        const double at = a.left() + (x - m_x0) / (m_x1 - m_x0) * a.width();
        p.drawLine(QPointF(at, a.bottom()), QPointF(at, a.bottom() + 4));
        p.drawText(QRectF(at - 30, a.bottom() + 5, 60, 14), Qt::AlignCenter, QString::number(std::fabs(x) < 1e-9 ? 0.0 : x));
    }
    for (double z = std::ceil(m_z0 / dz) * dz; z <= m_z1 + 1e-9; z += dz) {
        const double at = a.top() + (z - m_z0) / (m_z1 - m_z0) * a.height();
        p.drawLine(QPointF(a.left() - 4, at), QPointF(a.left(), at));
        p.drawText(QRectF(a.left() - 44, at - 7, 38, 14), Qt::AlignRight | Qt::AlignVCenter, QString::number(std::fabs(z) < 1e-9 ? 0.0 : z));
    }
    p.drawText(QRectF(a.left() - 60, a.bottom() + 20, a.width() + 120, 16), Qt::AlignCenter, I18n::tr("usi_x"));
    p.save();
    p.translate(a.left() - 48, a.center().y());
    p.rotate(-90);
    p.drawText(QRectF(-80, -8, 160, 16), Qt::AlignCenter, I18n::tr("usi_z"));
    p.restore();
    // 明るさの目盛り
    const QRectF bar(a.right() + 14, a.top(), 14, a.height());
    QLinearGradient g(bar.bottomLeft(), bar.topLeft());
    g.setColorAt(0, Qt::black);
    g.setColorAt(1, Qt::white);
    p.fillRect(bar, g);
    p.drawRect(bar);
    p.drawText(QRectF(bar.right() + 3, bar.top() - 2, 44, 14), Qt::AlignLeft, QStringLiteral("0 dB"));
    p.drawText(QRectF(bar.right() + 3, bar.bottom() - 12, 44, 14), Qt::AlignLeft,
               QString::fromUtf8("−%1").arg(QString::number(m_range)));
    if (m_column >= 0 && m_image.width() > 1) {
        const double at = a.left() + double(m_column) / (m_image.width() - 1) * a.width();
        p.setPen(QPen(QColor("#FFB300"), 1, Qt::DashLine));
        p.drawLine(QPointF(at, a.top()), QPointF(at, a.bottom()));
    }
}

void UltrasoundImageView::mousePressEvent(QMouseEvent *event)
{
    const QRectF a = area();
    if (m_image.isNull() || !a.contains(event->position())) return;
    emit columnPicked(qBound(0, int(std::lround((event->position().x() - a.left()) / a.width() * (m_image.width() - 1))),
                             m_image.width() - 1));
}

// ── 計算 ────────────────────────────────────────────────────────────────────

struct UltrasoundImagePanel::Job {
    ImageInput in;
    int phantom = 0;               // 0 点の列、1 嚢胞、2 横穴の列、3 割れ
    double cyst = 0.0, wall = 0.0, crack = 0.0, tilt = 0.0, range = 60.0;      // [m], [rad], [dB]
    double density = 0.0, perCell = 0.0;
    std::vector<Scatterer> points, targets;       // targets = 幅を読む点
    double centre_m = 0.0;         // 深さの範囲の中央
    UltrasoundImage image;
    bool failed = false;
};

UltrasoundImagePanel::UltrasoundImagePanel(ArraySource source, QWidget *parent)
    : QWidget(parent), m_source(std::move(source))
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    auto *hint = new QLabel(I18n::tr("usi_hint"), this);
    hint->setWordWrap(true);
    v->addWidget(hint);
    m_form = new QFormLayout;
    v->addLayout(m_form);
    const auto row = [this](const char *label, std::initializer_list<QWidget *> widgets) {
        auto *w = new QWidget(this);
        auto *h = new QHBoxLayout(w);
        h->setContentsMargins(0, 0, 0, 0);
        for (QWidget *x : widgets) h->addWidget(x);
        h->addStretch(1);
        m_form->addRow(I18n::tr(label), w);
    };
    const auto edit = [this](const char *name, const char *value) {
        auto *e = new QLineEdit(QString::fromLatin1(value), this);
        e->setObjectName(QString::fromLatin1(name));
        e->setMaximumWidth(64);
        connect(e, &QLineEdit::textChanged, this, &UltrasoundImagePanel::clear);
        return e;
    };
    const auto text = [this](const QString &s) { return new QLabel(s, this); };
    m_mode = new QComboBox(this);
    m_mode->setObjectName("usi_mode");
    for (const char *k : { "usi_m_lines", "usi_m_plane", "usi_m_saft", "usi_m_tfm" }) m_mode->addItem(I18n::tr(k));
    m_phantom = new QComboBox(this);
    m_phantom->setObjectName("usi_phantom");
    row("usi_mode", { m_mode });
    row("usi_phantom", { m_phantom });
    m_from = edit("usi_from", "10");
    m_to = edit("usi_to", "60");
    row("usi_depth", { m_from, text(QString::fromUtf8("〜")), m_to, text("mm") });
    m_half = edit("usi_half", "12");
    row("usi_half", { text(QString::fromUtf8("±")), m_half, text("mm") });
    m_angle = edit("usi_angle", "40");
    row("usi_angle", { text(QString::fromUtf8("±")), m_angle, text(QString::fromUtf8("°")) });
    m_lines = edit("usi_lines", "128");
    row("usi_lines", { m_lines });
    m_cyst = edit("usi_cyst", "8");
    row("usi_cyst", { m_cyst, text("mm") });
    m_wall = edit("usi_wall", "40");
    row("usi_wall", { m_wall, text("mm") });
    m_crack = edit("usi_crack", "10");
    m_tilt = edit("usi_tilt", "0");
    row("usi_crack", { m_crack, text("mm   /"), m_tilt, text(QString::fromUtf8("°")) });
    m_range = edit("usi_range", "60");
    m_tgc = new QCheckBox(I18n::tr("usi_tgc"), this);
    m_tgc->setChecked(true);
    connect(m_tgc, &QCheckBox::toggled, this, &UltrasoundImagePanel::clear);
    row("usi_range", { m_range, text("dB"), m_tgc });

    auto *h = new QHBoxLayout;
    m_run = new QPushButton(I18n::tr("usi_run"), this);
    m_run->setObjectName("usi_run");
    m_save = new QPushButton(I18n::tr("usi_save"), this);
    h->addWidget(m_run);
    h->addWidget(m_save);
    h->addStretch(1);
    v->addLayout(h);
    m_status = new QLabel(this);
    m_status->setObjectName("usi_status");
    m_status->setWordWrap(true);
    m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    v->addWidget(m_status);
    m_view = new UltrasoundImageView(this);
    m_line = new MiniPlot(this);
    m_line->setMinimumHeight(180);
    v->addWidget(m_view);
    v->addWidget(m_line);

    m_poll = new QTimer(this);
    m_poll->setInterval(200);
    connect(m_poll, &QTimer::timeout, this, [this] {
        if (m_control) m_status->setText(I18n::tr("usi_running")
            .arg(100 * m_control->done.load() / std::max(1, m_control->total.load())));
    });
    connect(m_run, &QPushButton::clicked, this, [this] {
        if (!m_control) { start(); return; }
        clear();
        m_status->setText(I18n::tr("usi_stopped"));
    });
    connect(m_save, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getSaveFileName(this, I18n::tr("usi_save"), "ultrasound.png", I18n::tr("usi_png"));
        if (!path.isEmpty() && !m_view->grab().save(path)) m_status->setText(I18n::tr("usi_save_failed").arg(path));
    });
    connect(m_view, &UltrasoundImageView::columnPicked, this, &UltrasoundImagePanel::drawColumn);
    for (QComboBox *c : { m_mode, m_phantom })
        connect(c, &QComboBox::currentIndexChanged, this, &UltrasoundImagePanel::syncInputs);
    m_testing = true;
    setUse(false, false);
}

UltrasoundImagePanel::~UltrasoundImagePanel()
{
    if (m_control) m_control->cancel = true;
}

void UltrasoundImagePanel::addInputs(SavedInputs &s)
{
    s.add("image.mode", m_mode, { "lines", "plane_waves", "saft", "tfm" });
    // 散乱体の並びは、医療と探傷で入れ替わる
    const auto codes = [this] { return m_testing ? QStringList{ "holes", "crack" } : QStringList{ "points", "cyst" }; };
    s.add("image.phantom", [this, codes] { return QJsonValue(codes().value(m_phantom->currentIndex())); },
          [this, codes](const QJsonValue &v) {
              const int i = int(codes().indexOf(v.toString()));
              if (i < 0) return false;
              m_phantom->setCurrentIndex(i);
              return true;
          });
    connect(m_phantom, &QComboBox::currentIndexChanged, this, [&s] { s.edited("image.phantom"); });
    s.add("image.from_mm", m_from);
    s.add("image.to_mm", m_to);
    s.add("image.half_width_mm", m_half);
    s.add("image.sector_deg", m_angle);
    s.add("image.lines", m_lines);
    s.add("image.cyst_mm", m_cyst);
    s.add("image.wall_mm", m_wall);
    s.add("image.crack_mm", m_crack);
    s.add("image.crack_tilt_deg", m_tilt);
    s.add("image.range_dB", m_range);
    s.add("image.tgc", m_tgc);
}

void UltrasoundImagePanel::setUse(bool testing, bool sector)
{
    m_sector = sector;
    if (testing != m_testing) {
        m_testing = testing;
        const QSignalBlocker a(m_phantom), b(m_mode);
        m_phantom->clear();
        for (const char *k : { testing ? "usi_p_holes" : "usi_p_points", testing ? "usi_p_crack" : "usi_p_cyst" })
            m_phantom->addItem(I18n::tr(k));
        m_mode->setCurrentIndex(testing ? 3 : 0);
    }
    syncInputs();
}

void UltrasoundImagePanel::syncInputs()
{
    const bool lines = m_mode->currentIndex() == 0, second = m_phantom->currentIndex() == 1;
    const auto show = [this](QLineEdit *e, bool on) { m_form->setRowVisible(e->parentWidget(), on); };
    show(m_half, !(lines && m_sector));
    show(m_angle, lines && m_sector);
    show(m_lines, lines && m_sector);
    show(m_cyst, !m_testing && second);
    show(m_wall, m_testing && second);
    show(m_crack, m_testing && second);
    clear();
}

void UltrasoundImagePanel::clear()
{
    if (m_control) m_control->cancel = true;
    m_control.reset();
    m_poll->stop();
    m_image = UltrasoundImage();
    m_run->setText(I18n::tr("usi_run"));
    m_save->setEnabled(false);
    m_status->setText(QStringLiteral("▸ ") + I18n::tr("usi_idle"));
    m_view->hide();
    m_line->hide();
}

void UltrasoundImagePanel::start()
{
    clear();
    auto job = std::make_shared<Job>();
    ImageInput &in = job->in;
    const QString error = m_source(&in.array);
    if (!error.isEmpty()) { m_status->setText(error); return; }
    bool ok = true;
    const auto val = [&ok](QLineEdit *e, double scale, double lo, double hi) {
        bool one = false;
        const double v = e->text().trimmed().toDouble(&one);
        if (!one || !(v >= lo && v <= hi)) ok = false;
        return v * scale;
    };
    in.mode = ImageMode(m_mode->currentIndex());
    in.sector = in.mode == ImageLines && m_sector;
    in.depth0_m = val(m_from, 1e-3, 0.1, 1000);
    in.depth1_m = val(m_to, 1e-3, 0.1, 1000);
    if (in.sector) in.halfSector_deg = val(m_angle, 1.0, 1, 60);
    else in.halfWidth_m = val(m_half, 1e-3, 0.1, 1000);
    if (in.sector) in.lines = int(val(m_lines, 1.0, 2, 1024));
    if (in.mode == ImagePlaneWave) in.angles = std::max(1, in.array.planeWaves);
    in.tgc = m_tgc->isChecked();
    job->range = val(m_range, 1.0, 10, 120);
    job->phantom = m_phantom->currentIndex() + (m_testing ? 2 : 0);
    if (job->phantom == 1) job->cyst = val(m_cyst, 1e-3, 0.01, 1000);
    if (job->phantom == 3) {
        job->wall = val(m_wall, 1e-3, 0.1, 1000);
        job->crack = val(m_crack, 1e-3, 0.01, 1000);
        job->tilt = val(m_tilt, 3.14159265358979 / 180.0, -80, 80);
    }
    const double depth = in.depth1_m - in.depth0_m;
    if (!ok || !(depth > 0.0)) { m_status->setText(I18n::tr("usi_bad")); return; }

    // 画像の点: 横 320、縦は比を保つ (パルスの包絡線より細かく)
    const double R = in.array.radius_m;
    const double wide = in.sector ? 2.0 * in.depth1_m * std::sin(in.halfSector_deg * 3.14159265358979 / 180.0)
                      : in.mode == ImageLines && R > 0.0 ? 2.0 * in.halfWidth_m * (R + in.depth1_m) / R
                                                         : 2.0 * in.halfWidth_m;
    const double cell = in.array.medium.c / (in.array.bandwidth * in.array.frequency_Hz) / 5.0;
    in.cols = 320;
    in.rows = int(qBound(200.0, std::max(in.cols * depth / wide, depth / cell), 900.0));

    // ── 被検体 ──
    const double mid = 0.5 * (in.depth0_m + in.depth1_m), half = 0.5 * wide;
    const auto put = [&](double x, double z) {
        job->points.push_back({ x, z, 1.0 });
        job->targets.push_back(job->points.back());
    };
    job->centre_m = mid;
    // 走査する範囲 (扇形なら、その深さで届く幅) の中に収める
    const auto reach = [&](double z) {
        return in.sector ? z * std::tan(in.halfSector_deg * 3.14159265358979 / 180.0)
             : in.mode == ImageLines && R > 0.0 ? in.halfWidth_m * (R + z) / R : in.halfWidth_m;
    };
    if (job->phantom == 0) {
        for (int i = 0; i < 5; ++i) put(0.0, in.depth0_m + depth * (i + 0.5) / 5.0);
        // 横の列は、幅を測る点と深さをずらす (同じ深さに置くと、範囲が狭いとき隣の点が重なって幅が太く出る)
        const double beside = mid + 0.1 * depth;
        for (double u : { -0.7, -0.35, 0.35, 0.7 }) job->points.push_back({ u * reach(beside), beside, 1.0 });
    } else if (job->phantom == 2) {
        for (int i = 0; i < 7; ++i) {
            const double z = in.depth0_m + depth * (i + 0.5) / 7.0;
            put((i - 3) / 3.0 * 0.6 * reach(z), z);
        }
    } else if (job->phantom == 3) {
        const double step = in.array.medium.c / in.array.frequency_Hz / 6.0, w = 1.5 * half;
        job->points = lineReflector(-w, job->wall, w, job->wall, step, 1.0);
        const double tipX = job->crack * std::sin(job->tilt), tipZ = job->wall - job->crack * std::cos(job->tilt);
        for (const Scatterer &p : lineReflector(0.0, job->wall, tipX, tipZ, step, 1.0)) job->points.push_back(p);
        job->targets.push_back({ tipX, tipZ, 1.0 });
        if (!(tipZ > 0.0) || w / step > 1e5) { m_status->setText(I18n::tr("usi_bad")); return; }
    }

    const auto control = std::make_shared<ImageControl>();
    m_control = control;
    m_run->setText(I18n::tr("usi_stop"));
    m_status->setText(I18n::tr("usi_running").arg(0));
    m_poll->start();
    QThread *th = createWorker([job, control, half] {
        try {
            ImageInput &in = job->in;
            if (job->phantom == 1) {
                // −6 dB の範囲 1 つに 10 個。多すぎるときは減らして、そのことを書く
                ArrayBeamInput a = in.array;
                a.steer_deg = 0.0;
                a.planeWaves = 0;
                a.focus_m = job->centre_m;
                const ArrayBeam beam(a);
                const double cell = std::max(beam.lateralWidth(job->centre_m) * beam.axialWidth(job->centre_m), 1e-12);
                SpeckleInput s;
                const double margin = 0.1 * (in.depth1_m - in.depth0_m);
                s.x0_m = -1.05 * half;
                s.x1_m = 1.05 * half;
                s.z0_m = std::max(1e-4, in.depth0_m - 0.3 * margin);
                s.z1_m = in.depth1_m + 0.3 * margin;
                const double area = (s.x1_m - s.x0_m) * (s.z1_m - s.z0_m), limit = 100000.0;
                s.perArea_m2 = std::min(10.0 / cell, limit / area);
                s.cysts.push_back({ 0.0, job->centre_m, 0.5 * job->cyst, 0.0 });
                job->perCell = s.perArea_m2 * cell;
                job->points = speckle(s);
            }
            job->image = formImage(in, job->points, control.get());
        } catch (...) { job->failed = true; }          // メモリ不足など
    });
    connect(th, &QThread::finished, th, &QObject::deleteLater);
    connect(th, &QThread::finished, this, [this, job, control] {
        if (m_control != control) return;
        m_control.reset();
        m_poll->stop();
        m_run->setText(I18n::tr("usi_run"));
        if (!job->image.ok || !(job->image.peak > 0.0)) {
            m_status->setText(I18n::tr(job->failed ? "usi_failed" : "usi_bad"));
            return;
        }
        showResult(*job);
    });
    th->start();
}

QString UltrasoundImagePanel::report(const Job &job) const
{
    const ImageInput &in = job.in;
    const UltrasoundImage &im = job.image;
    QString t = I18n::tr("usi_r_head").arg(job.points.size());
    if (in.mode == ImageLines && !in.sector)
        t += QLatin1Char(' ') + I18n::tr("usi_r_probe")
            .arg(im.elements).arg(in.array.elements);
    const auto size = [](double v) { return v > 0.0 ? num(v * 1e3, 2) : QString::fromUtf8("—"); };
    if (job.phantom == 0 || job.phantom == 2) {
        for (const Scatterer &p : job.targets) {
            const PointSpread q = measurePoint(im, p.x_m, p.z_m, 0.05 * (in.depth1_m - in.depth0_m));
            if (q.ok) t += I18n::tr("usi_r_point").arg(num(p.z_m * 1e3, 1), size(q.lateral_m), size(q.axial_m));
        }
    } else if (job.phantom == 1) {
        const double r = 0.5 * job.cyst;
        const RegionStats a = regionStats(im, 0.0, job.centre_m, 0.0, 0.6 * r),
                          b = regionStats(im, 0.0, job.centre_m, 1.25 * r, 2.5 * r, 0.6 * r);
        if (a.count > 0 && b.count > 0 && a.power > 0.0 && b.deviation > 0.0)
            t += I18n::tr("usi_r_cyst").arg(num(10.0 * std::log10(b.power / a.power), 1),
                num(std::fabs(b.mean - a.mean) / std::hypot(a.deviation, b.deviation), 2), num(b.mean / b.deviation, 2));
        if (job.perCell < 9.99) t += I18n::tr("usi_r_thin").arg(num(job.perCell, 1));
    } else {
        // 先端: 置いた先端の近くの最大が、まわりから 6 dB 落ちる独立した点なら読む
        const Scatterer &p = job.targets.front();
        const PointSpread q = measurePoint(im, p.x_m, p.z_m, 0.25 * job.crack);
        if (q.ok && q.axial_m > 0.0 && q.axial_m < 0.5 * job.crack && q.amp > im.peak * std::pow(10.0, -job.range / 20.0))
            t += I18n::tr("usi_r_crack").arg(num(q.x_m * 1e3, 1), num(q.z_m * 1e3, 1), num((job.wall - q.z_m) * 1e3, 1),
                                            num((job.wall - p.z_m) * 1e3, 1));
        else t += I18n::tr("usi_r_no_tip");
    }
    t += I18n::tr("usi_r_note");
    if (job.phantom == 3) t += I18n::tr("usi_r_note_ndt");
    return t;
}

void UltrasoundImagePanel::showResult(const Job &job)
{
    m_image = job.image;
    m_floor = job.range + 10.0;
    m_status->setText(report(job));
    m_view->setImage(m_image, job.range);
    m_view->show();
    m_save->setEnabled(true);
    drawColumn(int(std::lround(-m_image.x0_m / m_image.dx_m)));
}

void UltrasoundImagePanel::drawColumn(int column)
{
    if (!m_image.ok || column < 0 || column >= m_image.cols) return;
    MiniSeries s;
    for (int r = 0; r < m_image.rows; ++r) {
        const double v = m_image.value(column, r);
        if (v >= 0.0)
            s.pts.append({ (m_image.z0_m + r * m_image.dz_m) * 1e3,
                           std::max(-m_floor, 20.0 * std::log10(std::max(v, 1e-30) / m_image.peak)) });
    }
    s.label = I18n::tr("usi_a").arg(num((m_image.x0_m + column * m_image.dx_m) * 1e3, 1));
    m_line->setSeries({ s });
    m_line->setLabels(I18n::tr("usi_z"), I18n::tr("usi_y"));
    m_line->show();
    m_view->setColumn(column);
}

} // namespace ofd
