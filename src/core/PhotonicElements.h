// PhotonicElements.h — 光回路の素子の表 (SchematicTab) と回路計算の橋渡し
//
// ネットリストは「どの端子とどの端子がつながるか」しか持たないので、素子の
// 種類と寸法を別の表 (Project::photonicElements) に持つ。まだ入力していない
// 素子は名前から種類だけを推測し、寸法は「未入力」のまま見せる
// (それらしい値で埋めない)。
#pragma once
#include <QString>
#include <QStringList>
#include <QVector>

#include "../optics/PhotonicNetwork.h"
#include "Project.h"

namespace ofd {
namespace pelem {

// 種類の保存用の名前 (.ofdx)。並びは PartKind と同じ
QString          kindKey(optics::PartKind k);
optics::PartKind kindOf(const QString &key);      // 知らない名前は Unknown

// S パラメータのファイル (Touchstone) を読む。使えなければ空と理由
std::shared_ptr<const optics::SParamTable> sparam(const QString &path,
                                                  QString *err = nullptr);

// 素子名や部品名 (gdsfactory の component、SPICE のモデル名) から種類を推測する。
// 分からなければ Unknown。過剰損失・位相は 0、ほかの寸法は未入力
PhotonicElementRow guess(const QString &name, const QString &component = QString());

// ネットリストに出てくる素子を、出てくる順に。入力済みの行があればそれを、
// 無ければ推測した行を返す
QVector<PhotonicElementRow> elements(const Project &p);

// 素子 row.name の端子の割り当て (「in=o1, out1=o2」)。決められない端子は「?=名前」
QString portText(const Project &p, const PhotonicElementRow &row);

struct Circuit {
    std::vector<optics::NetPart>  parts;
    std::vector<optics::NetJoint> joints;
    QStringList terminals;        // 光を入れられる素子 (Terminal)
    QStringList problems;         // 計算できない理由 (利用者向け)
};
Circuit circuit(const Project &p);

} // namespace pelem
} // namespace ofd
