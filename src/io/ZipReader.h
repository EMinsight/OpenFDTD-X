// ZipReader.h — ZIP の読み取り (3MF の入れ物。外部ライブラリ無しの自前実装)
//
// 対応: 無圧縮 (0) と deflate (8、RFC 1951)、ZIP64。展開後の大きさと CRC-32 を
// 必ず照合し、合わなければ失敗にする。暗号化・分割・ほかの圧縮方式は断る。
#pragma once
#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVector>

namespace ofd {

// 生の deflate データを展開する。expected バイトちょうどにならなければ false
bool inflateRaw(const QByteArray &in, qint64 expected, QByteArray *out);

quint32 crc32Of(const QByteArray &data);

class ZipReader {
public:
    // data は読み終わるまで参照を保つ (QByteArray の共有なので複製はしない)
    bool open(const QByteArray &data, QString *err = nullptr);
    QStringList names() const;
    // 名前の大文字と小文字は区別しない (OPC の規則)
    bool contains(const QString &name) const { return find(name) >= 0; }
    bool read(const QString &name, QByteArray *out, QString *err = nullptr) const;

private:
    struct Entry {
        QString name;
        quint16 flags = 0, method = 0;
        quint32 crc = 0;
        quint64 packed = 0, size = 0, offset = 0;
    };
    int find(const QString &name) const;
    QByteArray     m_data;
    QVector<Entry> m_entries;
};

} // namespace ofd
