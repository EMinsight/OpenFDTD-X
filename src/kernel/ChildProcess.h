// ChildProcess.h — ウィジェットが子に持つ QProcess の後始末。
//
// QProcess を子に持つウィジェットを計算の途中で消すと、子が消えるのは派生クラスの
// メンバーが消えたあと (~QWidget) で、QProcess はそのとき終了を待って finished を
// 出す。this を受け手にした接続はまだ生きているので、消えたメンバーに触って落ちる。
// finished を this で受けるウィジェットは、**デストラクタの先頭で** これを呼ぶこと。
// (QObject を直接継ぐ Runner などは、子を消す前に接続が切れるので要らない)
#pragma once
#include <QObject>
#include <QProcess>

namespace ofd {

inline void stopChildProcesses(QObject *owner)
{
    const auto procs = owner->findChildren<QProcess *>(QString(), Qt::FindDirectChildrenOnly);
    for (QProcess *p : procs) {
        // 接続を切ると、ラムダが持つ一時フォルダーが実行中に消える。止めるだけにする
        p->blockSignals(true);
        if (p->state() == QProcess::NotRunning) continue;
        p->kill();
        p->waitForFinished(2000);
    }
}

} // namespace ofd
