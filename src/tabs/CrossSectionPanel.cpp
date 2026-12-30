// CrossSectionPanel.cpp
#include "CrossSectionPanel.h"
#include "../core/Project.h"
#include "../io/Touchstone.h"
#include "../widgets/MiniPlot.h"
#include "../I18n.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QGridLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>

#include <algorithm>
#include <cmath>

using namespace ofd;

namespace {
const bool s_reg = [] {
    I18n::reg("xs_title", "任意の断面 (厚い導体・違う幅・多数の線)",
              "Arbitrary cross-section (thick, unequal or many conductors)");
    I18n::reg("xs_show", "断面を数値で解く", "Solve the cross-section numerically");
    I18n::reg("xs_hint",
              "▸ 線路長・周波数・基準インピーダンス・導電率は、上の欄の値を使います。",
              "▸ Length, frequency, reference impedance and conductivity are taken from the fields "
              "above.");
    I18n::reg("xs_preset", "ひな形", "Template");
    I18n::reg("xs_p_dm", "差動マイクロストリップ", "Differential microstrip");
    I18n::reg("xs_p_mask", "差動マイクロストリップ + レジスト", "Differential microstrip + solder mask");
    I18n::reg("xs_p_ds", "差動ストリップライン", "Differential stripline");
    I18n::reg("xs_p_dc", "差動コプレーナ (両側に地導体)", "Differential coplanar (ground on both sides)");
    I18n::reg("xs_p_three", "幅の違う 3 本", "Three unequal lines");
    I18n::reg("xs_p_cpw", "コプレーナ (下の地板なし)", "Coplanar waveguide (no plane below)");
    I18n::reg("xs_p_wire", "地板の上の丸線 2 本", "Two round wires over a plane");
    I18n::reg("xs_apply", "この形に置き換える", "Replace with this shape");
    I18n::reg("xs_bottom", "下の地板", "Plane below");
    I18n::reg("xs_top", "上の地板 (層の最上面)", "Plane above (top of the stack)");
    I18n::reg("xs_layers", "誘電体の層 (下から順。最上部の上は空気)",
              "Dielectric layers (bottom to top, air above)");
    I18n::reg("xs_conductors", "導体 (線の番号 0 = 地導体。同じ番号はつながった 1 本)",
              "Conductors (line 0 = ground; equal numbers are connected)");
    I18n::reg("xs_add", "追加", "Add");
    I18n::reg("xs_del", "選んだ行を削除", "Delete selected row");
    I18n::reg("xs_h", "厚さ [mm]", "Thickness [mm]");
    I18n::reg("xs_shape", "形", "Shape");
    I18n::reg("xs_box", "四角・台形", "Trapezoid");
    I18n::reg("xs_round", "丸", "Round");
    I18n::reg("xs_x", "中心 x [mm]", "Center x [mm]");
    I18n::reg("xs_y", "下端の高さ [mm]", "Bottom height [mm]");
    I18n::reg("xs_w", "幅 / 直径 [mm]", "Width / diameter [mm]");
    I18n::reg("xs_wt", "上底の幅 [mm]", "Top width [mm]");
    I18n::reg("xs_wt_tip", "0 なら下底と同じ幅 (長方形)", "0 = same as the bottom (rectangle)");
    I18n::reg("xs_net", "線の番号", "Line");
    I18n::reg("xs_item", "項目", "Quantity");
    I18n::reg("xs_value", "値", "Value");
    I18n::reg("xs_z", "線 %1 の特性インピーダンス (ほかの線に電流なし)",
              "Line %1 characteristic impedance (no current in the others)");
    I18n::reg("xs_z1", "特性インピーダンス", "Characteristic impedance");
    I18n::reg("xs_zd", "線 %1–%2 の差動 / 同相インピーダンス",
              "Lines %1–%2 differential / common-mode impedance");
    I18n::reg("xs_mode", "モード %1 (電圧比 %2)", "Mode %1 (voltages %2)");
    I18n::reg("xs_mode_v", "ε_eff %1、%2 ps/m、%3 dB/m", "eps_eff %1, %2 ps/m, %3 dB/m");
    I18n::reg("xs_skew", "いちばん遅いモードと速いモードの到着の差", "Arrival gap, slowest to fastest mode");
    I18n::reg("xs_through", "線 %1 の反射 / 透過", "Line %1 reflection / through");
    I18n::reg("xs_xt", "線 %1 → 線 %2 の NEXT / FEXT", "Line %1 → line %2 NEXT / FEXT");
    I18n::reg("xs_matrix", "行列", "Matrix");
    I18n::reg("xs_drive", "信号を入れる線", "Driven line");
    I18n::reg("xs_watch", "漏れを見る線", "Victim line");
    I18n::reg("xs_f", "周波数 [GHz]", "Frequency [GHz]");
    I18n::reg("xs_s", "S [dB]", "S [dB]");
    I18n::reg("xs_s_through", "透過", "Through");
    I18n::reg("xs_s_reflect", "反射", "Reflection");
    I18n::reg("xs_save", "多ポートの S を書き出す (Touchstone)", "Export the multiport S (Touchstone)");
    I18n::reg("xs_filter", "Touchstone (*.s%1p);;すべてのファイル (*)",
              "Touchstone (*.s%1p);;All files (*)");
    I18n::reg("xs_e_layer", "▸ 層の厚さは正、ε_r は 1 以上、tanδ は 0 以上 1 未満にしてください。上の地板には"
              "層が 1 つ以上要ります。",
              "▸ Layers need a positive thickness, eps_r of at least 1 and tan δ from 0 to below 1. "
              "A plane above needs at least one layer.");
    I18n::reg("xs_e_cond", "▸ 導体の幅は正、厚さと高さは 0 以上、線の番号は 0〜16 にしてください。",
              "▸ Conductors need a positive width, a thickness and height of at least 0 and a line "
              "number from 0 to 16.");
    I18n::reg("xs_e_overlap", "▸ 導体どうし、または導体と地板が触れているか重なっています。",
              "▸ Conductors touch or overlap each other or a plane.");
    I18n::reg("xs_e_signal", "▸ 信号の線の番号は、1 から続けて付けてください。",
              "▸ Number the signal lines consecutively from 1.");
    I18n::reg("xs_e_ref", "▸ 基準がありません。地板を入れるか、線の番号 0 の導体を置いてください。",
              "▸ There is no reference. Add a plane or a conductor with line number 0.");
    I18n::reg("xs_e_large", "▸ 導体が多すぎるか、間隔が細かすぎて解けません (分割 %1 個、上限 3000)。",
              "▸ Too many conductors or gaps too fine to solve (%1 segments, limit 3000).");
    I18n::reg("xs_w_freq", "▸ %1 GHz を超えると断面が波長に比べて小さくないため、ここでは扱わない分散や"
              "放射の影響が出ます。",
              "▸ Above %1 GHz the cross-section is no longer small against the wavelength; dispersion "
              "and radiation, which are not modeled here, start to matter.");
    I18n::reg("xs_w_zero", "▸ 厚さ 0 の導体があるため、導体損は入っていません。",
              "▸ Conductor loss is left out because a conductor has zero thickness.");
    I18n::reg("xs_w_thin", "▸ 導体が表皮の厚さ (%1 µm) の 3 倍より薄いため、導体損は目安です。",
              "▸ Conductor loss is approximate: a conductor is thinner than three skin depths "
              "(%1 µm each).");
    I18n::reg("xs_note",
              "▸ 準 TEM の数値解です。導体表面の粗さ、分散、放射、線の曲がりは含みません。"
              "S はすべての端を基準インピーダンスで終端した値で、ポートは 1〜N が手前、"
              "N+1〜2N が奥です。",
              "▸ Quasi-TEM numerical solution without surface roughness, dispersion, radiation or "
              "bends. S assumes every end is terminated in the reference impedance; ports 1 to N are "
              "the near ends, N+1 to 2N the far ends.");
    I18n::reg("xs_ok", "書き出しました: %1\n%2 点 (%3 〜 %4 GHz)", "Written: %1\n%2 points (%3 to %4 GHz)");
    I18n::reg("xs_ng", "書き出せませんでした: %1", "Could not write: %1");
    return true;
}();

const char *const kPresets[] = { "xs_p_dm", "xs_p_mask", "xs_p_ds", "xs_p_dc", "xs_p_three", "xs_p_cpw", "xs_p_wire" };

CrossSectionOpts preset(int k)
{
    CrossSectionOpts s;                 // 差動マイクロストリップ
    s.show = true;
    const auto bar = [](double x, double y, double w, double t, int net) {
        return CrossSectionOpts::Conductor{ false, x, y, w, 0.0, t, net };
    };
    switch (k) {
    case 1: s.layers.push_back({ 0.05, 3.5, 0.025 }); break;
    case 2:
        s.topPlane = true;
        s.layers = { { 0.435, 4.3, 0.02 } };
        s.conductors = { bar(-0.175, 0.2, 0.15, 0.035, 1), bar(0.175, 0.2, 0.15, 0.035, 2) };
        break;
    case 3:
        s.conductors = { bar(-0.175, 0.2, 0.2, 0.035, 1), bar(0.175, 0.2, 0.2, 0.035, 2),
                         bar(-0.925, 0.2, 1.0, 0.035, 0), bar(0.925, 0.2, 1.0, 0.035, 0) };
        break;
    case 4:
        s.conductors = { bar(-0.45, 0.2, 0.3, 0.035, 1), bar(0.0, 0.2, 0.2, 0.035, 2),
                         bar(0.5, 0.2, 0.4, 0.035, 3) };
        break;
    case 5:
        s.bottomPlane = false;
        s.layers = { { 0.5, 9.8, 0.0002 } };
        s.conductors = { bar(0.0, 0.5, 0.3, 0.01, 1), bar(-0.95, 0.5, 1.2, 0.01, 0), bar(0.95, 0.5, 1.2, 0.01, 0) };
        break;
    case 6:
        s.layers.clear();
        s.conductors = { { true, -1.5, 2.0, 1.0, 0.0, 0.0, 1 }, { true, 1.5, 2.0, 1.0, 0.0, 0.0, 2 } };
        break;
    default: break;
    }
    return s;
}

em::XsInput inputOf(const TransmissionLineOpts &t)
{
    em::XsInput in;
    const CrossSectionOpts &s = t.section;
    for (const CrossSectionOpts::Layer &l : s.layers) {
        em::XsLayer a;
        a.thickness_m = l.h_mm * 1e-3;
        a.er = l.epsr;
        a.tanD = l.tanD;
        in.layers.push_back(a);
    }
    for (const CrossSectionOpts::Conductor &c : s.conductors) {
        em::XsConductor a;
        a.round = c.round;
        a.x_m = c.x_mm * 1e-3;
        a.y_m = c.y_mm * 1e-3;
        a.width_m = c.w_mm * 1e-3;
        a.topWidth_m = c.round ? 0.0 : c.top_mm * 1e-3;
        a.thickness_m = c.t_mm * 1e-3;
        a.net = c.net;
        in.conductors.push_back(a);
    }
    in.bottomPlane = s.bottomPlane;
    in.topPlane = s.topPlane;
    in.sigma_Spm = t.sigma_Sm;
    return in;
}

QString issueText(const em::XsResult &r)
{
    switch (r.issue) {
    case em::XsIssue::BadLayer:     return I18n::tr("xs_e_layer");
    case em::XsIssue::BadConductor: return I18n::tr("xs_e_cond");
    case em::XsIssue::Overlap:      return I18n::tr("xs_e_overlap");
    case em::XsIssue::NoReference:  return I18n::tr("xs_e_ref");
    case em::XsIssue::TooLarge:     return I18n::tr("xs_e_large").arg(r.panels);
    default:                        return I18n::tr("xs_e_signal");
    }
}

const QColor kNetColors[] = { QColor("#0078D4"), QColor("#D83B01"), QColor("#107C10"), QColor("#8764B8"),
                              QColor("#C19C00"), QColor("#038387") };
QColor netColor(int net) { return net < 1 ? QColor("#7A7A7A") : kNetColors[(net - 1) % 6]; }

// 断面の図 (縦横の縮尺は同じ)
class SectionView : public QWidget {
public:
    SectionView(Project *p, QWidget *parent) : QWidget(parent), m_p(p) { setMinimumHeight(170); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const CrossSectionOpts &s = m_p->tline().section;
        QPainter g(this);
        g.setRenderHint(QPainter::Antialiasing);
        double x0 = 1e300, x1 = -1e300, y0 = 0.0, y1 = 0.0, stack = 0.0;
        for (const CrossSectionOpts::Layer &l : s.layers) stack += std::max(0.0, l.h_mm);
        y1 = stack;
        for (const CrossSectionOpts::Conductor &c : s.conductors) {
            const double w = std::max(c.w_mm, c.top_mm) / 2;
            x0 = std::min(x0, c.x_mm - w);
            x1 = std::max(x1, c.x_mm + w);
            y0 = std::min(y0, c.y_mm);
            y1 = std::max(y1, c.y_mm + (c.round ? c.w_mm : c.t_mm));
        }
        if (!(x1 > x0) || !(y1 >= y0)) return;
        const double pad = 14.0;
        const double k = std::min((width() - 2 * pad) / (1.3 * (x1 - x0)), (height() - 2 * pad) / (1.15 * std::max(y1 - y0, 1e-9)));
        const double cx = 0.5 * (x0 + x1), base = height() - pad - 0.5 * (height() - 2 * pad - k * (y1 - y0));
        const auto X = [&](double x) { return 0.5 * width() + k * (x - cx); };
        const auto Y = [&](double y) { return base - k * (y - y0); };
        const QColor text = palette().color(QPalette::Text);
        double y = 0.0;
        for (const CrossSectionOpts::Layer &l : s.layers) {
            const double t = std::max(0.0, l.h_mm);
            QColor c("#5B9BD5");
            c.setAlpha(int(std::min(150.0, 20.0 + 14.0 * l.epsr)));
            const QRectF r(pad, Y(y + t), width() - 2 * pad, k * t);
            g.fillRect(r, c);
            g.setPen(QPen(text, 0.4));
            g.drawLine(r.topLeft(), r.topRight());
            if (r.height() > 13) g.drawText(r.adjusted(4, 0, -4, 0), Qt::AlignLeft | Qt::AlignVCenter,
                                            QStringLiteral("ε_r %1").arg(l.epsr));
            y += t;
        }
        const QColor metal = netColor(0);
        if (s.bottomPlane) g.fillRect(QRectF(pad, Y(0.0), width() - 2 * pad, 5), metal);
        if (s.topPlane) g.fillRect(QRectF(pad, Y(stack) - 5, width() - 2 * pad, 5), metal);
        for (const CrossSectionOpts::Conductor &c : s.conductors) {
            g.setPen(QPen(netColor(c.net), 1.5));
            g.setBrush(netColor(c.net));
            const double b = c.w_mm / 2, t = (c.top_mm > 0 ? c.top_mm : c.w_mm) / 2, top = c.y_mm + c.t_mm;
            if (c.round) g.drawEllipse(QRectF(X(c.x_mm - b), Y(c.y_mm + c.w_mm), k * c.w_mm, k * c.w_mm));
            else g.drawPolygon(QPolygonF({ QPointF(X(c.x_mm - b), Y(c.y_mm)), QPointF(X(c.x_mm + b), Y(c.y_mm)),
                                           QPointF(X(c.x_mm + t), Y(top)), QPointF(X(c.x_mm - t), Y(top)) }));
            g.setPen(text);
            g.drawText(QRectF(X(c.x_mm) - 20, Y(c.round ? c.y_mm + c.w_mm : top) - 17, 40, 14), Qt::AlignCenter,
                       c.net > 0 ? QString::number(c.net) : QStringLiteral("GND"));
        }
    }

private:
    Project *m_p;
};

QTableWidget *grid(QWidget *parent, const QStringList &header, int height, bool edit)
{
    auto *t = new QTableWidget(0, int(header.size()), parent);
    t->setHorizontalHeaderLabels(header);
    t->verticalHeader()->setVisible(false);
    t->verticalHeader()->setDefaultSectionSize(24);
    t->horizontalHeader()->setSectionResizeMode(edit ? QHeaderView::Stretch : QHeaderView::ResizeToContents);
    t->setMinimumHeight(height);
    t->setMaximumHeight(height + 60);
    if (!edit) t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    else t->setSelectionBehavior(QAbstractItemView::SelectRows);
    return t;
}

QString decibel(const std::complex<double> &z)
{
    const double m = std::abs(z);
    return m > 1e-10 ? QString::number(20.0 * std::log10(m), 'f', 2) + QStringLiteral(" dB")
                     : QStringLiteral("< −200 dB");
}

double sweep(double f0, int i, int n) { return f0 * std::pow(10.0, -1.0 + 2.0 * i / (n - 1)); }
} // namespace

CrossSectionPanel::CrossSectionPanel(Project *project, QWidget *parent)
    : SectionBox(I18n::tr("xs_title"), parent), m_p(project)
{
    m_show = new QCheckBox(I18n::tr("xs_show"), this);
    m_show->setObjectName("xs_show");
    vbox()->addWidget(m_show);
    m_body = new QWidget(this);
    vbox()->addWidget(m_body);
    auto *v = new QVBoxLayout(m_body);
    v->setContentsMargins(0, 0, 0, 0);
    auto *hint = new QLabel(I18n::tr("xs_hint"), m_body);
    hint->setWordWrap(true);
    v->addWidget(hint);

    auto *row = new QHBoxLayout();
    m_preset = new QComboBox(m_body);
    m_preset->setObjectName("xs_preset");
    for (const char *k : kPresets) m_preset->addItem(I18n::tr(k));
    auto *use = new QPushButton(I18n::tr("xs_apply"), m_body);
    use->setObjectName("xs_apply");
    row->addWidget(new QLabel(I18n::tr("xs_preset"), m_body));
    row->addWidget(m_preset);
    row->addWidget(use);
    row->addStretch(1);
    v->addLayout(row);

    m_view = new SectionView(project, m_body);
    v->addWidget(m_view);
    auto *planes = new QHBoxLayout();
    m_bottom = new QCheckBox(I18n::tr("xs_bottom"), m_body);
    m_top = new QCheckBox(I18n::tr("xs_top"), m_body);
    planes->addWidget(m_bottom);
    planes->addWidget(m_top);
    planes->addStretch(1);
    v->addLayout(planes);

    // 行を足す・消すボタンつきの表
    const auto table = [&](const char *title, QTableWidget *t, auto add, auto remove) {
        auto *label = new QLabel(I18n::tr(title), m_body);
        label->setWordWrap(true);
        v->addWidget(label);
        v->addWidget(t);
        auto *buttons = new QHBoxLayout();
        auto *plus = new QPushButton(I18n::tr("xs_add"), m_body);
        auto *minus = new QPushButton(I18n::tr("xs_del"), m_body);
        buttons->addWidget(plus);
        buttons->addWidget(minus);
        buttons->addStretch(1);
        v->addLayout(buttons);
        connect(plus, &QPushButton::clicked, this, [this, add] { add(); fillTables(); edited(); });
        connect(minus, &QPushButton::clicked, this, [this, t, remove] {
            if (t->currentRow() < 0) return;
            remove(t->currentRow());
            fillTables();
            edited();
        });
    };
    m_layers = grid(m_body, { I18n::tr("xs_h"), QStringLiteral("ε_r"), QStringLiteral("tanδ") }, 105, true);
    m_layers->setObjectName("xs_layers");
    table("xs_layers", m_layers,
          [this] { m_p->tline().section.layers.push_back({ 0.2, 4.3, 0.02 }); },
          [this](int k) { m_p->tline().section.layers.removeAt(k); });
    m_conductors = grid(m_body, { I18n::tr("xs_shape"), I18n::tr("xs_x"), I18n::tr("xs_y"), I18n::tr("xs_w"),
                                  I18n::tr("xs_wt"), I18n::tr("xs_h"), I18n::tr("xs_net") }, 150, true);
    m_conductors->setObjectName("xs_conductors");
    m_conductors->horizontalHeaderItem(4)->setToolTip(I18n::tr("xs_wt_tip"));
    table("xs_conductors", m_conductors,
          [this] {              // いちばん右の導体を写して、その隣に置く
              QVector<CrossSectionOpts::Conductor> &c = m_p->tline().section.conductors;
              CrossSectionOpts::Conductor n{ false, 0.0, 0.2, 0.2, 0.0, 0.035, 1 };
              int next = 0;
              double right = -1e300;
              for (const CrossSectionOpts::Conductor &o : c) {
                  next = std::max(next, o.net);
                  if (o.x_mm + o.w_mm / 2 > right) {
                      right = o.x_mm + o.w_mm / 2;
                      n = o;
                  }
              }
              if (!c.isEmpty()) n.x_mm = right + 1.5 * n.w_mm;
              n.net = next + 1;
              c.push_back(n);
          },
          [this](int k) { m_p->tline().section.conductors.removeAt(k); });

    m_note = new QLabel(m_body);
    m_note->setObjectName("xs_note");
    m_note->setWordWrap(true);
    v->addWidget(m_note);
    m_result = new QWidget(m_body);
    v->addWidget(m_result);
    auto *r = new QVBoxLayout(m_result);
    r->setContentsMargins(0, 0, 0, 0);
    auto *lines = new QHBoxLayout();
    m_drive = new QSpinBox(m_result);
    m_watch = new QSpinBox(m_result);
    lines->addWidget(new QLabel(I18n::tr("xs_drive"), m_result));
    lines->addWidget(m_drive);
    lines->addWidget(new QLabel(I18n::tr("xs_watch"), m_result));
    lines->addWidget(m_watch);
    lines->addStretch(1);
    r->addLayout(lines);
    m_table = grid(m_result, { I18n::tr("xs_item"), I18n::tr("xs_value") }, 230, false);
    m_table->setObjectName("xs_table");
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    r->addWidget(m_table);
    m_plot = new MiniPlot(m_result);
    m_plot->setMinimumHeight(190);
    m_plot->setXTickPow10(true);
    m_plot->setLabels(I18n::tr("xs_f"), I18n::tr("xs_s"));
    r->addWidget(m_plot);
    auto *kinds = new QHBoxLayout();
    m_kind = new QComboBox(m_result);
    m_kind->setObjectName("xs_kind");
    m_kind->addItems({ QStringLiteral("Zc [Ω]"), QStringLiteral("L [nH/m]"), QStringLiteral("C [pF/m]"),
                       QStringLiteral("R [Ω/m]"), QStringLiteral("G [mS/m]") });
    kinds->addWidget(new QLabel(I18n::tr("xs_matrix"), m_result));
    kinds->addWidget(m_kind);
    kinds->addStretch(1);
    r->addLayout(kinds);
    m_matrix = grid(m_result, {}, 105, false);
    m_matrix->setObjectName("xs_matrix");
    m_matrix->verticalHeader()->setVisible(true);
    r->addWidget(m_matrix);
    m_save = new QPushButton(I18n::tr("xs_save"), m_result);
    auto *save = new QHBoxLayout();
    save->addWidget(m_save);
    save->addStretch(1);
    r->addLayout(save);
    auto *foot = new QLabel(I18n::tr("xs_note"), m_result);
    foot->setWordWrap(true);
    r->addWidget(foot);

    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    m_timer->setInterval(250);
    connect(m_timer, &QTimer::timeout, this, &CrossSectionPanel::solve);
    connect(m_show, &QCheckBox::toggled, this, [this](bool on) {
        if (m_updating) return;
        m_p->tline().section.show = on;
        m_body->setVisible(on);
        edited();
    });
    for (QCheckBox *c : { m_bottom, m_top })
        connect(c, &QCheckBox::toggled, this, [this] {
            if (m_updating) return;
            m_p->tline().section.bottomPlane = m_bottom->isChecked();
            m_p->tline().section.topPlane = m_top->isChecked();
            edited();
        });
    connect(use, &QPushButton::clicked, this, [this] {
        m_p->tline().section = preset(m_preset->currentIndex());
        refresh();
        edited();
    });
    connect(m_layers, &QTableWidget::itemChanged, this,
            [this](QTableWidgetItem *it) { onLayerEdited(it->row(), it->column()); });
    connect(m_conductors, &QTableWidget::itemChanged, this,
            [this](QTableWidgetItem *it) { onConductorEdited(it->row(), it->column()); });
    connect(m_kind, &QComboBox::currentIndexChanged, this, [this](int) { showMatrix(); });
    for (QSpinBox *s : { m_drive, m_watch })
        connect(s, &QSpinBox::valueChanged, this, [this](int) {
            if (!m_updating) showResult(m_p->tline());
        });
    connect(m_save, &QPushButton::clicked, this, [this] {
        const int ports = 2 * m_r.nets;
        const QString path = QFileDialog::getSaveFileName(this, I18n::tr("xs_save"),
                                                          QStringLiteral("section.s%1p").arg(ports),
                                                          I18n::tr("xs_filter").arg(ports));
        if (path.isEmpty()) return;
        QString err;
        const int n = writeTouchstone(path, &err);
        const double f0 = m_p->tline().freq_GHz;
        if (n > 0)
            QMessageBox::information(this, I18n::tr("xs_save"),
                                     I18n::tr("xs_ok").arg(path, QString::number(n), QString::number(0.1 * f0, 'g', 4),
                                                           QString::number(10.0 * f0, 'g', 4)));
        else
            QMessageBox::warning(this, I18n::tr("xs_save"), I18n::tr("xs_ng").arg(err));
    });
    m_result->hide();
}

void CrossSectionPanel::edited()
{
    m_view->update();
    m_p->touch();
    recompute();
}

void CrossSectionPanel::refresh()
{
    m_updating = true;
    const CrossSectionOpts &s = m_p->tline().section;
    m_show->setChecked(s.show);
    m_body->setVisible(s.show);
    m_bottom->setChecked(s.bottomPlane);
    m_top->setChecked(s.topPlane);
    m_updating = false;
    fillTables();
    m_view->update();
}

void CrossSectionPanel::fillTables()
{
    const bool guard = m_updating;
    m_updating = true;
    const CrossSectionOpts &s = m_p->tline().section;
    const auto put = [](QTableWidget *t, int row, int column, const QString &text, bool on = true) {
        auto *it = new QTableWidgetItem(text);
        if (!on) it->setFlags(Qt::ItemIsSelectable);
        t->setItem(row, column, it);
    };
    const auto num = [](double v) { return QString::number(v, 'g', 8); };
    m_layers->setRowCount(int(s.layers.size()));
    for (int i = 0; i < s.layers.size(); ++i) {
        put(m_layers, i, 0, num(s.layers[i].h_mm));
        put(m_layers, i, 1, num(s.layers[i].epsr));
        put(m_layers, i, 2, num(s.layers[i].tanD));
    }
    m_conductors->setRowCount(int(s.conductors.size()));
    for (int i = 0; i < s.conductors.size(); ++i) {
        const CrossSectionOpts::Conductor &c = s.conductors[i];
        auto *shape = new QComboBox(m_conductors);
        shape->addItems({ I18n::tr("xs_box"), I18n::tr("xs_round") });
        shape->setCurrentIndex(c.round ? 1 : 0);
        connect(shape, &QComboBox::currentIndexChanged, this, [this, i](int k) {
            if (i >= m_p->tline().section.conductors.size()) return;
            m_p->tline().section.conductors[i].round = k == 1;
            edited();
            // この箱を作り直すので、呼び出しから戻ったあとに
            QMetaObject::invokeMethod(this, [this] { fillTables(); }, Qt::QueuedConnection);
        });
        m_conductors->setCellWidget(i, 0, shape);
        put(m_conductors, i, 1, num(c.x_mm));
        put(m_conductors, i, 2, num(c.y_mm));
        put(m_conductors, i, 3, num(c.w_mm));
        put(m_conductors, i, 4, c.round ? QStringLiteral("—") : num(c.top_mm), !c.round);
        put(m_conductors, i, 5, c.round ? QStringLiteral("—") : num(c.t_mm), !c.round);
        put(m_conductors, i, 6, QString::number(c.net));
    }
    m_updating = guard;
}

void CrossSectionPanel::onLayerEdited(int row, int column)
{
    if (m_updating) return;
    CrossSectionOpts::Layer &l = m_p->tline().section.layers[row];
    bool ok = false;
    const double v = m_layers->item(row, column)->text().toDouble(&ok);
    if (ok && std::isfinite(v)) (column == 0 ? l.h_mm : column == 1 ? l.epsr : l.tanD) = v;
    edited();
    QMetaObject::invokeMethod(this, [this] { fillTables(); }, Qt::QueuedConnection);
}

void CrossSectionPanel::onConductorEdited(int row, int column)
{
    if (m_updating || column < 1) return;
    CrossSectionOpts::Conductor &c = m_p->tline().section.conductors[row];
    bool ok = false;
    const double v = m_conductors->item(row, column)->text().toDouble(&ok);
    if (ok && std::isfinite(v)) {
        double *const field[] = { &c.x_mm, &c.y_mm, &c.w_mm, &c.top_mm, &c.t_mm };
        if (column < 6) *field[column - 1] = v;
        else c.net = int(std::lround(std::min(99.0, std::max(-1.0, v))));
    }
    edited();
    QMetaObject::invokeMethod(this, [this] { fillTables(); }, Qt::QueuedConnection);
}

void CrossSectionPanel::recompute()
{
    if (m_p->tline().section.show) m_timer->start();
    else m_timer->stop();
}

void CrossSectionPanel::solve()
{
    const TransmissionLineOpts &t = m_p->tline();
    m_r = em::solveCrossSection(inputOf(t));
    m_updating = true;
    for (QSpinBox *s : { m_drive, m_watch }) {
        s->setRange(1, std::max(1, m_r.nets));
        s->setEnabled(m_r.nets > 1);
    }
    if (m_r.nets > 1 && m_drive->value() == m_watch->value()) m_watch->setValue(m_drive->value() == 1 ? 2 : 1);
    m_updating = false;
    showResult(t);
}

void CrossSectionPanel::showResult(const TransmissionLineOpts &t)
{
    m_result->setVisible(m_r.valid());
    if (!m_r.valid()) {
        m_note->setText(issueText(m_r));
        m_note->setVisible(true);
        return;
    }
    const double f = t.freq_GHz * 1e9, c0 = 299792458.0, pi = 3.14159265358979323846;
    const em::XsInput in = inputOf(t);

    // ── 計算の範囲を外れるときの断り ──
    QStringList warn;
    double height = 0.0, er = 1.0, thin = 1e300;
    for (const em::XsLayer &l : in.layers) { height += l.thickness_m; er = std::max(er, l.er); }
    if (in.layers.empty())
        for (const em::XsConductor &c : in.conductors) height = std::max(height, c.y_m);
    for (const em::XsConductor &c : in.conductors) thin = std::min(thin, c.round ? c.width_m : c.thickness_m);
    const double limit = height > 0.0 ? c0 / (20.0 * height * std::sqrt(er)) : 1e300;
    if (f > limit) warn << I18n::tr("xs_w_freq").arg(QString::number(limit * 1e-9, 'g', 2));
    if (in.sigma_Spm > 0.0) {
        const double skin = 1.0 / std::sqrt(pi * f * 1.25663706212e-6 * in.sigma_Spm);
        if (m_r.rSkin.empty()) warn << I18n::tr("xs_w_zero");
        else if (thin < 3.0 * skin) warn << I18n::tr("xs_w_thin").arg(skin * 1e6, 0, 'f', 1);
    }
    m_note->setText(warn.join(QLatin1Char('\n')));
    m_note->setVisible(!warn.isEmpty());

    // ── 表 ──
    const int n = m_r.nets;
    const em::XsComplex z = em::xsImpedance(m_r, f);
    const std::vector<em::XsMode> modes = em::xsModes(m_r, f);
    const auto num = [](double v, int d) { return QString::number(v, 'f', d); };
    const auto Z = [&](int i, int j) { return z[std::size_t(i * n + j)]; };
    m_table->setRowCount(0);
    const auto add = [this](const QString &item, const QString &value) {
        const int k = m_table->rowCount();
        m_table->insertRow(k);
        m_table->setItem(k, 0, new QTableWidgetItem(item));
        m_table->setItem(k, 1, new QTableWidgetItem(value));
    };
    for (int i = 0; i < n; ++i)
        add(n > 1 ? I18n::tr("xs_z").arg(i + 1) : I18n::tr("xs_z1"), num(Z(i, i).real(), 2) + QStringLiteral(" Ω"));
    for (int i = 0; i + 1 < n; ++i) {
        const std::complex<double> d = Z(i, i) + Z(i + 1, i + 1) - Z(i, i + 1) - Z(i + 1, i);
        const std::complex<double> common = (Z(i, i) * Z(i + 1, i + 1) - Z(i, i + 1) * Z(i + 1, i)) / d;
        add(I18n::tr("xs_zd").arg(i + 1).arg(i + 2),
            num(d.real(), 2) + QStringLiteral(" Ω / ") + num(common.real(), 2) + QStringLiteral(" Ω"));
    }
    for (std::size_t m = 0; m < modes.size(); ++m) {
        const double beta = modes[m].gamma.imag();
        QStringList v;
        for (double x : modes[m].voltage) v << num(x, 2);
        add(n > 1 ? I18n::tr("xs_mode").arg(m + 1).arg(v.join(QStringLiteral(" : "))) : QStringLiteral("γ"),
            I18n::tr("xs_mode_v").arg(num(std::pow(beta * c0 / (2 * pi * f), 2), 4), num(beta / (2 * pi * f) * 1e12, 1),
                                      num(modes[m].gamma.real() * 20.0 / std::log(10.0), 3)));
    }
    const double length = t.length_mm * 1e-3;
    if (n > 1)
        add(I18n::tr("xs_skew"), num((modes.front().gamma.imag() - modes.back().gamma.imag()) / (2 * pi * f) * length * 1e12, 2)
                                     + QStringLiteral(" ps"));
    const std::size_t d = std::size_t(m_drive->value() - 1), w = std::size_t(m_watch->value() - 1), N = std::size_t(n);
    const auto at = [&](const em::XsComplex &s, std::size_t to) { return s[to * 2 * N + d]; };
    const em::XsComplex s0 = em::xsSParameters(m_r, f, length, t.z0Ref_ohm);
    if (!s0.empty()) {
        add(I18n::tr("xs_through").arg(d + 1), decibel(at(s0, d)) + QStringLiteral(" / ") + decibel(at(s0, N + d)));
        if (w != d) add(I18n::tr("xs_xt").arg(d + 1).arg(w + 1),
                        decibel(at(s0, w)) + QStringLiteral(" / ") + decibel(at(s0, N + w)));
    }

    // ── 周波数の図 ──
    QVector<MiniSeries> series(w != d ? 4 : 2);
    const char *const colors[] = { "#7A7A7A", "#107C10", "#0078D4", "#D83B01" };
    const QString labels[] = { I18n::tr("xs_s_reflect"), I18n::tr("xs_s_through"), QStringLiteral("NEXT"), QStringLiteral("FEXT") };
    const std::size_t to[] = { d, N + d, w, N + w };
    for (int k = 0; k < series.size(); ++k) {
        series[k].color = QColor(colors[k]);
        series[k].label = labels[k];
    }
    for (int i = 0; i < 201; ++i) {
        const double fx = sweep(f, i, 201);
        const em::XsComplex s = em::xsSParameters(m_r, fx, length, t.z0Ref_ohm);
        if (s.empty()) break;
        for (int k = 0; k < series.size(); ++k)
            series[k].pts << QPointF(std::log10(fx * 1e-9), std::max(-80.0, 20.0 * std::log10(std::max(std::abs(at(s, to[k])), 1e-10))));
    }
    m_plot->setYRange(-80.0, 0.0);
    m_plot->setSeries(series);
    showMatrix();
}

void CrossSectionPanel::showMatrix()
{
    if (!m_r.valid()) return;
    const double f = m_p->tline().freq_GHz * 1e9, w = 2.0 * 3.14159265358979323846 * f;
    const int n = m_r.nets, kind = m_kind->currentIndex();
    const em::XsComplex z = em::xsImpedance(m_r, f);
    m_matrix->setRowCount(n);
    m_matrix->setColumnCount(n);
    for (int i = 0; i < n; ++i) {
        m_matrix->setHorizontalHeaderItem(i, new QTableWidgetItem(QString::number(i + 1)));
        m_matrix->setVerticalHeaderItem(i, new QTableWidgetItem(QString::number(i + 1)));
        for (int j = 0; j < n; ++j) {
            const std::size_t a = std::size_t(i), b = std::size_t(j);
            const double v = kind == 0 ? z[a * std::size_t(n) + b].real() : kind == 1 ? m_r.L[a][b] * 1e9
                : kind == 2 ? m_r.C[a][b] * 1e12 : kind == 4 ? w * m_r.lossC[a][b] * 1e3
                : m_r.rSkin.empty() ? 0.0 : em::xsResistance(m_r, f, a, b);
            m_matrix->setItem(i, j, new QTableWidgetItem(kind == 3 && m_r.rSkin.empty() ? QStringLiteral("—")
                                                                                        : QString::number(v, 'g', 5)));
        }
    }
}

int CrossSectionPanel::writeTouchstone(const QString &path, QString *err)
{
    const TransmissionLineOpts &t = m_p->tline();
    const em::XsResult r = em::solveCrossSection(inputOf(t));
    TouchstoneData d;
    d.ports = 2 * r.nets;
    d.z0 = t.z0Ref_ohm;
    for (int i = 0; r.valid() && i < 201; ++i) {
        const double f = sweep(t.freq_GHz * 1e9, i, 201);
        const em::XsComplex s = em::xsSParameters(r, f, t.length_mm * 1e-3, t.z0Ref_ohm);
        if (s.empty()) break;
        d.freqHz << f;
        d.s << QVector<std::complex<double>>(s.begin(), s.end());
    }
    if (d.isEmpty()) {
        if (err) *err = issueText(r);
        return 0;
    }
    return Touchstone::writeSnp(path, d, err) ? int(d.freqHz.size()) : 0;
}
