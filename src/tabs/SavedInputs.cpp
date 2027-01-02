// SavedInputs.cpp — SavedInputs の実装
#include "SavedInputs.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QJsonArray>
#include <QLineEdit>
#include <QTableWidget>

namespace ofd {

namespace {

QString groupOf(const QString &key) { return key.contains('.') ? key.section('.', 0, 0) : QString(); }
QString nameOf(const QString &key) { return key.section('.', -1); }

QJsonValue valueAt(const QJsonObject &o, const QString &key)
{
    const QString g = groupOf(key);
    return (g.isEmpty() ? o : o.value(g).toObject()).value(nameOf(key));
}

} // namespace

void SavedInputs::add(const QString &key, std::function<QJsonValue()> read,
                      std::function<bool(const QJsonValue &)> write)
{
    Field f;
    f.key = key;
    f.def = read();
    f.read = std::move(read);
    f.write = std::move(write);
    m_index.insert(key, m_fields.size());
    m_fields.push_back(f);
}

void SavedInputs::edited(const QString &key)
{
    if (m_restoring) return;
    const int i = m_index.value(key, -1);
    if (i >= 0) m_fields[i].unread = false;
    if (m_edited) m_edited();
}

void SavedInputs::add(const QString &key, QLineEdit *e)
{
    add(key, [e] { return QJsonValue(e->text()); },
        [e](const QJsonValue &v) {
            if (!v.isString()) return false;
            e->setText(v.toString());
            return true;
        });
    QObject::connect(e, &QLineEdit::textChanged, e, [this, key] { edited(key); });
}

void SavedInputs::add(const QString &key, QCheckBox *c)
{
    add(key, [c] { return QJsonValue(c->isChecked()); },
        [c](const QJsonValue &v) {
            if (!v.isBool()) return false;
            c->setChecked(v.toBool());
            return true;
        });
    QObject::connect(c, &QCheckBox::toggled, c, [this, key] { edited(key); });
}

void SavedInputs::add(const QString &key, QDoubleSpinBox *s)
{
    add(key, [s] { return QJsonValue(s->value()); },
        [s](const QJsonValue &v) {
            if (!v.isDouble() || v.toDouble() < s->minimum() || v.toDouble() > s->maximum()) return false;
            s->setValue(v.toDouble());
            return true;
        });
    QObject::connect(s, &QDoubleSpinBox::valueChanged, s, [this, key] { edited(key); });
}

void SavedInputs::add(const QString &key, QComboBox *c, const QStringList &codes)
{
    Q_ASSERT(codes.size() == c->count());
    add(key, [c, codes] { return QJsonValue(codes.value(c->currentIndex())); },
        [c, codes](const QJsonValue &v) {
            const int i = int(codes.indexOf(v.toString()));
            if (i < 0) return false;
            c->setCurrentIndex(i);
            return true;
        });
    QObject::connect(c, &QComboBox::currentIndexChanged, c, [this, key] { edited(key); });
}

void SavedInputs::addColumn(const QString &key, QTableWidget *t, int col)
{
    add(key, [t, col] {
            QJsonArray a;
            for (int r = 0; r < t->rowCount(); ++r) a.append(t->item(r, col)->text());
            return QJsonValue(a);
        },
        [t, col](const QJsonValue &v) {
            const QJsonArray a = v.toArray();
            if (a.size() != t->rowCount()) return false;
            for (const QJsonValue &x : a) if (!x.isString()) return false;
            for (int r = 0; r < t->rowCount(); ++r) t->item(r, col)->setText(a[r].toString());
            return true;
        });
    QObject::connect(t, &QTableWidget::itemChanged, t, [this, key, col](QTableWidgetItem *it) {
        if (it->column() == col) edited(key);
    });
}

void SavedInputs::addChecks(const QString &key, QTableWidget *t, int col)
{
    add(key, [t, col] {
            QJsonArray a;
            for (int r = 0; r < t->rowCount(); ++r) a.append(t->item(r, col)->checkState() == Qt::Checked);
            return QJsonValue(a);
        },
        [t, col](const QJsonValue &v) {
            const QJsonArray a = v.toArray();
            if (a.size() != t->rowCount()) return false;
            for (const QJsonValue &x : a) if (!x.isBool()) return false;
            for (int r = 0; r < t->rowCount(); ++r)
                t->item(r, col)->setCheckState(a[r].toBool() ? Qt::Checked : Qt::Unchecked);
            return true;
        });
    QObject::connect(t, &QTableWidget::itemChanged, t, [this, key, col](QTableWidgetItem *it) {
        if (it->column() == col) edited(key);
    });
}

QJsonObject SavedInputs::collect(const QJsonObject &from) const
{
    QJsonObject out = from;
    for (const Field &f : m_fields) {
        if (f.unread) continue;
        const QString g = groupOf(f.key), n = nameOf(f.key);
        QJsonObject group = g.isEmpty() ? out : out.value(g).toObject();
        const QJsonValue v = f.read();
        if (v != f.def)             group[n] = v;
        else if (group.contains(n)) group.remove(n);
        else                        continue;
        if (g.isEmpty())          out = group;
        else if (group.isEmpty()) out.remove(g);
        else                      out[g] = group;
    }
    return out;
}

void SavedInputs::restore(const QJsonObject &in)
{
    m_restoring = true;
    for (Field &f : m_fields) {
        const QJsonValue v = valueAt(in, f.key);
        // 同じ値なら書かない (開くたびに全部の計算をやり直さないため)
        if (f.read() != f.def) f.write(f.def);
        f.unread = !v.isUndefined() && v != f.def && !f.write(v);
    }
    m_restoring = false;
}

} // namespace ofd
