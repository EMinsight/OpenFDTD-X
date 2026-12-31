// SourceMotionBox.cpp — 音源の動きの設定
#include "SourceMotionBox.h"

#include "../I18n.h"
#include "../acoustics/core/MovingSource.h"
#include "../core/Project.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace ofd {

namespace {
typedef AcousticOpts::ImageSource::Motion Motion;

void registerTexts()
{
    static bool done = false;
    if (done) return;
    done = true;
    I18n::reg("smot_still", "動かさない", "Still");
    I18n::reg("smot_around", "受音点のまわりを回る", "Circle around the receiver");
    I18n::reg("smot_swing", "正面を通って左右を往復", "Swing from side to side through the front");
    I18n::reg("smot_points", "点を順に通る", "Pass through points");
    I18n::reg("smot_tip", "1 番目の音源を動かしながら鳴らします。書き出しだけに効き、RIR の計算は変わりません。",
              "Plays the first source while it moves. This affects the rendering only, not the computed RIR.");
    I18n::reg("smot_radius", "距離", "Distance");
    I18n::reg("smot_period", "1 周・1 往復", "Period");
    I18n::reg("smot_height", "高さの差", "Height offset");
    I18n::reg("smot_height_tip", "受音点より上が正", "Positive is above the receiver");
    I18n::reg("smot_cw", "時計回り", "Clockwise");
    I18n::reg("smot_cw_tip", "上から見て", "Seen from above");
    I18n::reg("smot_note_front",
              "正面から動き始めます。「1 番目の音源を向く」のときの正面は、音源を置いた位置の方向です。",
              "Starts at the front. With \"towards the first source\", the front is the direction of the "
              "source's own position.");
    I18n::reg("smot_faces", "音源をいつも受音点に向ける", "Keep the source facing the receiver");
    I18n::reg("smot_faces_tip", "指向性のある音源だけに効きます。外すと、音源の向きは動いても変わりません。",
              "Matters only for a directional source. When off, the source keeps its own direction while it moves.");
    I18n::reg("smot_turn", "頭を左右に振る", "Turn the head from side to side");
    I18n::reg("smot_turn_tip", "正面から始めて、左、右の順に振ります。音源が止まっていても使えます。モノラルでは変わりません。",
              "Starts at the front and turns left, then right. Works with a still source too. Makes no difference in mono.");
    I18n::reg("smot_turn_angle", "片側", "Each side");
    I18n::reg("smot_turn_period", "1 往復", "Period");
    I18n::reg("smot_done_turn",
              "頭の動き: 直接音と 2 回までの反射は、その瞬間の頭の向きで計算しました。残りの響きは、向きと位置の違う %1 通りの響きをつないだ近似です。",
              "Head motion: the direct sound and up to two reflections use the direction of the head at each moment. The remaining "
              "reverberation is an approximation that blends %1 responses for different directions and positions.");
    I18n::reg("smot_note_points",
              "1 行に 1 点、時刻 [s] と x y z [m] を書きます。間はまっすぐ動き、最後の点で止まります。",
              "One point per line: time [s] and x y z [m]. The source moves in straight lines and stops at the last point.");
    I18n::reg("smot_line", "%1 行目を読めません。数を 4 つ書いてください (時刻は 0 以上で、前の行より後)。",
              "Line %1 cannot be read. Write four numbers. The time must be 0 or later, and after the line before.");
    I18n::reg("smot_none", "音源が通る点を入れてください。", "Enter the points the source passes through.");
    I18n::reg("smot_e_room", "音源が %1 s で室の外に出ます。動きの設定を直してください。",
              "The source leaves the room at %1 s. Change the motion.");
    I18n::reg("smot_e_head", "音源が %1 s で頭の中に入ります。頭の中心から 9.2 cm より離してください。",
              "The source enters the head at %1 s. Keep it more than 9.2 cm from the centre of the head.");
    I18n::reg("smot_e_fast", "音源の動きが %1 s で速すぎます (毎秒 %2 m まで)。",
              "The source moves too fast at %1 s (up to %2 m per second).");
    I18n::reg("smot_done",
              "動く音源: 最も近い所で %1 cm、最も速い所で毎秒 %2 m。直接音と 2 回までの反射は音源と一緒に動き、"
              "音の高さも変わります。残りの響きは、止まった %3 点の響きをつないだ近似です。",
              "Moving source: %1 cm at the nearest, %2 m/s at the fastest. The direct sound and up to two reflections follow "
              "the source, including the change of pitch. The remaining reverberation is an approximation that blends "
              "the responses of %3 fixed points.");
}

QString line(const Motion::Point &q)
{
    return QStringLiteral("%1 %2 %3 %4").arg(q.t_s, 0, 'g', 12).arg(q.pos[0], 0, 'g', 12).arg(q.pos[1], 0, 'g', 12).arg(q.pos[2], 0, 'g', 12);
}

// 読めない行があれば、その番号 (1 起点)
int parse(const QString &text, QVector<Motion::Point> *out)
{
    out->clear();
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (int i = 0; i < lines.size(); ++i) {
        if (lines[i].trimmed().isEmpty()) continue;
        const QStringList w = lines[i].split(QRegularExpression(QStringLiteral("[\\s,]+")), Qt::SkipEmptyParts);
        if (w.size() != 4) return i + 1;
        double v[4];
        for (int k = 0; k < 4; ++k) {
            bool ok = false;
            v[k] = w[k].toDouble(&ok);
            if (!ok || !std::isfinite(v[k])) return i + 1;
        }
        if (v[0] < 0.0 || (!out->isEmpty() && v[0] <= out->last().t_s)) return i + 1;
        out->append(Motion::Point{ v[0], { v[1], v[2], v[3] } });
    }
    return 0;
}
} // namespace

SourceMotionBox::SourceMotionBox(Project *project, QWidget *parent) : QWidget(parent), m_p(project)
{
    registerTexts();
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    m_kind = new QComboBox(this);
    m_kind->setObjectName(QStringLiteral("motionKind"));
    m_kind->addItems({ I18n::tr("smot_still"), I18n::tr("smot_around"), I18n::tr("smot_swing"), I18n::tr("smot_points") });
    m_kind->setToolTip(I18n::tr("smot_tip"));
    v->addWidget(m_kind);

    m_circle = new QWidget(this);
    auto *h = new QHBoxLayout(m_circle);
    h->setContentsMargins(0, 0, 0, 0);
    const auto spinIn = [&](QWidget *box, QHBoxLayout *row, const char *name, const char *label, double lo, double hi, double step, const char *unit) {
        row->addWidget(new QLabel(I18n::tr(label), box));
        auto *s = new QDoubleSpinBox(box);
        s->setObjectName(QString::fromLatin1(name));
        s->setDecimals(2);
        s->setRange(lo, hi);
        s->setSingleStep(step);
        s->setSuffix(QString::fromLatin1(unit));
        s->setKeyboardTracking(false);
        row->addWidget(s);
        connect(s, &QDoubleSpinBox::valueChanged, this, [this] { apply(); });
        return s;
    };
    m_radius = spinIn(m_circle, h, "motionRadius", "smot_radius", 0.01, 100.0, 0.05, " m");
    m_period = spinIn(m_circle, h, "motionPeriod", "smot_period", 0.1, 3600.0, 1.0, " s");
    m_height = spinIn(m_circle, h, "motionHeight", "smot_height", -100.0, 100.0, 0.05, " m");
    m_height->setToolTip(I18n::tr("smot_height_tip"));
    m_clockwise = new QCheckBox(I18n::tr("smot_cw"), m_circle);
    m_clockwise->setObjectName(QStringLiteral("motionClockwise"));
    m_clockwise->setToolTip(I18n::tr("smot_cw_tip"));
    connect(m_clockwise, &QCheckBox::toggled, this, [this] { apply(); });
    h->addWidget(m_clockwise);
    h->addStretch(1);
    v->addWidget(m_circle);

    m_points = new QPlainTextEdit(this);
    m_points->setObjectName(QStringLiteral("motionPoints"));
    m_points->setPlaceholderText(QStringLiteral("0  1.0 2.0 1.2\n3  2.0 2.0 1.2"));
    m_points->setFixedHeight(m_points->fontMetrics().lineSpacing() * 5 + 12);
    connect(m_points, &QPlainTextEdit::textChanged, this, [this] { apply(); });
    v->addWidget(m_points);

    m_faces = new QCheckBox(I18n::tr("smot_faces"), this);
    m_faces->setObjectName(QStringLiteral("motionFaces"));
    m_faces->setToolTip(I18n::tr("smot_faces_tip"));
    connect(m_faces, &QCheckBox::toggled, this, [this] { apply(); });
    v->addWidget(m_faces);

    m_note = new QLabel(this);
    m_note->setObjectName(QStringLiteral("motionNote"));
    m_note->setWordWrap(true);
    m_note->setStyleSheet(QStringLiteral("color:#7A7A7A; font-size:11px;"));
    v->addWidget(m_note);

    auto *headRow = new QWidget(this);
    auto *hr = new QHBoxLayout(headRow);
    hr->setContentsMargins(0, 0, 0, 0);
    m_turn = new QCheckBox(I18n::tr("smot_turn"), headRow);
    m_turn->setObjectName(QStringLiteral("motionTurn"));
    m_turn->setToolTip(I18n::tr("smot_turn_tip"));
    connect(m_turn, &QCheckBox::toggled, this, [this] { apply(); });
    hr->addWidget(m_turn);
    m_turnAngle = spinIn(headRow, hr, "motionTurnAngle", "smot_turn_angle", 0.0, 180.0, 5.0, " deg");
    m_turnPeriod = spinIn(headRow, hr, "motionTurnPeriod", "smot_turn_period", 0.5, 3600.0, 0.5, " s");
    m_turnAngle->setSuffix(QStringLiteral("°"));
    hr->addStretch(1);
    v->addWidget(headRow);
    connect(m_kind, &QComboBox::currentIndexChanged, this, [this] { apply(); });
    connect(m_p, &Project::changed, this, [this] { refresh(); });
    connect(m_p, &Project::loaded, this, [this] { refresh(); });
    refresh();
}

void SourceMotionBox::show(int kind)
{
    m_circle->setVisible(kind == Motion::Around || kind == Motion::Swing);
    m_clockwise->setVisible(kind == Motion::Around);
    m_points->setVisible(kind == Motion::Points);
    m_faces->setVisible(kind != Motion::Still);
    m_turnAngle->setEnabled(m_turn->isChecked());
    m_turnPeriod->setEnabled(m_turn->isChecked());
    m_note->setVisible(kind != Motion::Still);
    m_note->setText(kind != Motion::Points ? I18n::tr("smot_note_front")
                    : m_badLine > 0        ? I18n::tr("smot_line").arg(m_badLine) : I18n::tr("smot_note_points"));
}

void SourceMotionBox::refresh()
{
    if (m_updating) return;
    m_updating = true;
    const Motion &m = m_p->acoustic().imageSource.motion;
    m_kind->setCurrentIndex(m.kind);
    m_radius->setValue(m.radius_m);
    m_period->setValue(m.period_s);
    m_height->setValue(m.height_m);
    m_clockwise->setChecked(m.clockwise);
    m_faces->setChecked(m.facesListener);
    m_turn->setChecked(m.headTurns);
    m_turnAngle->setValue(m.turn_deg);
    m_turnPeriod->setValue(m.turnPeriod_s);
    // 打ちかけの行を消さないよう、点が変わったときだけ書き直す
    QVector<Motion::Point> now;
    if (parse(m_points->toPlainText(), &now) == 0 ? !(now == m.points) : m_badLine == 0) {
        QStringList s;
        for (const Motion::Point &q : m.points) s << line(q);
        m_points->setPlainText(s.join(QLatin1Char('\n')));
        m_badLine = 0;
    }
    show(m.kind);
    m_updating = false;
}

void SourceMotionBox::apply()
{
    if (m_updating) return;
    Motion &m = m_p->acoustic().imageSource.motion;
    Motion to = m;
    to.kind = m_kind->currentIndex();
    // 表示の桁より細かい値がファイルにあるときは、触っていない限り書き換えない
    const auto take = [](const QDoubleSpinBox *s, double *v) { if (std::fabs(s->value() - *v) > 0.0051) *v = s->value(); };
    take(m_radius, &to.radius_m);
    take(m_period, &to.period_s);
    take(m_height, &to.height_m);
    to.clockwise = m_clockwise->isChecked();
    to.facesListener = m_faces->isChecked();
    to.headTurns = m_turn->isChecked();
    take(m_turnAngle, &to.turn_deg);
    take(m_turnPeriod, &to.turnPeriod_s);
    QVector<Motion::Point> read;
    m_badLine = parse(m_points->toPlainText(), &read);
    if (m_badLine == 0) to.points = read;
    show(to.kind);
    if (to == m) return;
    m = to;
    m_p->touch();
}

QString SourceMotionBox::problem() const
{
    const Motion &m = m_p->acoustic().imageSource.motion;
    if (m.kind != Motion::Points) return QString();
    if (m_badLine > 0) return I18n::tr("smot_line").arg(m_badLine);
    return m.points.isEmpty() ? I18n::tr("smot_none") : QString();
}

QString SourceMotionBox::problemText(const acoustics::MotionCheck &m)
{
    const QString t = QString::number(m.seconds, 'f', 2);
    switch (m.problem) {
    case acoustics::MotionProblem::OutsideRoom: return I18n::tr("smot_e_room").arg(t);
    case acoustics::MotionProblem::InsideHead:  return I18n::tr("smot_e_head").arg(t);
    case acoustics::MotionProblem::TooFast:     return I18n::tr("smot_e_fast").arg(t).arg(acoustics::kFastestSource);
    case acoustics::MotionProblem::NotFinite:   return I18n::tr("smot_none");
    case acoustics::MotionProblem::None:        break;
    }
    return QString();
}

QString SourceMotionBox::resultText(const acoustics::MotionCheck &m, int tailPoints, bool headTurns)
{
    const QString head = headTurns ? I18n::tr("smot_done_turn").arg(tailPoints) : QString();
    if (headTurns && m.fastest <= 0.0) return head;
    return (headTurns ? head + QLatin1Char('\n') : QString()) + I18n::tr("smot_done").arg(QString::number(100.0 * m.nearest, 'f', 1), QString::number(m.fastest, 'f', 2)).arg(tailPoints);
}

} // namespace ofd
