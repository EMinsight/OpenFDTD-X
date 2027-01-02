// SavedInputs.h — タブの入力欄を JSON に集め、JSON から戻す。
// 既定と違う欄だけを書くので、触っていなければ空になる。既定は登録したときの値。
#pragma once
#include <QHash>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>
#include <functional>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLineEdit;
class QTableWidget;

namespace ofd {

class SavedInputs {
public:
    // edited は利用者の編集のたびに呼ぶ (restore の間は呼ばない)
    explicit SavedInputs(std::function<void()> edited) : m_edited(std::move(edited)) {}
    SavedInputs(const SavedInputs &) = delete;
    SavedInputs &operator=(const SavedInputs &) = delete;

    // key は "組.名前" (組なしも可)。ファイルに残る名前なので、後から変えない
    void add(const QString &key, QLineEdit *e);                            // 文字のまま
    void add(const QString &key, QCheckBox *c);
    void add(const QString &key, QDoubleSpinBox *s);                       // 数値
    void add(const QString &key, QComboBox *c, const QStringList &codes);  // 並びでなく codes を書く
    void addColumn(const QString &key, QTableWidget *t, int col);          // 列の文字
    void addChecks(const QString &key, QTableWidget *t, int col);          // 列のチェック
    // それ以外の形。write は読めない値なら何も変えずに false。編集されたら edited(key) を呼ぶ
    void add(const QString &key, std::function<QJsonValue()> read,
             std::function<bool(const QJsonValue &)> write);
    void edited(const QString &key);

    // from に、いまの入力を重ねたもの。知らないキーと、読めなかった値は from のまま残す
    QJsonObject collect(const QJsonObject &from) const;
    // 全部を既定に戻してから、in にある値を入れる
    void restore(const QJsonObject &in);

private:
    struct Field {
        QString key;
        std::function<QJsonValue()> read;
        std::function<bool(const QJsonValue &)> write;
        QJsonValue def;
        bool unread = false;   // ファイルの値を読めず、既定のまま表示している
    };
    std::function<void()> m_edited;
    QVector<Field> m_fields;
    QHash<QString, int> m_index;
    bool m_restoring = false;
};

} // namespace ofd
