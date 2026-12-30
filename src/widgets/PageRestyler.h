// PageRestyler.h — 見えていないページの塗り直しを、そのページを開くときまで延ばす。
//
// ドメインを切り替えるとアクセント色が変わり、アプリ全体のスタイルシートを当て直す。Qt は
// そのとき全ウィジェットへ StyleChange を送り、受けた側は寸法を計算し直す。本体の窓では
// 1.3 万個のほとんどが見えていないページの中にあり、時間の半分がそこで使われていた。
// 当て直しの間だけ、見えていないページ宛ての StyleChange を止めて印を付け、ページを
// 開く直前にまとめて送る。スタイルそのものは Qt が全部に設定するので、止めるのは通知だけ。
#pragma once
#include <QObject>
#include <QSet>

class QStackedWidget;
class QWidget;

namespace ofd {

class PageRestyler : public QObject {
    Q_OBJECT
public:
    // pages の子が 1 ページ。いまのページ以外が対象
    explicit PageRestyler(QStackedWidget *pages, QObject *parent = nullptr);

    void hold();                     // ここから
    void release();                  // ここまでの StyleChange を延ばす
    void forget() { m_stale.clear(); }   // 全部のページに届けたとき
    void restyle(QWidget *page);     // 延ばしていれば送る (ページを開く直前に呼ぶ)

    bool eventFilter(QObject *o, QEvent *e) override;

private:
    QWidget *hiddenPageOf(QWidget *w) const;   // w を含む見えていないページ。無ければ nullptr

    QStackedWidget *m_pages;
    QSet<const QObject *> m_stale;   // 延ばしているページ (比べるだけで中は触らない)
};

} // namespace ofd
