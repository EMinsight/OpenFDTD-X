// BuildLog.h — Windows 一括ビルドの進捗と結果一覧
#pragma once

#include <QList>
#include <QString>

class BuildLog
{
public:
    struct Result { QString state, target, note; };
    QList<Result> results;
    QString phase, testDir, current;

    void consume(const QString &line);
};
