// PhcFdtdPanel.cpp
#include "PhcFdtdPanel.h"
#include "../core/PhcScene.h"
#include "../core/Project.h"
#include "../I18n.h"
#include "../io/Touchstone.h"
#include "../kernel/Runner.h"
#include "../optics/PhotonicBands.h"
#include "../widgets/MiniPlot.h"

#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

using namespace ofd;

static const bool s_keys = [] {
    I18n::reg("phx_title", "導波路を FDTD の形状にする", "Waveguide as an FDTD model");
    I18n::reg("phx_flat", "高さ方向に一様", "Uniform in height");
    I18n::reg("phx_slab", "厚みのある板", "Slab of finite thickness");
    I18n::reg("phx_h", "H 偏光", "H polarisation");
    I18n::reg("phx_e", "E 偏光", "E polarisation");
    I18n::reg("phx_length", "長さ [周期]", "Length [periods]");
    I18n::reg("phx_rows", "両側の列", "Rows on each side");
    I18n::reg("phx_cells", "a あたりのセル", "Cells per a");
    I18n::reg("phx_build", "FDTD の形状を作る", "Build the FDTD model");
    I18n::reg("phx_note_flat", "上の線欠陥の導波路を、形状・格子・波源・観測点・周波数ごと FDTD の入力にします。波源は中心線の上なので、中心線に対して偶のモードだけを励振します。",
              "Turns the waveguide above into an FDTD input: objects, mesh, source, observation points and frequencies. The source is on the centre line, so it excites only modes that are even about it.");
    I18n::reg("phx_note_slab", "板の屈折率・厚みと上下の材料は「薄い板の実効屈折率」の欄の値を使います (円の屈折率の大きいほうが板の材料になります)。",
              "The slab index, thickness and the materials above and below come from the effective-index section (the slab material replaces the larger of the two indices).");
    I18n::reg("phx_ask", "今の形状 %1 個、波源 %2 個、観測点 %3 個を消して、フォトニック結晶の導波路に置き換えます。格子・周波数・境界条件・反復回数も変わります。元には戻せません。続けますか?",
              "This replaces the current %1 objects, %2 sources and %3 observation points with the photonic-crystal waveguide. The mesh, frequencies, boundary conditions and iteration count change too. This cannot be undone. Continue?");
    I18n::reg("phx_done", "円 %1 個、%2 セル、%3 ステップの入力を作りました。周波数は最も低いギャップの λ = %4 〜 %5 nm です。",
              "Built an input with %1 circles, %2 cells and %3 steps. The frequencies cover the lowest gap, λ = %4 to %5 nm.");
    I18n::reg("phx_probes", "計算を実行した後、上の導波路の欄で分散を計算して「FDTD の結果を重ねる」を押すと、中央で 1 周期ずつ離れた観測点から読んだ波数をグラフに重ねます。S パラメータの S11 は一様な線路を仮定した値なので、ここでは使えません。",
              "After the run, calculate the dispersion in the waveguide section above and press \"Overlay the FDTD result\" to plot the wavenumber read from the observation points, which are one period apart at the middle. S11 assumes a uniform line and cannot be used here.");
    I18n::reg("phx_stair", "円は階段状になるので、波長はバンド計算から 1 % ほどずれます。a あたりのセルを増やすと減ります。",
              "The circles are staircased, so wavelengths differ from the band calculation by about 1 %. More cells per a reduce this.");
    I18n::reg("phx_approx", "バンド計算は板を実効屈折率で置き換えた近似なので、厚みのある板の FDTD とは波長が数 % ずれます。周波数の範囲も、その近似で求めたギャップです。",
              "The band calculation replaces the slab with an effective index, so its wavelengths differ from this model by several percent. The frequency range is the gap found with that approximation.");
    I18n::reg("phx_heavy", "セル数が多いので、計算に長い時間がかかります。長さ・列・a あたりのセルを減らすと軽くなります。",
              "This many cells take a long time to solve. Reduce the length, rows or cells per a to make it lighter.");
    I18n::reg("phx_f_shape", "今の形状は、上の設定から作ったものではありません。「FDTD の形状を作る」で作って計算してから、もう一度押してください。",
              "The current objects were not built from the settings above. Build them with \"Build the FDTD model\", run the solver, then press this again.");
    I18n::reg("phx_f_none", "FDTD の計算結果がまだありません。計算を実行してから、もう一度押してください。", "There is no FDTD result yet. Run the solver, then press this again.");
    I18n::reg("phx_f_other", "計算結果 (%1) の観測点か周波数が、今の入力と合いません。計算し直してください。", "The observation points or frequencies of the result (%1) do not match the current input. Run the solver again.");
    I18n::reg("phx_f_old", "入力ファイルのほうが計算結果より新しいので、計算の後に入力を変えていないか確かめてください。", "The input file is newer than the result; check that the input was not changed after the run.");
    I18n::reg("phx_straight", "まっすぐ", "Straight");
    I18n::reg("phx_bend", "途中で曲げる", "With a bend");
    I18n::reg("phx_note_bend", "導波路は途中で、四角格子なら 90°、三角格子なら 60° 曲がります。角の円の半径とずらす量を変えると、反射を減らせることがあります。良い値は波長と結晶によって違い、自動では探しません。「長さ」は曲がりの前と後のそれぞれの長さです。",
              "The waveguide turns by 90° in a square lattice and by 60° in a triangular one. Changing the radius and shift of the corner circle can reduce reflection. Good values depend on the wavelength and crystal and are not searched for. The length applies to each side of the bend.");
    I18n::reg("phx_bend_read", "曲がりの反射と透過を読む", "Read bend reflection and transmission");
    I18n::reg("phx_bend_next", "計算を実行した後、「曲がりの反射と透過を読む」を押すと、曲がりで跳ね返る割合と通り抜ける割合をグラフにします。両端で跳ね返る光は差し引きます。",
              "After the run, press \"Read bend reflection and transmission\" to plot how much light the bend reflects and passes. Light reflected at the two ends is removed.");
    I18n::reg("phx_bend_none", "計算結果から曲がりの反射と透過を読める周波数がありませんでした。長さか両側の列を増やしてください。", "No frequency of the result gives the reflection and transmission of the bend. Increase the length or the rows on each side.");
    I18n::reg("phx_bend_done", "計算 %1: 反射と透過の合計が 95 〜 105 % の波長のうち、最もよく通るのは λ = %2 nm で、透過 %3 %、反射 %4 % です。", "Run at %1: among the wavelengths where the two add up to 95 to 105 %, transmission is highest at λ = %2 nm, with %3 % transmitted and %4 % reflected.");
    I18n::reg("phx_bend_count", "%1 個の周波数で読みました。モードが無いか、分けられない %2 個は除いています。", "Read at %1 frequencies. %2 were left out because there is no mode or the waves could not be separated.");
    I18n::reg("phx_bend_other", "%1 個の周波数では、反射と透過の合計が 90 % に届きません。光が曲がりで奇モードに移ったか、結晶の外へ漏れたか、光の遅い波長 (モードの端の近く) で計算の時間が足りていません。",
              "At %1 frequencies reflection and transmission add up to less than 90 %. The light went into the odd mode at the bend, leaked out of the crystal, or is too slow near the mode edge for the simulated time.");
    I18n::reg("phx_bend_error", "読み取りの誤差は数 %、モードの端の近くでは 10 % 以上あります。", "The error is a few percent, and more than 10 % near the mode edge.");
    I18n::reg("phx_bend_t", "透過", "Transmission");
    I18n::reg("phx_bend_r", "反射", "Reflection");
    I18n::reg("phx_bend_x", "波長 [nm]", "Wavelength [nm]");
    I18n::reg("phx_bend_y", "割合", "Fraction");
    I18n::reg("phx_corner_r", "角の円の半径 r/a (0 = 変えた列と同じ)", "Corner circle radius r/a (0 = same as the changed row)");
    I18n::reg("phx_corner_shift", "外側へずらす量 [a]", "Shift to the outer side [a]");
    I18n::reg("phx_e_corner", "曲がりの角の円が、まわりの円と重なります。半径かずらす量を小さくしてください。", "The corner circle overlaps a neighbouring one. Reduce its radius or shift.");
    I18n::reg("phx_e_bend_slab", "曲がりは「高さ方向に一様」のときだけ作れます。", "A bend can only be built for the model that is uniform in height.");
    I18n::reg("phx_e_bend_width", "曲がりは、両側の列の間隔が 1 のときだけ作れます。", "A bend can only be built when the row spacing is 1.");
    I18n::reg("phx_e_bend_short", "曲がりを付けるときは、長さを 10 周期以上にしてください。", "With a bend, the length must be at least 10 periods.");
    I18n::reg("phx_e_mode", "板が薄いか、板と円の屈折率の差が小さく、この偏光の光を閉じ込められません。", "The slab is too thin, or its index too close to that of the circles, to hold light of this polarisation.");
    I18n::reg("phx_e_gap", "この偏光には、幅 2 % を超えるギャップがありません。導波路にならないので作りません。", "There is no gap wider than 2 % for this polarisation, so it would not be a waveguide.");
    return true;
}();

QString ofd::readPhcResult(const Project &p, TouchstoneData *d, QDateTime *when)
{
    if (!matchesPhcScene(p, phcScene(p.optical()))) return I18n::tr("phx_f_shape");
    const QFileInfo file(QDir(Runner::resolveWorkingDir(&p, RunConfig{})).filePath(QStringLiteral("test.snp")));
    if (!file.exists()) return I18n::tr("phx_f_none");
    const GeneralOpts &q = p.general();
    const auto same = [](double x, double y) { return std::fabs(x - y) <= 1e-4 * std::fabs(y); };
    if (!Touchstone::read(file.filePath(), d, nullptr, int(p.probes().size())) || d->ports != p.probes().size()
        || d->freqHz.size() != q.f1div + 1 || !same(d->freqHz.first(), q.f1min) || !same(d->freqHz.last(), q.f1max))
        return I18n::tr("phx_f_other").arg(file.fileName());
    *when = file.lastModified();
    return QString();
}

PhcFdtdPanel::PhcFdtdPanel(Project *project, QWidget *parent) : QWidget(parent), m_p(project)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 6, 0, 0);
    v->addWidget(new QLabel(QStringLiteral("<b>%1</b>").arg(I18n::tr("phx_title")), this));
    auto *row = new QHBoxLayout;
    const auto combo = [&](const char *name, const char *first, const char *second) {
        auto *c = new QComboBox(this);
        c->setObjectName(QLatin1String(name));
        c->addItem(I18n::tr(first));
        c->addItem(I18n::tr(second));
        row->addWidget(c);
        return c;
    };
    m_kind = combo("phxKind", "phx_flat", "phx_slab");
    m_pol = combo("phxPol", "phx_h", "phx_e");
    m_bend = combo("phxBend", "phx_straight", "phx_bend");
    connect(m_bend, &QComboBox::currentIndexChanged, this, [this](int i) { m_p->optical().phcFdtdBend = i == 1; m_p->touch(); });
    connect(m_kind, &QComboBox::currentIndexChanged, this, [this](int i) { m_p->optical().phcFdtdSlab = i == 1; m_p->touch(); });
    connect(m_pol, &QComboBox::currentIndexChanged, this, [this](int i) { m_p->optical().phcSlabPol = i; m_p->touch(); });
    const auto spin = [&](const char *name, const char *label, int lo, int hi, int step, int OpticalOpts::*field) {
        auto *s = new QSpinBox(this);
        s->setObjectName(QLatin1String(name));
        s->setRange(lo, hi);
        s->setSingleStep(step);
        s->setKeyboardTracking(false);
        row->addWidget(new QLabel(I18n::tr(label), this));
        row->addWidget(s);
        connect(s, &QSpinBox::valueChanged, this, [this, s, step, field](int x) {
            const int to = x - x % step;                 // 長さは偶数だけ
            m_p->optical().*field = to;
            if (to != x) {
                const QSignalBlocker block(s);
                s->setValue(to);
            }
            m_p->touch();
        });
        return s;
    };
    m_length = spin("phxLength", "phx_length", 8, 200, 2, &OpticalOpts::phcFdtdLength);
    m_rows = spin("phxRows", "phx_rows", 1, 20, 1, &OpticalOpts::phcFdtdRows);
    m_cells = spin("phxCells", "phx_cells", 8, 80, 1, &OpticalOpts::phcFdtdCells);
    row->addStretch(1);
    v->addLayout(row);
    m_corner = new QWidget(this);
    row = new QHBoxLayout(m_corner);
    row->setContentsMargins(0, 0, 0, 0);
    const auto real = [&](const char *name, const char *label, double lo, double hi, double OpticalOpts::*field) {
        auto *s = new QDoubleSpinBox(m_corner);
        s->setObjectName(QLatin1String(name));
        s->setDecimals(3);
        s->setRange(lo, hi);
        s->setSingleStep(0.05);
        s->setKeyboardTracking(false);
        row->addWidget(new QLabel(I18n::tr(label), m_corner));
        row->addWidget(s);
        connect(s, &QDoubleSpinBox::valueChanged, this, [this, field](double x) { m_p->optical().*field = x; m_p->touch(); });
        return s;
    };
    m_cornerR = real("phxCornerR", "phx_corner_r", 0.0, 0.99, &OpticalOpts::phcFdtdCornerR);
    m_cornerShift = real("phxCornerShift", "phx_corner_shift", -1.0, 1.0, &OpticalOpts::phcFdtdCornerShift);
    row->addStretch(1);
    v->addWidget(m_corner);
    row = new QHBoxLayout;
    m_build = new QPushButton(I18n::tr("phx_build"), this);
    m_build->setObjectName("phxBuild");
    connect(m_build, &QPushButton::clicked, this, [this] { build(true); });
    row->addWidget(m_build);
    m_read = new QPushButton(I18n::tr("phx_bend_read"), this);
    m_read->setObjectName("phxBendRead");
    connect(m_read, &QPushButton::clicked, this, &PhcFdtdPanel::readBend);
    row->addWidget(m_read);
    row->addStretch(1);
    v->addLayout(row);
    for (QLabel **l : { &m_note, &m_status, &m_bendNote }) {
        *l = new QLabel(this);
        (*l)->setWordWrap(true);
        (*l)->setTextInteractionFlags(Qt::TextSelectableByMouse);
        v->addWidget(*l);
    }
    m_status->setObjectName("phxStatus");
    m_status->hide();
    m_bendNote->setObjectName("phxBendNote");
    m_bendNote->hide();
    m_plot = new MiniPlot(this);
    m_plot->setMinimumHeight(240);
    m_plot->hide();
    v->addWidget(m_plot);
    connect(m_p, &Project::changed, this, &PhcFdtdPanel::refresh);
    connect(m_p, &Project::loaded, this, [this] { m_status->hide(); m_shape.clear(); refresh(); });
    refresh();
}

static QString shapeOf(const OpticalOpts &o)
{
    QStringList v;
    for (double x : { double(o.phcLattice), o.phcA_nm, o.phcRoverA, o.phcNCircle, o.phcNBack, o.phcLineR, o.phcLineW, double(o.phcSlabPol), double(o.phcFdtdSlab),
                      double(o.phcFdtdBend), o.phcFdtdCornerR, o.phcFdtdCornerShift, double(o.phcFdtdLength), double(o.phcFdtdRows), double(o.phcFdtdCells) }) v << QString::number(x, 'g', 12);
    return v.join(' ');
}

void PhcFdtdPanel::refresh()
{
    const OpticalOpts &o = m_p->optical();
    const QSignalBlocker b1(m_kind), b2(m_pol), b3(m_length), b4(m_rows), b5(m_cells), b6(m_bend), b7(m_cornerR), b8(m_cornerShift);
    m_kind->setCurrentIndex(o.phcFdtdSlab ? 1 : 0);
    m_pol->setCurrentIndex(o.phcSlabPol);
    m_length->setValue(o.phcFdtdLength);
    m_rows->setValue(o.phcFdtdRows);
    m_cells->setValue(o.phcFdtdCells);
    m_bend->setCurrentIndex(o.phcFdtdBend ? 1 : 0);
    m_read->setVisible(o.phcFdtdBend);
    m_corner->setVisible(o.phcFdtdBend);
    m_cornerR->setValue(o.phcFdtdCornerR);
    m_cornerShift->setValue(o.phcFdtdCornerShift);
    QStringList lines{ I18n::tr("phx_note_flat") };
    if (o.phcFdtdSlab) lines << I18n::tr("phx_note_slab");
    if (o.phcFdtdBend) lines << I18n::tr("phx_note_bend");
    m_note->setText(lines.join('\n'));
    if (m_shape != shapeOf(o)) {                         // 別の設定の結果を出したままにしない
        m_bendNote->hide();
        m_plot->hide();
    }
}

void PhcFdtdPanel::readBend()
{
    if (m_commit) m_commit();
    const double a = m_p->optical().phcA_nm;
    m_plot->hide();
    m_shape = shapeOf(m_p->optical());
    const auto say = [this](const QString &text) {
        m_bendNote->setText(text);
        m_bendNote->show();
    };
    TouchstoneData d;
    QDateTime when;
    if (const QString why = readPhcResult(*m_p, &d, &when); !why.isEmpty()) return say(why);
    const PhcBend b = phcBend(d, m_p->probes(), a * 1e-9);
    if (b.points.isEmpty()) return say(I18n::tr("phx_bend_none"));
    MiniSeries t, r;
    t.color = QColor("#0078D4");
    t.label = I18n::tr("phx_bend_t");
    r.color = QColor("#C42B1C");
    r.label = I18n::tr("phx_bend_r");
    t.markers = r.markers = true;
    t.line = r.line = false;                             // 抜けた周波数を線でつながない
    int lost = 0;
    const PhcBend::Point *best = nullptr;               // 合計が 1 から離れた点は当てにならない
    for (auto p = b.points.crbegin(); p != b.points.crend(); ++p) {      // 波長の昇順
        t.pts.push_back({ a / p->frequency, p->transmission });
        r.pts.push_back({ a / p->frequency, p->reflection });
        if (p->reflection + p->transmission < 0.9) ++lost;
        if (std::fabs(p->reflection + p->transmission - 1.0) <= 0.05 && (!best || p->transmission > best->transmission)) best = &*p;
    }
    m_plot->setSeries({ t, r });
    m_plot->setLabels(I18n::tr("phx_bend_x"), I18n::tr("phx_bend_y"));
    m_plot->setYRange(0.0, 1.25);                        // 上の余白は凡例のぶん
    m_plot->show();
    const auto percent = [](double x) { return QString::number(std::min(100.0, 100.0 * x), 'f', 0); };
    QStringList lines;
    if (best) lines << I18n::tr("phx_bend_done").arg(QLocale().toString(when, QLocale::ShortFormat), QString::number(a / best->frequency, 'f', 1), percent(best->transmission), percent(best->reflection));
    lines << I18n::tr("phx_bend_count").arg(b.points.size()).arg(b.dropped) + ' ' + I18n::tr("phx_bend_error");
    if (lost) lines << I18n::tr("phx_bend_other").arg(lost);
    if (QFileInfo(m_p->filePath()).lastModified() > when) lines << I18n::tr("phx_f_old");
    say(lines.join('\n'));
}

void PhcFdtdPanel::build(bool ask)
{
    using Error = PhcScene::Error;
    if (m_commit) m_commit();
    const OpticalOpts &o = m_p->optical();
    const PhcScene s = phcScene(o);
    const auto say = [this](const QString &text) {
        m_status->setText(text);
        m_status->show();
    };
    if (s.error != Error::None) {
        const optics::PhotonicCrystal c{ o.phcLattice, o.phcRoverA, 1.0, 2.0 };
        switch (s.error) {                               // 文は導波路の分散の欄と同じ
        case Error::Honeycomb:  say(I18n::tr("phg_e_honey")); break;
        case Error::Overlap:    say(I18n::tr("phg_e_overlap").arg(optics::phcTouchingRadius(o.phcLattice))); break;
        case Error::SameIndex:  say(I18n::tr("phg_e_index")); break;
        case Error::Width:
            say(I18n::tr("phg_e_width").arg(std::ceil(std::min(1.0, optics::phcMinWidth(c, o.phcLineR)) * 1e3) / 1e3, 0, 'f', 3));
            break;
        case Error::Same:       say(I18n::tr("phg_e_same")); break;
        case Error::NoSlabMode: say(I18n::tr("phx_e_mode")); break;
        case Error::BendSlab:   say(I18n::tr("phx_e_bend_slab")); break;
        case Error::BendWidth:  say(I18n::tr("phx_e_bend_width")); break;
        case Error::Corner:     say(I18n::tr("phx_e_corner")); break;
        case Error::BendShort:  say(I18n::tr("phx_e_bend_short")); break;
        case Error::NoGap:      say(I18n::tr("phx_e_gap")); break;
        default:                say(I18n::tr("phg_e_input")); break;
        }
        return;
    }
    if (ask && (!m_p->geometries().isEmpty() || !m_p->feeds().isEmpty() || !m_p->probes().isEmpty())
        && QMessageBox::question(this, I18n::tr("phx_title"),
                                 I18n::tr("phx_ask").arg(m_p->geometries().size()).arg(m_p->feeds().size()).arg(m_p->probes().size()),
                                 QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes)
        return;
    applyPhcScene(*m_p, s);
    emit m_p->loaded();                                  // 形状・格子・波源のタブに読み直させる
    emit m_p->changed();
    const auto nm = [](double f) { return QString::number(2.99792458e17 / f, 'f', 1); };
    QStringList lines{ I18n::tr("phx_done").arg(s.circles).arg(QLocale().toString(s.cells())).arg(s.steps).arg(nm(s.fHi), nm(s.fLo)),
                       I18n::tr(o.phcFdtdBend ? "phx_bend_next" : "phx_probes"), I18n::tr(o.phcFdtdSlab ? "phx_approx" : "phx_stair") };
    if (s.cells() > 2000000) lines << I18n::tr("phx_heavy");
    say(lines.join('\n'));
}
