// test_tab_inputs_saved.cpp — 屋外騒音・超音波・車室の各タブの入力が .ofdx に残り、開き直すと画面が元に戻ること。
// 欄の一覧は書かず、画面にある入力を全部変えて比べる (登録し忘れた欄があれば落ちる)。
#include "I18n.h"
#include "core/Project.h"
#include "io/OfdIO.h"
#include "tabs/CabinAcousticsTab.h"
#include "tabs/OutdoorNoiseTab.h"
#include "tabs/UltrasoundTab.h"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <algorithm>
#include <cstdio>

using namespace ofd;

static int fails = 0;
static void check(bool ok, const QString &what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", qPrintable(what));
    if (!ok) ++fails;
}

static QByteArray ofdx(const Project &p) { return OfdxIO::serialize(p, QString()); }
static QJsonObject saved(const Project &p, const char *key)
{
    return QJsonDocument::fromJson(ofdx(p)).object().value("acoustic").toObject().value(QLatin1String(key)).toObject();
}

// 重ねたページは、表に出すと子の並びが変わるので、ページの番号順にそろえる
template <class W> static QList<W *> all(const QWidget &w)
{
    const auto page = [](const QWidget *x) {
        for (; x && x->parentWidget(); x = x->parentWidget())
            if (auto *s = qobject_cast<QStackedWidget *>(x->parentWidget())) return s->indexOf(const_cast<QWidget *>(x)) + 100 * (s->objectName() == "us_out");
        return -1;
    };
    QList<W *> l = w.findChildren<W *>();
    std::stable_sort(l.begin(), l.end(), [&](W *a, W *b) { return page(a) < page(b); });
    return l;
}

static QList<QLineEdit *> edits(const QWidget &w)
{
    QList<QLineEdit *> l;
    for (auto *e : all<QLineEdit>(w)) if (!qobject_cast<QAbstractSpinBox *>(e->parentWidget()) && !e->isReadOnly()) l << e;
    return l;
}

// 画面に見えているもの全部 (入力と計算結果)
static QStringList screen(const QWidget &w)
{
    QStringList s;
    for (auto *e : edits(w)) s << e->text() + (e->isEnabled() ? "" : " (off)");
    for (auto *x : all<QDoubleSpinBox>(w)) s << x->text();
    for (auto *c : all<QComboBox>(w)) s << c->currentText();
    for (auto *c : all<QCheckBox>(w)) s << c->text() + QString::number(c->isChecked());
    for (auto *l : all<QLabel>(w)) s << (l->isVisibleTo(&w) ? l->text() : QStringLiteral("(hidden)"));
    for (auto *t : all<QTableWidget>(w)) {
        s << QString("row %1").arg(t->currentRow());
        for (int r = 0; r < t->rowCount(); ++r)
            for (int c = 0; c < t->columnCount(); ++c)
                if (auto *it = t->item(r, c)) s << it->text() + QString::number(it->checkState());
    }
    return s;
}

static bool same(QStringList a, QStringList b)
{
    int shown = 0;
    for (int i = 0; i < a.size() && i < b.size(); ++i)
        if (a[i] != b[i] && ++shown <= 12) std::printf("  [%s] / [%s]\n", qPrintable(a[i]), qPrintable(b[i]));
    // ラベルは重なりの順で並びが変わりうるので、最後は中身で比べる
    std::sort(a.begin(), a.end());
    std::sort(b.begin(), b.end());
    return a == b;
}

static QString other(const QString &text)
{
    bool ok = false;
    const double v = text.toDouble(&ok);
    return ok ? QString::number(v * 0.9 + 0.013, 'g', 6) : text.isEmpty() ? QStringLiteral("61") : QStringLiteral("70 68 66 64 62 60 58 56");
}

// key = acoustic の下の名前、kind = 用途・対象を選ぶコンボの先頭の項目、skip = 残さないと決めた欄の文字
template <class Tab>
static void tab(const char *key, const QString &kind, const QStringList &skip, const QString &path)
{
    const QString name = QString::fromLatin1(key) + ": ";
    Project p;
    const QByteArray blank = ofdx(p);
    Tab t(&p);
    const QStringList first = screen(t);
    check(ofdx(p) == blank && !p.isModified(), name + "an untouched tab writes nothing");
    QComboBox *use = nullptr;
    for (auto *c : all<QComboBox>(t)) if (c->itemText(0) == kind) use = c;
    check(use != nullptr, name + "the kind selector is there");
    if (!use) return;

    // 1 つずつ変える。どれも保存する中身に現れること
    int n = 0, silent = 0;
    QByteArray last = ofdx(p);
    const auto done = [&](const QString &what) {
        ++n;
        const QByteArray now = ofdx(p);
        if (now == last) { ++silent; std::printf("  not saved: %s\n", qPrintable(what)); }
        last = now;
    };
    for (auto *e : edits(t)) {
        if (skip.contains(e->text())) continue;
        e->setText(other(e->text()));
        done(e->objectName() + " " + e->text());
    }
    check(p.isModified(), name + "editing marks the project modified");
    for (auto *x : all<QDoubleSpinBox>(t)) { x->setValue(x->value() * 0.9 + 0.03); done(x->objectName()); }
    for (auto *c : all<QComboBox>(t)) {
        if (c == use || c->count() < 2) continue;
        c->setCurrentIndex((c->currentIndex() + 1) % c->count());
        done(c->currentText());
    }
    QCheckBox *slow = t.template findChild<QCheckBox *>("cfr_panel");   // 入れると 1 回の計算が重いので、最後に
    for (auto *c : all<QCheckBox>(t)) {
        if (c == slow || skip.contains(c->text())) continue;
        c->toggle();
        done(c->text());
    }
    // 用途・対象ごとに、表と画面を変えて開き直す
    bool same_ = true;
    for (int k = 0; k < use->count(); ++k) {
        use->setCurrentIndex(k);
        if (k) done(use->currentText());
        for (auto *w : all<QTableWidget>(t)) {
            if (w->editTriggers() == QAbstractItemView::NoEditTriggers) {
                if (w->selectionMode() == QAbstractItemView::NoSelection || w->currentRow() < 0 || w->rowCount() < 2) continue;
                w->selectRow((w->currentRow() + 1) % w->rowCount());
                done(QString("row %1").arg(w->currentRow()));
                continue;
            }
            for (int r = 0; r < w->rowCount(); ++r)
                for (int c = 0; c < w->columnCount(); ++c) {
                    QTableWidgetItem *it = w->item(r, c);
                    if (!it) continue;
                    if (it->flags() & Qt::ItemIsUserCheckable && it->data(Qt::CheckStateRole).isValid()) it->setCheckState(it->checkState() == Qt::Checked ? Qt::Unchecked : Qt::Checked);
                    else if (it->flags() & Qt::ItemIsEditable) it->setText(c == 1 && it->text().toDouble() == 0.0 ? it->text() + " 2" : other(it->text()));
                    else continue;
                    done(QString("cell %1,%2 %3").arg(r).arg(c).arg(it->text()));
                }
        }
        if (slow && k == use->count() - 1) { slow->toggle(); done(slow->text()); }
        const QStringList now = screen(t);
        Project q;
        Tab u(&q);
        const bool io = p.save(path) && q.load(path);
        same_ = io && !q.isModified() && same(now, screen(u)) && now != first && same_;
        // ほかのプロジェクトを開いた画面に、前の入力が混ざらない
        q.clear();
        emit q.loaded();
        same_ = same(first, screen(u)) && ofdx(q) == blank && same_;
    }
    check(n > 40 && silent == 0, name + QString("every one of the %1 inputs is kept").arg(n));
    check(same_, name + "reopened, inputs and results are the same for every kind, and a new project starts from the defaults");
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTemporaryDir dir;
    const QString path = dir.filePath("a.ofd");
    tab<OutdoorNoiseTab>("outdoor_noise", I18n::tr("onz_sc_road"), {}, path);
    tab<UltrasoundTab>("ultrasound", I18n::tr("us_app_medical"), {}, path);
    tab<CabinAcousticsTab>("cabin", I18n::tr("cab_veh_car"), { "cabin_interior.step", I18n::tr("tpp_a") }, path);

    // ── 屋外騒音 ──
    {
        Project p;
        OutdoorNoiseTab t(&p);
        const QByteArray blank = ofdx(p);
        auto *level = t.findChild<QLineEdit *>("onz_ref_level");
        auto *type = t.findChild<QComboBox *>("onz_src_type");
        level->setText("82.5");
        check(saved(p, "outdoor_noise") == QJsonObject{ { "reference", QJsonObject{ { "level_dBA", "82.5" } } } }, "one changed field is the only one written");
        // 計算で決めている間に保存しても、利用者が入れた基準レベルが残る
        type->setCurrentIndex(2);
        t.findChild<QLineEdit *>("onz_gr_g")->setText("0.6");      // ほかの欄を変えると、全部を集め直す
        check(!level->isEnabled() && level->text() != "82.5" && saved(p, "outdoor_noise")["reference"].toObject()["level_dBA"] == "82.5", "the level typed in is kept while another one is calculated");
        Project q;
        OutdoorNoiseTab u(&q);
        check(p.save(path) && q.load(path) && !u.findChild<QLineEdit *>("onz_ref_level")->isEnabled(), "saved and loaded");
        u.findChild<QComboBox *>("onz_src_type")->setCurrentIndex(0);
        check(u.findChild<QLineEdit *>("onz_ref_level")->text() == "82.5", "and comes back with a source that uses it");
        type->setCurrentIndex(0);
        level->setText("75");
        t.findChild<QLineEdit *>("onz_gr_g")->setText("0.5");
        check(ofdx(p) == blank, "changed back, the file is as before");
        // 知らないキーと読めない値は、ほかの欄を変えても残る
        q.acoustic().outdoorNoise = QJsonObject{ { "later", 1 }, { "judge", QJsonObject{ { "area", "X" } } } };
        emit q.loaded();
        u.findChild<QLineEdit *>("onz_gr_g")->setText("0.7");
        const QJsonObject s = saved(q, "outdoor_noise");
        check(s["later"] == 1 && s["judge"].toObject()["area"] == "X" && s["propagation"].toObject()["ground_factor"] == "0.7", "values of a later version are not lost");
    }
    // ── 車室: 対象を切り替えて戻しても、入れたレベルが残る ──
    {
        Project p;
        CabinAcousticsTab t(&p);
        QTableWidget *noise = nullptr;
        for (auto *w : t.findChildren<QTableWidget *>()) if (w->item(0, 1) && w->item(0, 1)->text() == "62.0") noise = w;
        QComboBox *use = nullptr;
        for (auto *c : t.findChildren<QComboBox *>()) if (c->itemText(0) == I18n::tr("cab_veh_car")) use = c;
        check(noise && use, "the cabin noise table is there");
        if (noise && use) {
            noise->item(0, 1)->setText("71.5");
            use->setCurrentIndex(2);
            check(noise->rowCount() == 3 && noise->item(0, 1)->text() == "68.0", "another vehicle has its own levels");
            use->setCurrentIndex(0);
            check(noise->item(0, 1)->text() == "71.5", "and the edited level is there again");
        }
    }
    // ── 超音波: HIFU は非線形が既定で入る。外した設定も残る ──
    {
        Project p;
        UltrasoundTab t(&p);
        const auto find = [](UltrasoundTab &x, const char *key) -> QCheckBox * {
            for (auto *c : x.findChildren<QCheckBox *>()) if (c->text() == I18n::tr(key)) return c;
            return nullptr;
        };
        for (auto *c : t.findChildren<QComboBox *>()) if (c->itemText(0) == I18n::tr("us_app_medical")) c->setCurrentIndex(1);
        Project q;
        UltrasoundTab u(&q);
        const bool on = find(t, "us_nonlinear")->isChecked() && p.save(path) && q.load(path) && find(u, "us_nonlinear")->isChecked();
        find(t, "us_nonlinear")->setChecked(false);
        check(on && p.save(path) && q.load(path) && !find(u, "us_nonlinear")->isChecked(), "non-linear on and off both come back for HIFU");
    }
    std::printf("%d failures\n", fails);
    return fails ? 1 : 0;
}
