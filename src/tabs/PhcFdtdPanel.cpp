// PhcFdtdPanel.cpp
#include "PhcFdtdPanel.h"
#include "../core/PhcScene.h"
#include "../core/Project.h"
#include "../I18n.h"
#include "../io/H5Reader.h"
#include "../io/Touchstone.h"
#include "../kernel/Runner.h"
#include "../kernel/SweepRunner.h"
#include "../optics/PhotonicBands.h"
#include "../optics/Ringdown.h"
#include "../widgets/MiniPlot.h"

#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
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
    I18n::reg("phx_title", "導波路か共振器を FDTD の形状にする", "Waveguide or cavity as an FDTD model");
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
    I18n::reg("phx_ask", "今の形状 %1 個、波源 %2 個、観測点 %3 個を消して、フォトニック結晶の形状に置き換えます。格子・周波数・境界条件・反復回数も変わります。元には戻せません。続けますか?",
              "This replaces the current %1 objects, %2 sources and %3 observation points with the photonic-crystal model. The mesh, frequencies, boundary conditions and iteration count change too. This cannot be undone. Continue?");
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
    I18n::reg("phx_cavity", "中央の円を変えた共振器", "Cavity: central circle changed");
    I18n::reg("phx_note_cavity", "中央の円だけを変え (半径は欠陥モードの欄の値、今は r/a = %1)、まわりを「両側の列」の数だけ円で囲みます。「長さ」は使いません。変える円の数を増やすと、横一列に並んだ円をまとめて変えます。その両隣の円を外側へずらすと、板の上下への漏れが減って Q 値が上がることがあります。",
              "Only the central circle is changed (its radius comes from the defect-mode section, now r/a = %1). It is surrounded by as many rings as the rows on each side. The length is not used. A larger number changes that many circles in a row. Moving the circles next to them outwards can reduce the leakage above and below a slab and raise Q.");
    I18n::reg("phx_cavity_count", "変える円の数", "Changed circles");
    I18n::reg("phx_cavity_shift", "両隣の円を外側へずらす量 [a]", "Outward shift of the circles at both ends [a]");
    I18n::reg("phx_e_cavity_end", "両隣の円が、そのまた隣の円と重なります。ずらす量を小さくしてください。", "The circles at both ends overlap their neighbours. Reduce the shift.");
    I18n::reg("phx_cavity_next", "計算を実行した後、「共振の波長と Q 値を読む」を押すと、光が抜けていく速さから Q 値を求めます。",
              "After the run, press \"Read resonance and Q\" to find Q from how fast the light escapes.");
    I18n::reg("phx_q_read", "共振の波長と Q 値を読む", "Read resonance and Q");
    I18n::reg("phx_q_head", "計算 %1: ギャップの中の共振", "Run at %1: resonances inside the gap");
    I18n::reg("phx_q_row", "λ = %1 nm: Q = %2、光が 1/e に減る時間 %3 ps、強さ %4 %", "λ = %1 nm: Q = %2, energy falls to 1/e in %3 ps, strength %4 %");
    I18n::reg("phx_q_least", "%1 以上", "at least %1");
    I18n::reg("phx_q_flat", "Q 値は、まわりの円を通り抜けて横へ漏れる分だけで、両側の列を増やすと上がります。実際の薄い板では上下にも漏れるので、これより低くなります。「厚みのある板」で作ると、上下への漏れも含む値になります。格子の細かさで 20 % ほど変わることがあります。",
              "Q counts only light leaking sideways through the surrounding circles, so more rows raise it. A real slab also leaks up and down and has a lower Q. Build it as a slab of finite thickness to include that leakage. The mesh can change the value by about 20 %.");
    I18n::reg("phx_q_slab", "Q 値には、横への漏れと、板の上下への漏れの両方が入っています。両側の列を増やしても上がらなくなったら、残りは上下への漏れです。格子の細かさで 30 〜 50 % 変わることがあり、両側の列が少ないほど大きく動きます。a あたりのセルは 14 以上にして、変えても値が保たれるか確かめてください。",
              "Q includes both the light leaking sideways and the light leaking above and below the slab. When more rows no longer raise it, what remains is the leakage up and down. The mesh can change the value by 30 to 50 %, more with few rows. Use at least 14 cells per a and check that the value holds when you change it.");
    I18n::reg("phx_q_note", "強さは、最も強いものとの比です。波源と観測点の位置で変わります。",
              "Strength is relative to the strongest one and depends on where the source and observation points are.");
    I18n::reg("phx_q_pair", "波長がほとんど同じ 2 つは、本来は同じ波長のモードの組が、階段状の円のために分かれたものかもしれません。",
              "Two resonances at almost the same wavelength may be one degenerate pair split by the staircased circles.");
    I18n::reg("phx_q_least_note", "「以上」と付いたものは、計算した時間の中でほとんど減らなかったので、正確な値は分かりません。「全般」タブの最大反復回数を増やして計算すると分かります。", "Values marked \"at least\" hardly decayed in the simulated time, so the exact value is unknown. Increase the maximum iterations in the General tab and run again.");
    I18n::reg("phx_q_none", "ギャップの中に共振が見つかりませんでした。欠陥モードの欄で、この円の半径にモードがあるか確かめてください。", "No resonance was found inside the gap. Check in the defect-mode section that this radius has a mode.");
    I18n::reg("phx_q_nohdf", "この版は HDF5 を読めないので、Q 値を求められません。", "This build cannot read HDF5, so Q cannot be found.");
    I18n::reg("phx_note_bend", "導波路は途中で、四角格子なら 90°、三角格子なら 60° 曲がります。角の円の半径とずらす量を変えると、反射を減らせることがあります。良い値は波長と結晶によって違います。「長さ」は曲がりの前と後のそれぞれの長さです。",
              "The waveguide turns by 90° in a square lattice and by 60° in a triangular one. Changing the radius and shift of the corner circle can reduce reflection. Good values depend on the wavelength and crystal. The length applies to each side of the bend.");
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
    I18n::reg("phx_s_go", "角の円を探す", "Search the corner circle");
    I18n::reg("phx_s_stop", "探すのを中止", "Stop the search");
    I18n::reg("phx_s_use", "一番よい値を使う", "Use the best values");
    I18n::reg("phx_s_from", "狙う波長 [nm] (空 = 全体)", "Target wavelength [nm] (empty = all)");
    I18n::reg("phx_s_range", "狙う波長は、短いほうと長いほうを両方入れてください。", "Enter both the shorter and the longer target wavelength.");
    I18n::reg("phx_s_outside", "狙う波長が、計算する範囲 (%1 〜 %2 nm) の外です。", "The target wavelengths are outside the calculated range (%1 to %2 nm).");
    I18n::reg("phx_s_kernel", "FDTD のカーネル (ofd) が見つかりません。カーネルのパスを設定してください。", "The FDTD kernel (ofd) was not found. Set its path in the kernel settings.");
    I18n::reg("phx_s_nostart", "計算を始められませんでした。", "The calculation could not be started.");
    I18n::reg("phx_s_progress", "%1 / %2 個の候補を計算しました (経過 %3)。", "%1 of %2 candidates calculated (%3 elapsed).");
    I18n::reg("phx_s_stopped", "中止しました。計算できた分だけを比べています。", "Stopped. Only the finished candidates are compared.");
    I18n::reg("phx_s_failed", "%1 個の候補は計算に失敗しました。", "%1 candidates failed.");
    I18n::reg("phx_s_head", "狙う波長 %1 〜 %2 nm での平均 (よく通る順):", "Average over %1 to %2 nm, best first:");
    I18n::reg("phx_s_row", "%1. 半径 %2、ずらす量 %3: 透過 %4 %、反射 %5 % (%6 個の周波数)", "%1. radius %2, shift %3: %4 % transmitted, %5 % reflected (%6 frequencies)");
    I18n::reg("phx_s_plain", "調整なし: 透過 %1 %、反射 %2 % (%3 個の周波数)", "No adjustment: %1 % transmitted, %2 % reflected (%3 frequencies)");
    I18n::reg("phx_s_none", "狙う波長で反射と透過を読めた候補がありません。波長の範囲を変えるか、長さを増やしてください。", "No candidate could be read at the target wavelengths. Change the range or increase the length.");
    I18n::reg("phx_s_tip", "半径 3 通りとずらす量 4 通りの組み合わせを FDTD で計算します。元の形状は変えません。値を使った後は、形状を作り直して計算し、確かめてください。",
              "Runs FDTD for three radii combined with four shifts. The current objects are left alone. After taking the values, build the model again and run it to confirm.");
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

// 1 点で 100 MB を超えることがある。反射と透過には使わない
static void dropFields(const QString &dir)
{
    for (const char *n : { "ofd.out", "time_series_data.h5" }) QFile::remove(QDir(dir).filePath(QLatin1String(n)));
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
    m_bend->addItem(I18n::tr("phx_cavity"));
    connect(m_bend, &QComboBox::currentIndexChanged, this, [this](int i) {
        m_p->optical().phcFdtdBend = i == 1;
        m_p->optical().phcFdtdCavity = i == 2;
        m_p->touch();
    });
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
    auto *both = new QVBoxLayout(m_corner);
    both->setContentsMargins(0, 0, 0, 0);
    row = new QHBoxLayout;
    both->addLayout(row);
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
    row = new QHBoxLayout;
    both->addLayout(row);
    row->addWidget(new QLabel(I18n::tr("phx_s_from"), m_corner));
    const auto wave = [&](const char *name) {
        auto *e = new QLineEdit(m_corner);
        e->setObjectName(QLatin1String(name));
        e->setMaximumWidth(80);
        connect(e, &QLineEdit::editingFinished, this, [this] { if (m_cornerCount) showSearch(); });
        row->addWidget(e);
        return e;
    };
    m_from = wave("phxFrom");
    row->addWidget(new QLabel(QStringLiteral("〜"), m_corner));
    m_to = wave("phxTo");
    const auto button = [&](const char *name, const char *text) {
        auto *b = new QPushButton(I18n::tr(text), m_corner);
        b->setObjectName(QLatin1String(name));
        row->addWidget(b);
        return b;
    };
    m_search = button("phxSearch", "phx_s_go");
    m_search->setToolTip(I18n::tr("phx_s_tip"));
    connect(m_search, &QPushButton::clicked, this, &PhcFdtdPanel::searchCorner);
    m_use = button("phxUse", "phx_s_use");
    m_use->setEnabled(false);
    connect(m_use, &QPushButton::clicked, this, [this] {
        m_p->optical().phcFdtdCornerR = m_best.r;
        m_p->optical().phcFdtdCornerShift = m_best.shift;
        m_p->touch();
    });
    row->addStretch(1);
    m_searchNote = new QLabel(m_corner);
    m_searchNote->setObjectName("phxSearchNote");
    m_searchNote->setWordWrap(true);
    m_searchNote->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_searchNote->hide();
    both->addWidget(m_searchNote);
    m_sweep = new SweepRunner(this);
    connect(m_sweep, &SweepRunner::pointFinished, this, &PhcFdtdPanel::cornerDone);
    connect(m_sweep, &SweepRunner::finished, this, [this](bool) {
        if (m_cornerCount < m_corners.size())            // 中止した計算の途中の分
            for (int i = 0; i < m_corners.size(); ++i) dropFields(QDir(m_searchDir).filePath(SweepRunner::pointDirName(i)));
        showSearch();
    });
    v->addWidget(m_corner);
    m_cavity = new QWidget(this);
    row = new QHBoxLayout(m_cavity);
    row->setContentsMargins(0, 0, 0, 0);
    m_count = new QSpinBox(m_cavity);
    m_count->setObjectName("phxCavityCount");
    m_count->setRange(1, 9);
    m_count->setSingleStep(2);
    m_count->setKeyboardTracking(false);
    connect(m_count, &QSpinBox::valueChanged, this, [this](int x) {
        m_p->optical().phcFdtdCavityCount = x | 1;       // 中央に対して対称になる奇数だけ
        m_p->touch();
    });
    row->addWidget(new QLabel(I18n::tr("phx_cavity_count"), m_cavity));
    row->addWidget(m_count);
    m_cavityShift = new QDoubleSpinBox(m_cavity);
    m_cavityShift->setObjectName("phxCavityShift");
    m_cavityShift->setDecimals(3);
    m_cavityShift->setRange(-0.5, 0.5);
    m_cavityShift->setSingleStep(0.05);
    m_cavityShift->setKeyboardTracking(false);
    connect(m_cavityShift, &QDoubleSpinBox::valueChanged, this, [this](double x) { m_p->optical().phcFdtdCavityShift = x; m_p->touch(); });
    row->addWidget(new QLabel(I18n::tr("phx_cavity_shift"), m_cavity));
    row->addWidget(m_cavityShift);
    row->addStretch(1);
    v->addWidget(m_cavity);
    row = new QHBoxLayout;
    m_build = new QPushButton(I18n::tr("phx_build"), this);
    m_build->setObjectName("phxBuild");
    connect(m_build, &QPushButton::clicked, this, [this] { build(true); });
    row->addWidget(m_build);
    m_read = new QPushButton(I18n::tr("phx_bend_read"), this);
    m_read->setObjectName("phxBendRead");
    connect(m_read, &QPushButton::clicked, this, &PhcFdtdPanel::readBend);
    row->addWidget(m_read);
    m_readQ = new QPushButton(I18n::tr("phx_q_read"), this);
    m_readQ->setObjectName("phxCavityRead");
    connect(m_readQ, &QPushButton::clicked, this, &PhcFdtdPanel::readCavity);
    row->addWidget(m_readQ);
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
    connect(m_p, &Project::loaded, this, [this] { m_status->hide(); m_shape.clear(); m_searchShape.clear(); refresh(); });
    refresh();
}

// 文は導波路の分散の欄と同じ
static QString errorText(PhcScene::Error error, const OpticalOpts &o)
{
    using Error = PhcScene::Error;
    const optics::PhotonicCrystal c{ o.phcLattice, o.phcRoverA, 1.0, 2.0 };
    switch (error) {                               // 文は導波路の分散の欄と同じ
    case Error::Honeycomb:  return I18n::tr("phg_e_honey");
    case Error::Overlap:    return I18n::tr("phg_e_overlap").arg(optics::phcTouchingRadius(o.phcLattice));
    case Error::SameIndex:  return I18n::tr("phg_e_index");
    case Error::Width:
        return I18n::tr("phg_e_width").arg(std::ceil(std::min(1.0, optics::phcMinWidth(c, o.phcLineR)) * 1e3) / 1e3, 0, 'f', 3);
    case Error::Same:       return I18n::tr("phg_e_same");
    case Error::NoSlabMode: return I18n::tr("phx_e_mode");
    case Error::CavityEnd:  return I18n::tr("phx_e_cavity_end");
    case Error::BendSlab:   return I18n::tr("phx_e_bend_slab");
    case Error::BendWidth:  return I18n::tr("phx_e_bend_width");
    case Error::Corner:     return I18n::tr("phx_e_corner");
    case Error::BendShort:  return I18n::tr("phx_e_bend_short");
    case Error::NoGap:      return I18n::tr("phx_e_gap");
    default:                return I18n::tr("phg_e_input");
    }
}

static QString shapeOf(const OpticalOpts &o)
{
    QStringList v;
    for (double x : { double(o.phcLattice), o.phcA_nm, o.phcRoverA, o.phcNCircle, o.phcNBack, o.phcLineR, o.phcLineW, double(o.phcSlabPol), double(o.phcFdtdSlab),
                      double(o.phcFdtdBend), double(o.phcFdtdCavity), o.phcFdtdCavity ? o.phcDefectR : 0.0, double(o.phcFdtdCavityCount), o.phcFdtdCavityShift, o.phcFdtdCornerR, o.phcFdtdCornerShift, double(o.phcFdtdLength), double(o.phcFdtdRows), double(o.phcFdtdCells) }) v << QString::number(x, 'g', 12);
    return v.join(' ');
}

void PhcFdtdPanel::refresh()
{
    const OpticalOpts &o = m_p->optical();
    const QSignalBlocker b1(m_kind), b2(m_pol), b3(m_length), b4(m_rows), b5(m_cells), b6(m_bend), b7(m_cornerR), b8(m_cornerShift), b9(m_count), b10(m_cavityShift);
    m_kind->setCurrentIndex(o.phcFdtdSlab ? 1 : 0);
    m_pol->setCurrentIndex(o.phcSlabPol);
    m_length->setValue(o.phcFdtdLength);
    m_rows->setValue(o.phcFdtdRows);
    m_cells->setValue(o.phcFdtdCells);
    m_bend->setCurrentIndex(o.phcFdtdCavity ? 2 : o.phcFdtdBend ? 1 : 0);
    const bool bend = o.phcFdtdBend && !o.phcFdtdCavity;
    m_read->setVisible(bend);
    m_readQ->setVisible(o.phcFdtdCavity);
    m_corner->setVisible(bend);
    m_cavity->setVisible(o.phcFdtdCavity);
    m_count->setValue(o.phcFdtdCavityCount);
    m_cavityShift->setValue(o.phcFdtdCavityShift);
    m_length->setEnabled(!o.phcFdtdCavity);
    m_cornerR->setValue(o.phcFdtdCornerR);
    m_cornerShift->setValue(o.phcFdtdCornerShift);
    QStringList lines{ o.phcFdtdCavity ? I18n::tr("phx_note_cavity").arg(o.phcDefectR) : I18n::tr("phx_note_flat") };
    if (o.phcFdtdSlab) lines << I18n::tr("phx_note_slab");
    if (bend) lines << I18n::tr("phx_note_bend");
    m_note->setText(lines.join('\n'));
    OpticalOpts plain = o;
    plain.phcFdtdCornerR = plain.phcFdtdCornerShift = 0.0;
    if (m_searchShape != shapeOf(plain)) {               // 探している途中でも、もう今の設定の答えではない
        if (m_sweep->isRunning()) m_sweep->stop();
        m_searchShape.clear();
        m_cornerCount = 0;
        m_searchNote->hide();
        m_use->setEnabled(false);
    }
    if (m_shape != shapeOf(o)) {                         // 別の設定の結果を出したままにしない
        m_bendNote->hide();
        m_plot->hide();
    }
}

bool PhcFdtdPanel::searching() const { return m_sweep->isRunning(); }

void PhcFdtdPanel::searchCorner()
{
    if (m_sweep->isRunning()) {
        m_cornerStopped = true;
        m_sweep->stop();                                 // finished が来て、済んだ分を出す
        return;
    }
    if (m_commit) m_commit();
    OpticalOpts o = m_p->optical();
    o.phcFdtdCornerR = o.phcFdtdCornerShift = 0.0;
    m_searchShape = shapeOf(o);
    m_cornerCount = 0;
    m_cornerStopped = false;
    m_use->setEnabled(false);
    const auto say = [this](const QString &text) {
        m_searchNote->setText(text);
        m_searchNote->show();
    };
    const PhcScene s = phcScene(o);
    if (s.error != PhcScene::Error::None) {              // 理由は「形状を作る」と同じ文
        say(errorText(s.error, o));
        return;
    }
    SweepConfig cfg;
    cfg.run = m_run;
    cfg.run.mode = RunMode::Solver;
    cfg.run.kernel = Kernel::FDTD;
    if (Runner::resolvedSolverPath(cfg.run).isEmpty()) return say(I18n::tr("phx_s_kernel"));
    m_corners = phcCorners(o);
    m_cornerBends = QVector<PhcBend>(m_corners.size());
    m_cornerProbes = s.probes;
    SweepColumn column;
    column.param = SweepParam::PhcCornerR;
    cfg.columns.push_back(column);
    column.param = SweepParam::PhcCornerShift;
    cfg.columns.push_back(column);
    for (const PhcCorner &c : m_corners) cfg.samples.push_back({ c.r, c.shift });
    // 格子が小さく 1 回の並列化は効きにくいので、候補のほうを同時に解く
    if (cfg.run.engine == Engine::CPU && cfg.run.threads > 1) {
        cfg.parallel = std::min(cfg.run.threads, 8);
        cfg.run.threads = 1;
    }
    cfg.baseDir = QDir(Runner::resolveWorkingDir(m_p, cfg.run)).filePath(QStringLiteral("bend_corner"));
    m_searchDir = cfg.baseDir;
    for (int i = 0; i < m_corners.size(); ++i)           // 前回の結果を今回のものとして読まない
        QFile::remove(QDir(cfg.baseDir).filePath(SweepRunner::pointDirName(i) + QStringLiteral("/test.snp")));
    m_clock.start();
    if (!m_sweep->start(*m_p, cfg)) {
        say(m_sweep->busyDir().isEmpty() ? I18n::tr("phx_s_nostart") : I18n::tr("run_dir_busy").arg(QDir::toNativeSeparators(m_sweep->busyDir())));
        return;
    }
    showSearch();
}

void PhcFdtdPanel::cornerDone(int index, const SweepResult &r)
{
    ++m_cornerCount;
    const QDir dir(r.dir);
    TouchstoneData d;
    if (r.ok && index < m_corners.size() && Touchstone::read(dir.filePath(QStringLiteral("test.snp")), &d, nullptr, int(m_cornerProbes.size())))
        m_cornerBends[index] = phcBend(d, m_cornerProbes, m_p->optical().phcA_nm * 1e-9);
    dropFields(r.dir);
    showSearch();
}

void PhcFdtdPanel::showSearch()
{
    const bool running = m_sweep->isRunning();
    m_search->setText(I18n::tr(running ? "phx_s_stop" : "phx_s_go"));
    m_use->setEnabled(false);
    m_searchNote->show();
    const int all = int(m_corners.size());
    const int seconds = int(m_clock.elapsed() / 1000);
    if (running) {
        m_searchNote->setText(I18n::tr("phx_s_progress").arg(m_cornerCount).arg(all).arg(QStringLiteral("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QLatin1Char('0'))));
        return;
    }
    const double a = m_p->optical().phcA_nm;
    const PhcScene s = phcScene(m_p->optical());
    double lo = 2.99792458e17 / s.fHi, hi = 2.99792458e17 / s.fLo;     // 計算した波長 [nm]
    const QString from = m_from->text().trimmed(), to = m_to->text().trimmed();
    if (!from.isEmpty() || !to.isEmpty()) {
        bool ok1 = false, ok2 = false;
        double x = from.toDouble(&ok1), y = to.toDouble(&ok2);
        if (!ok1 || !ok2 || !(x > 0.0) || !(y > 0.0)) return m_searchNote->setText(I18n::tr("phx_s_range"));
        if (x > y) std::swap(x, y);
        if (y < lo || x > hi) return m_searchNote->setText(I18n::tr("phx_s_outside").arg(lo, 0, 'f', 0).arg(hi, 0, 'f', 0));
        lo = std::max(lo, x);
        hi = std::min(hi, y);
    }
    QVector<PhcBendMean> mean;
    int failed = 0;
    for (const PhcBend &b : m_cornerBends) {
        mean.push_back(phcBendMean(b, a / hi * (1.0 - 1e-9), a / lo * (1.0 + 1e-9)));
        if (b.points.isEmpty() && b.dropped == 0) ++failed;
    }
    failed -= all - m_cornerCount;                       // 中止で始めなかった分は失敗ではない
    const QVector<int> order = phcRank(mean);
    const auto percent = [](double x) { return QString::number(std::min(100.0, 100.0 * x), 'f', 0); };
    QStringList lines;
    if (m_cornerStopped) lines << I18n::tr("phx_s_stopped");
    if (failed > 0) lines << I18n::tr("phx_s_failed").arg(failed);
    if (order.isEmpty()) {
        lines << I18n::tr("phx_s_none");
    } else {
        lines << I18n::tr("phx_s_head").arg(lo, 0, 'f', 0).arg(hi, 0, 'f', 0);
        for (int i = 0; i < std::min(5, int(order.size())); ++i) {
            const PhcCorner &c = m_corners[order[i]];
            const PhcBendMean &m = mean[order[i]];
            lines << I18n::tr("phx_s_row").arg(i + 1).arg(c.r).arg(c.shift).arg(percent(m.transmission), percent(m.reflection)).arg(m.count);
        }
        if (mean[0].count) lines << I18n::tr("phx_s_plain").arg(percent(mean[0].transmission), percent(mean[0].reflection)).arg(mean[0].count);
        m_best = m_corners[order.first()];
        m_use->setEnabled(true);
    }
    m_searchNote->setText(lines.join('\n'));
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

void PhcFdtdPanel::readCavity()
{
    if (m_commit) m_commit();
    m_plot->hide();
    m_shape = shapeOf(m_p->optical());
    const auto say = [this](const QString &text) {
        m_bendNote->setText(text);
        m_bendNote->show();
    };
    if (!H5Reader::available()) return say(I18n::tr("phx_q_nohdf"));
    if (!matchesPhcScene(*m_p, phcScene(m_p->optical()))) return say(I18n::tr("phx_f_shape"));
    const QFileInfo file(QDir(Runner::resolveWorkingDir(m_p, RunConfig{})).filePath(QStringLiteral("time_series_data.h5")));
    if (!file.exists()) return say(I18n::tr("phx_f_none"));
    const QString path = file.filePath();
    const auto get = [&path](const char *name) {
        QVector<double> v;
        QVector<qlonglong> dims;
        if (!H5Reader::isHdf5(path) || !H5Reader::readAll(path, QStringLiteral("/metadata/") + QLatin1String(name), v, dims)) v.clear();
        return v;
    };
    const GeneralOpts &g = m_p->general();
    const auto same = [](double x, double y) { return std::fabs(x - y) <= 1e-4 * std::fabs(y); };
    const int points = int(m_p->probes().size());
    const QVector<double> n = get("NPoint"), f = get("Freq1"), dt = get("Dt"), steps = get("Ntime");
    QVector<double> v;
    if (n.size() == 1 && n[0] == points && f.size() == g.f1div + 1 && same(f.first(), g.f1min) && same(f.last(), g.f1max) && dt.size() == 1 && dt[0] > 0.0 && steps.size() == 1)
        v = get("VPoint");
    const qsizetype length = v.size() / std::max(1, points);
    if (v.isEmpty() || length * points != v.size() || length != qsizetype(g.maxiter) + 1) return say(I18n::tr("phx_f_other").arg(file.fileName()));
    // 途中で止まった計算では、残りは 0 のまま
    const qsizetype used = std::clamp(qsizetype(steps[0]), qsizetype(0), length);
    std::vector<std::vector<double>> wave;
    for (int i = 0; i < points; ++i) wave.emplace_back(v.begin() + i * length, v.begin() + i * length + used);
    // 波源のパルス (a/c の 7 倍ほど) が終わり、ギャップの外の光が逃げるのを待ってから使う
    const double c0 = 2.99792458e8;
    const std::vector<optics::RingMode> modes = optics::ringdown(wave, dt[0], g.f1min, g.f1max, 30.0 * m_p->optical().phcA_nm * 1e-9 / c0);
    if (modes.empty()) return say(I18n::tr("phx_q_none"));
    QStringList lines{ I18n::tr("phx_q_head").arg(QLocale().toString(file.lastModified(), QLocale::ShortFormat)) };
    bool pair = false, least = false;
    for (size_t i = modes.size(); i-- > 0;) {            // 波長の昇順
        const optics::RingMode &m = modes[i];
        const auto bound = [&m](const QString &x) { return m.atLeast ? I18n::tr("phx_q_least").arg(x) : x; };
        lines << I18n::tr("phx_q_row").arg(QString::number(c0 / m.freq * 1e9, 'f', 1), bound(QLocale().toString(m.q < 1000.0 ? std::round(m.q) : 10.0 * std::round(0.1 * m.q), 'f', 0)),
                                           bound(QString::number(m.q / (2.0 * 3.14159265358979323846 * m.freq) * 1e12, 'g', 3)), QString::number(100.0 * m.amplitude, 'f', 0));
        least = least || m.atLeast;
        pair = pair || (i > 0 && m.freq - modes[i - 1].freq < 0.01 * m.freq);
    }
    lines << I18n::tr(m_p->optical().phcFdtdSlab ? "phx_q_slab" : "phx_q_flat") + ' ' + I18n::tr("phx_q_note");
    if (pair) lines << I18n::tr("phx_q_pair");
    if (least) lines << I18n::tr("phx_q_least_note");
    if (QFileInfo(m_p->filePath()).lastModified() > file.lastModified()) lines << I18n::tr("phx_f_old");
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
    if (s.error != Error::None) return say(errorText(s.error, o));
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
                       I18n::tr(o.phcFdtdCavity ? "phx_cavity_next" : o.phcFdtdBend ? "phx_bend_next" : "phx_probes"), I18n::tr(o.phcFdtdSlab ? "phx_approx" : "phx_stair") };
    if (s.cells() > 2000000 || double(s.cells()) * s.steps > 1.5e10) lines << I18n::tr("phx_heavy");
    say(lines.join('\n'));
}
