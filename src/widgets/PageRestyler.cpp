// PageRestyler.cpp — 見えていないページの塗り直しを延ばす (PageRestyler.h)
#include "PageRestyler.h"

#include <QApplication>
#include <QEvent>
#include <QPointer>
#include <QStackedWidget>
#include <QVector>

namespace ofd {

namespace {
// w とその中のウィジェット (別の窓になるもの = コンボの一覧などは延ばしていないので除く)
void collect(QWidget *w, QVector<QPointer<QWidget>> &out)
{
    out.push_back(w);
    for (QObject *c : w->children())
        if (c->isWidgetType() && !static_cast<QWidget *>(c)->isWindow())
            collect(static_cast<QWidget *>(c), out);
}
} // namespace

PageRestyler::PageRestyler(QStackedWidget *pages, QObject *parent)
    : QObject(parent)
    , m_pages(pages)
{
}

void PageRestyler::hold()
{
    qApp->installEventFilter(this);
}

void PageRestyler::release()
{
    qApp->removeEventFilter(this);
}

QWidget *PageRestyler::hiddenPageOf(QWidget *w) const
{
    while (w && !w->isWindow()) {
        QWidget *parent = w->parentWidget();
        // ページは QStackedWidget の直接の子
        if (parent == m_pages) return w == m_pages->currentWidget() ? nullptr : w;
        w = parent;
    }
    return nullptr;
}

bool PageRestyler::eventFilter(QObject *o, QEvent *e)
{
    if (e->type() != QEvent::StyleChange || !o->isWidgetType()) return false;
    QWidget *page = hiddenPageOf(static_cast<QWidget *>(o));
    if (!page) return false;
    m_stale.insert(page);
    return true;
}

void PageRestyler::restyle(QWidget *page)
{
    if (!page || !m_stale.remove(page)) return;
    // 受けた側が部品を作り直すことがある (コンボの一覧など) ので、先に集めておく
    QVector<QPointer<QWidget>> all;
    collect(page, all);
    for (const QPointer<QWidget> &w : all) {
        if (!w) continue;
        QEvent e(QEvent::StyleChange);
        QCoreApplication::sendEvent(w, &e);
    }
}

} // namespace ofd
