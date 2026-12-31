// test_soundproof_saved.cpp — 遮音タブの入力が .ofdx に残り、開き直すと画面が元に戻ること。
// 欄の一覧は書かず、画面にある入力を全部変えて比べる (登録し忘れた欄があれば落ちる)。
#include "../src/I18n.h"
#include "../src/core/Project.h"
#include "../src/io/OfdIO.h"
#include "../src/tabs/ImpactRatingPanel.h"
#include "../src/tabs/SoundproofTab.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <cstdio>

using namespace ofd;

static int checks = 0, fails = 0;
static void check(bool ok, const char *what)
{
    ++checks;
    if (!ok) { ++fails; std::printf("FAIL: %s\n", what); }
}

static QByteArray ofdx(const Project &p) { return OfdxIO::serialize(p, QString()); }
static QJsonObject acoustic(const Project &p)
{
    return QJsonDocument::fromJson(ofdx(p)).object().value("acoustic").toObject();
}
static QStackedWidget *pages(SoundproofTab &t) { return t.findChild<QStackedWidget *>(); }

// 画面に見えているもの全部 (入力と計算結果)。開いているページで子の並びが変わるので、ページ順に集める
static QStringList screen(SoundproofTab &tab)
{
    QStringList s{ QString::number(pages(tab)->currentIndex()) };
    for (int page = 0; page < pages(tab)->count(); ++page) {
        QWidget *w = pages(tab)->widget(page);
        for (auto *e : w->findChildren<QLineEdit *>()) s << e->text() + (e->isEnabled() ? "" : " (off)");
        for (auto *c : w->findChildren<QComboBox *>()) s << QString::number(c->currentIndex());
        for (auto *c : w->findChildren<QCheckBox *>()) s << QString::number(c->isChecked());
        for (auto *l : w->findChildren<QLabel *>()) s << (l->isVisibleTo(w) ? l->text() : QStringLiteral("(hidden)"));
        for (auto *t : w->findChildren<QTableWidget *>())
            for (int r = 0; r < t->rowCount(); ++r)
                for (int c = 0; c < t->columnCount(); ++c)
                    if (auto *it = t->item(r, c)) s << it->text() + QString::number(it->checkState());
    }
    return s;
}

static bool same(const QStringList &a, const QStringList &b)
{
    for (int i = 0; i < a.size() && i < b.size(); ++i)
        if (a[i] != b[i]) std::printf("  [%s] / [%s]\n", qPrintable(a[i]), qPrintable(b[i]));
    return a == b;
}

static QString other(const QString &text)
{
    bool ok = false;
    const double v = text.toDouble(&ok);
    if (ok) return QString::number(v * 1.5 + 0.01, 'g', 6);
    return text.isEmpty() || text == QStringLiteral("—") ? QStringLiteral("61") : text + " 2";
}

// 入力を全部、既定と違う値にする。変えるたびに保存する中身が変わることも確かめる
static void changeAll(SoundproofTab &tab, Project &p)
{
    QStackedWidget *w = pages(tab);
    int silent = 0, n = 0;
    QJsonObject last = p.acoustic().soundproof;
    auto done = [&](const QString &what) {
        ++n;
        if (p.acoustic().soundproof == last) { ++silent; std::printf("  not saved: %s\n", qPrintable(what)); }
        last = p.acoustic().soundproof;
    };
    for (auto *e : w->findChildren<QLineEdit *>()) { e->setText(other(e->text())); done("edit " + e->text()); }
    for (auto *c : w->findChildren<QComboBox *>()) {
        c->setCurrentIndex((c->currentIndex() + 1) % c->count());
        done("combo " + c->currentText());
    }
    for (auto *c : w->findChildren<QCheckBox *>()) { c->toggle(); done("check " + c->text()); }
    for (auto *t : w->findChildren<QTableWidget *>()) {
        if (t->editTriggers() == QAbstractItemView::NoEditTriggers) continue;
        for (int r = 0; r < t->rowCount(); ++r)
            for (int c = 0; c < t->columnCount(); ++c) {
                QTableWidgetItem *it = t->item(r, c);
                if (!it) continue;
                const bool box = it->flags() & Qt::ItemIsUserCheckable && it->data(Qt::CheckStateRole).isValid();
                if (box && t->item(r, 1) && t->item(r, 1)->text() == I18n::tr("sp_add_layer")) continue;   // 飾りの行
                if (box) it->setCheckState(it->checkState() == Qt::Checked ? Qt::Unchecked : Qt::Checked);
                else if (it->flags() & Qt::ItemIsEditable) it->setText(other(it->text()));
                else continue;
                done(QString("cell %1,%2 %3").arg(r).arg(c).arg(it->text()));
            }
    }
    check(n > 100, "the test finds the inputs");
    check(silent == 0, "every input is kept");
}

static void roundTrip(const QString &dir)
{
    Project fresh;
    SoundproofTab tab(&fresh);
    const QStringList first = screen(tab);
    const QByteArray before = ofdx(fresh);
    check(!acoustic(fresh).contains("soundproof"), "nothing is written for an untouched tab");
    check(!fresh.isModified(), "opening the tab does not mark the project modified");

    changeAll(tab, fresh);
    for (auto *b : tab.findChildren<QPushButton *>())
        if (b->isCheckable() && b->text().contains(I18n::tr("sp_sc_duct"))) b->click();
    check(pages(tab)->currentIndex() == 4, "the duct page is open");
    check(fresh.isModified(), "an edit marks the project modified");
    const QStringList edited = screen(tab);
    check(edited != first, "the screen changed");

    const QString path = dir + "/a.ofd";
    QString err;
    check(fresh.save(path, &err), "save");
    Project again;
    SoundproofTab tab2(&again);
    check(again.load(path, &err), "load");
    check(!again.isModified(), "loading does not mark the project modified");
    const QStringList reopened = screen(tab2);
    check(same(reopened, edited), "the reopened screen is the same, results included");
    check(ofdx(again) == ofdx(fresh), "the file is the same");

    // 別のプロジェクトへ持ち越さない
    again.clear();
    emit again.loaded();
    check(same(screen(tab2), first), "a new project starts from the defaults");
    check(!acoustic(again).contains("soundproof"), "and writes nothing");

    // 1 つ変えて戻すと、何も残らない
    auto *box = pages(tab2)->findChildren<QCheckBox *>().first();
    box->toggle();
    check(acoustic(again).value("soundproof").toObject().size() == 1, "one input, one entry");
    box->toggle();
    check(ofdx(again) == before, "changing it back leaves the file as it was");
}

static void presets(const QString &dir)
{
    Project p;
    SoundproofTab tab(&p);
    QMenu *menu = nullptr;
    for (auto *b : tab.findChildren<QPushButton *>()) if (b->menu()) menu = b->menu();
    check(menu && menu->actions().size() == 5, "the wall presets");
    if (!menu) return;
    menu->actions().at(3)->trigger();       // RC 200 (層の数が変わる)
    const QStringList edited = screen(tab);
    check(edited.contains(I18n::tr("sp_rw_ref_fmt").arg(56)), "the published value is shown");
    const QJsonArray layers = acoustic(p).value("soundproof").toObject().value("partition").toObject()
                                  .value("layers").toArray();
    check(layers.size() == 1 && layers[0].toObject().value("material") == QJsonValue("rc")
              && !layers[0].toObject().contains("name"), "the material is kept as a code");
    QString err;
    check(p.save(dir + "/b.ofd", &err), "save");

    Project q;
    SoundproofTab tab2(&q);
    check(q.load(dir + "/b.ofd", &err), "load");
    check(screen(tab2) == edited, "the preset comes back with its published value");

    I18n::instance().setLanguage("en");
    {
        Project e;
        SoundproofTab en(&e);
        check(e.load(dir + "/b.ofd", &err), "load in English");
        check(screen(en).contains(I18n::tr("sp_rc") + "0"), "the material name follows the language");
        check(ofdx(e) == ofdx(p), "and the file does not");
    }
    I18n::instance().setLanguage("ja");
}

static void damaged()
{
    Project p;
    SoundproofTab tab(&p);
    const QStringList first = screen(tab);
    const QJsonObject bad{
        { "scenario", "aquarium" }, { "future", 1 },
        { "facade", QJsonObject{ { "noise", "drone" }, { "level_dB", 75 }, { "vent", "yes" }, { "new", true } } },
        { "partition", QJsonObject{ { "layers", QJsonArray{ 1, 2 } } } },
        { "floor", QJsonObject{ { "measured_dB", QJsonArray{ "60" } } } },
        { "flanking", QJsonObject{ { "on", QJsonArray{ true } }, { "R_dB", QJsonArray{ 1, 2, 3, 4, 5 } } } },
        { "duct", 5 } };
    p.acoustic().soundproof = bad;
    emit p.loaded();
    check(screen(tab) == first, "values that cannot be read leave the defaults");
    check(p.acoustic().soundproof == bad, "and stay in the project");

    auto *type = pages(tab)->widget(1)->findChildren<QComboBox *>().first();
    auto *lp = pages(tab)->widget(1)->findChildren<QLineEdit *>().first();
    lp->setText("80");
    QJsonObject want = bad, facade = bad.value("facade").toObject();
    facade["level_dB"] = "80";
    want["facade"] = facade;
    check(p.acoustic().soundproof == want, "an edit replaces only its own entry");
    type->setCurrentIndex(1);
    type->setCurrentIndex(0);
    facade.remove("noise");
    want["facade"] = facade;
    check(p.acoustic().soundproof == want, "choosing the default drops the unreadable one");
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTemporaryDir dir;
    roundTrip(dir.path());
    presets(dir.path());
    damaged();
    std::printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
