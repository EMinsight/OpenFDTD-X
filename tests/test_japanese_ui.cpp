// test_japanese_ui.cpp — 日本語表示の画面に英語の説明が残っていないことの検査。
//
// 主ウィンドウの全タブ (4 領域) とダイアログを日本語で開き、日本語を含まない文字列の
// うち英単語を含むものを落とす。単位・規格・製品名・人名・ファイル名・記号は英語の
// ままでよいので、kNames に単語を足す。**説明の文や項目名は足さずに訳すこと。**
#include "I18n.h"
#include "MainWindow.h"
#include "core/Project.h"
#include "dialogs/AppGalleryDialog.h"
#include "dialogs/CloudDialog.h"
#include "dialogs/GettingStartedDialog.h"
#include "dialogs/KernelPathDialog.h"
#include "dialogs/ResourceDialog.h"
#include "widgets/OfdPreviewDialog.h"
#include "widgets/RefractiveIndexDialog.h"

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSet>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTableWidget>
#include <QTreeWidget>
#include <cstdio>

using namespace ofd;

namespace {
int g_failures = 0;
int g_seen = 0;
QSet<QString> g_reported;

void check(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_failures;
}

// 訳さない単語 (小文字で比べる)
const QSet<QString> &names()
{
    static const QSet<QString> set = [] {
        const char *words =
            // 単位・記号・関数
            "deg rad dim min max rms asin acos atan tan sin cos log exp neff opt vis cells "
            "inch mbps gbps kbps xmax xmin ymax ymin zmax zmin rin xin prx duv lden ctr air psu oct sinc "
            // 人名・方式
            "born rytov drude lorentz sellmeier sabine eyring blackman gaussian hamming hann kaiser lanczos "
            "nuttall tukey mur yee bellhop soref bennett kress olivier malitson palik zelmon devore sultanova luke "
            "salzberg villa johnson christy pierson moskowitz mittra model jet viridis seismic "
            // 会社・製品・資料・地名
            "altium eagle ansys studio autodesk zemax opticstudio code parasolid cadence corning hoya ohara schott "
            "fused silica amf silicon photonics globalfoundries insulator ligentec imec ease odeon catt ucs davis "
            "duke ella virtual family world ocean atlas navy argo ifremer york nvidia english python jupyter "
            "notebook touchstone scikit ngspice qucs open gpr matlab lumerical refractiveindex info paraview "
            "openfdtd openfem windows linux github simphony goptical blender pyroomacoustics revit smaart sketchup pro kraken client https "
            // GDS の層の名前・取り込む表の列名・モニターの名前・コマンド
            "heater text pad infinity density transmission impedance feed plotfeed plotiter plotpoint "
            "propagation in out thru drop sub ofd float";
        QSet<QString> s;
        for (const QString &w : QString::fromLatin1(words).split(QLatin1Char(' '))) s.insert(w);
        return s;
    }();
    return set;
}

// 日本語を含まず、訳すべき英単語が残っていれば、その単語を返す
QString englishWord(QString t)
{
    // 外部ツールの起動ボタンには、空白を含む実行ファイルの絶対パスもそのまま表示する。
    // パスの前後に説明文があるときは、通常の英単語検査を続ける。
    static const QRegularExpression windowsExePath(
        R"(\A[A-Za-z]:[/\\][^<>:"|?*\r\n]+\.exe\z)", QRegularExpression::CaseInsensitiveOption);
    if (windowsExePath.match(t).hasMatch()) return QString();

    static const QRegularExpression tag("<[^>]*>");
    static const QRegularExpression japanese(QString::fromUtf8("[\u3040-\u30ff\u4e00-\u9fff]"));
    // ファイル名・URL・識別子の一部 (_ . / = が続くもの) は単語と見なさない
    static const QRegularExpression word("(?<![A-Za-z0-9_./\\\\=\"-])([A-Za-z][a-z]{2,})(?![A-Za-z0-9_=(\\[\"]|-[a-z]|\\.[A-Za-z0-9])");
    t.remove(tag);
    if (japanese.match(t).hasMatch()) return QString();
    auto it = word.globalMatch(t);
    while (it.hasNext()) {
        const QString w = it.next().captured(1);
        if (!names().contains(w.toLower())) return w;
    }
    return QString();
}

void look(const QString &where, const char *kind, const QString &text)
{
    if (text.isEmpty()) return;
    ++g_seen;
    static QSet<QString> checked;    // 領域を替えても変わらない文字列は 1 回だけ
    if (checked.contains(text)) return;
    checked.insert(text);
    const QString w = englishWord(text);
    if (w.isEmpty() || g_reported.contains(text)) return;
    g_reported.insert(text);
    ++g_failures;
    std::printf("FAIL %s %s: \"%s\" (%s)\n", where.toUtf8().constData(), kind, text.simplified().toUtf8().constData(),
                w.toUtf8().constData());
}

void scanTree(const QString &where, const QTreeWidgetItem *item, int columns)
{
    for (int c = 0; c < columns; ++c) look(where, "tree", item->text(c));
    for (int k = 0; k < item->childCount(); ++k) scanTree(where, item->child(k), columns);
}

void scan(const QString &where, const QWidget *root)
{
    for (const QWidget *w : root->findChildren<QWidget *>()) {
        if (auto *l = qobject_cast<const QLabel *>(w)) look(where, "label", l->text());
        if (auto *b = qobject_cast<const QAbstractButton *>(w)) look(where, "button", b->text());
        if (auto *g = qobject_cast<const QGroupBox *>(w)) look(where, "group", g->title());
        if (auto *c = qobject_cast<const QComboBox *>(w))
            for (int i = 0; i < c->count(); ++i) look(where, "item", c->itemText(i));
        if (auto *t = qobject_cast<const QTabWidget *>(w))
            for (int i = 0; i < t->count(); ++i) look(where, "tab", t->tabText(i));
        if (auto *l = qobject_cast<const QListWidget *>(w))
            for (int i = 0; i < l->count(); ++i) look(where, "list", l->item(i)->text());
        if (auto *t = qobject_cast<const QTableWidget *>(w))
            for (int c = 0; c < t->columnCount(); ++c) {
                if (auto *h = t->horizontalHeaderItem(c)) look(where, "header", h->text());
                for (int r = 0; r < t->rowCount(); ++r)
                    if (auto *it = t->item(r, c)) look(where, "cell", it->text());
            }
        if (auto *t = qobject_cast<const QTreeWidget *>(w)) {
            scanTree(where, t->headerItem(), t->columnCount());
            for (int i = 0; i < t->topLevelItemCount(); ++i) scanTree(where, t->topLevelItem(i), t->columnCount());
        }
        look(where, "tip", w->toolTip());
    }
}

// 表のセルに置いたボタンが、本当にセルに入っているか。無い列に置くと、Qt は表の左上に
// 重ねて出し、見出しを隠したうえ別の行のボタンを押させる (セルに入れば viewport の子になる)
void checkCellWidgets(const QWidget *root)
{
    for (const QTableWidget *t : root->findChildren<QTableWidget *>())
        for (const QPushButton *b : t->findChildren<QPushButton *>(QString(), Qt::FindDirectChildrenOnly)) {
            ++g_failures;
            std::printf("FAIL a button outside the cells: \"%s\"\n", b->text().toUtf8().constData());
        }
}

template <class D> void scanDialog(D &&d) { scan(QString::fromLatin1(d.metaObject()->className()), &d); }
} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName("ofdx-test");
    QCoreApplication::setApplicationName("japanese-ui");

    // 検査そのものの検査
    check(englishWord("Damped Least-Squares") == "Damped" && englishWord("far field") == "far"
              && englishWord("<b>Object</b>") == "Object",
          "English descriptions are found");
    check(englishWord(QString::fromUtf8("像面 (Image plane)")).isEmpty() && englishWord("Kaiser β=8.6").isEmpty()
              && englishWord("solver.log").isEmpty() && englishWord("W/m² @ 2.4 GHz").isEmpty()
              && englishWord("PML").isEmpty(),
          "names, units and files are not");
    check(englishWord("C:/Program Files/MATLAB/R2025b/bin/matlab.exe").isEmpty()
              && englishWord(R"(D:\Program Files (x86)\Tools\solver.EXE)").isEmpty(),
          "Windows executable paths with spaces are not descriptions");
    check(englishWord("Files missing") == "Files"
              && englishWord("Launch C:/Program Files/MATLAB/bin/matlab.exe") == "Launch"
              && englishWord("C:/Tools/solver.exe failed") == "failed",
          "English labels and descriptions around paths are still found");

    I18n::instance().setLanguage("ja");
    I18n::instance().installQtTranslation();   // main.cpp と同じ
    MainWindow window;
    auto *project = window.findChild<Project *>();
    check(project != nullptr, "the main window has a project");
    if (!project) return 1;
    for (Domain d : { Domain::EM, Domain::Optical, Domain::Acoustic, Domain::Underwater }) {
        project->setActiveDomain(d);
        for (int i = 0; i < 5; ++i) app.processEvents();
        for (const QScrollArea *a : window.findChildren<QScrollArea *>()) {
            const QString name = QString::fromLatin1(a->metaObject()->className());
            if (name == "QScrollArea") continue;
            scan(name, a);
        }
        scan("MainWindow", &window);
        checkCellWidgets(&window);
        for (const QAction *a : window.findChildren<QAction *>()) {
            look("MainWindow", "action", a->text());
            look("MainWindow", "tip", a->toolTip());
        }
    }
    scanDialog(AppGalleryDialog());
    scanDialog(CloudDialog(project));
    scanDialog(GettingStartedDialog());
    scanDialog(KernelPathDialog());
    scanDialog(ResourceDialog());
    scanDialog(OfdPreviewDialog(project));
    scanDialog(RefractiveIndexDialog());
    check(g_seen > 10000, "the screens were really read");
    std::printf("%d strings, %d failures\n", g_seen, g_failures);
    return g_failures ? 1 : 0;
}
