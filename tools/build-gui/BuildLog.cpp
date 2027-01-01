// BuildLog.cpp — update-and-build.windows.ps1 の出力を行単位で読む
#include "BuildLog.h"

#include <QRegularExpression>

void BuildLog::consume(const QString &line)
{
    QString text = line.trimmed();
    if (text.startsWith(QChar::ByteOrderMark))
        text.remove(0, 1);
    if (text.isEmpty())
        return;

    if (text.startsWith("== ")) {
        phase = text.mid(3).trimmed();
        current.clear();
        static const QRegularExpression tests(QStringLiteral(R"(^テスト \((.+)\)$)"));
        const auto match = tests.match(phase);
        if (match.hasMatch()) {
            testDir = match.captured(1);
            phase = QStringLiteral("テスト");
        }
        return;
    }

    // ツール自身の OK / SKIP は集計しない。同名のビルドと試験も別行で保持する。
    if (phase == QStringLiteral("結果")) {
        // GUI の配置先ディレクトリ名には空白が入り得る。
        static const QRegularExpression row(
            QStringLiteral(R"(^(OK|NG|SKIP)\s+([^/]+/pull|\S+)(?:\s+(.*))?$)"));
        const auto match = row.match(text);
        if (match.hasMatch())
            results.append(Result{match.captured(1), match.captured(2), match.captured(3)});
        return;
    }

    if (phase == QStringLiteral("リポジトリの更新")) {
        if (text.startsWith("clone ") || text.startsWith("pull ")) {
            current = text.section(" ...", 0, 0);
        } else {
            // git log --oneline の件名は省き、ブランチとハッシュまで表示する。
            static const QRegularExpression revision(
                QStringLiteral(R"(^[^!].*? \[[^\]]+\] [0-9a-f]+(?= |$))"));
            const auto match = revision.match(text);
            if (match.hasMatch())
                current = match.captured();
        }
        return;
    }

    // Ninja の [1/20] 等は除き、括弧内の長い補足はログだけに残す。
    static const QRegularExpression step(QStringLiteral(R"(^\[[A-Za-z][\w./-]*\] .+)"));
    if (step.match(text).hasMatch())
        current = text.section(" (", 0, 0);
}
