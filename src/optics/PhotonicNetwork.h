// PhotonicNetwork.h — 光回路のネットリスト全体の応答 (SchematicTab)
// Qt 非依存 / C++17。
//
// 素子ごとの S 行列を接続どおりにつなぎ、1 つの端子から光を入れたときに
// ほかの端子へ出る波を求める。経路を順に掛けるのではなく、全端子の波を
// 連立で解くので、分岐・合流・閉路 (リング)・反射があっても同じ式で済む。
//
//   b = S a,  a_i = b_{相手(i)} + s_i   →   (I − S C) b = s'
//
// 素子の規約 (位相の符号・結合器の −jκ) は PhotonicCircuit.h と同じ。
// 導波路の neff / ng / 損失は回路全体で共通。
#pragma once
#include "PhotonicCircuit.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace ofd {
namespace optics {

enum class PartKind {
    Unknown,
    Terminal,     // 光源・受光器・外部端子 (反射しない)     1 端子
    Waveguide,    // 導波路 length                            in, out
    Phase,        // 移相器 phase                             in, out
    Loss,         // 入出力結合などの損失 loss                in, out
    Reflector,    // 部分反射 ratio = 反射率                  in, out
    Splitter,     // 1×2 分岐 ratio = out1 側の割合           in, out1, out2
    Coupler,      // 2×2 結合器 ratio = 渡る割合              in1, in2, out1, out2
    Mzi,          // 等分の結合器 2 個、length = アーム長差   in1, in2, out1, out2
    RingAllPass,  // リング 1 結合器 length = 周長            in, thru
    RingAddDrop,  // リング 2 結合器 (同じ結合率)             in, add, thru, drop
    Data          // S パラメータの表 (ファイル)              1, 2, …
};

// 端子の数と、その並び (上の表の順) での名前。Data の端子数は表で決まるので 0、
// 名前は番号 (8 端子まで)
const int   kMaxDataPorts = 8;
int         partPortCount(PartKind k);
const char *partPortName(PartKind k, int slot);
// どの値を使う素子か
bool partUsesLength(PartKind k);
bool partUsesRatio(PartKind k);
bool partUsesPhase(PartKind k);

// 測定や FDTD で求めた S パラメータ。周波数は昇順、行列は行優先 ports×ports。
// 位相は exp(+jωt) の規約 (進んだ距離だけ遅れる)
struct SParamTable {
    int ports = 0;
    std::vector<double> freq_Hz;
    std::vector<std::vector<cplx>> s;
    bool   valid() const;
    double lambdaMin_nm() const;
    double lambdaMax_nm() const;
    // 標本の間の値。隣り合う標本の大きさと位相差 (±π 以内) を直線で補間する。
    // 範囲の外は空 (外挿しない)
    std::vector<cplx> at(double lambda_nm) const;
    // 最も強い透過の、隣り合う標本の位相差の平均と最大の絶対値 [rad]。
    // 平均が正 = 遅延が負 (位相の規約が逆のファイル)、最大が π に近い = 標本が粗い
    void phaseStep(double *mean, double *largest) const;
};

struct NetPart {
    std::string name;
    PartKind    kind = PartKind::Unknown;
    double length_um = 0.0;
    double ratio = 0.5;       // パワーの割合 0〜1
    double loss_dB = 0.0;     // 過剰損失 (伝搬損失とは別)
    double phase_rad = 0.0;
    std::shared_ptr<const SParamTable> data;      // Data のときだけ
    int ports() const;
};

// 素子 1 個の S 行列 (行優先 n×n、Data のほかは相反)。Data で範囲外なら空
std::vector<cplx> partMatrix(const NetPart &p, const Waveguide &wg, double lambda_nm);

// ファイルや手入力の端子名を、上の並びへ割り当てる。
//   - in / out1 / thru のような名前
//   - gdsfactory の o1, o2, … (素子の左下から時計回り)
//   - 1, 2, … (並び順。リングのアド・ドロップは決まった順が無いので割り当てない)
// 2 端子の素子は左右対称なので、名前に依らず現れた順に割り当てる。
// 決められない端子は −1。
std::vector<int> assignPorts(PartKind k, const std::vector<std::string> &names,
                             int dataPorts = 0);

// 接続: (素子, 端子) と (素子, 端子)
struct NetJoint { int partA = 0, portA = 0, partB = 0, portB = 0; };

class PhotonicNetwork {
public:
    // 素子と接続から組む。使えないときは false と理由
    bool build(const std::vector<NetPart> &parts, const std::vector<NetJoint> &joints,
               std::string *why = nullptr);
    int ports() const { return int(m_peer.size()); }
    // 接続されていない端子の数 (そこへ出た光は失われる。Terminal は除く)
    int openPorts() const { return m_open; }

    // 素子 input (Terminal) から振幅 1 で入れたときに、各素子 (Terminal) が
    // 受け取る波。Terminal 以外は 0。input 自身の値は反射。解けないとき、
    // 表の範囲の外のときは空
    std::vector<cplx> solve(const Waveguide &wg, double lambda_nm, int input) const;

private:
    std::vector<NetPart> m_parts;
    std::vector<int> m_first;     // 素子の先頭の端子番号
    std::vector<int> m_peer;      // 相手の端子 (無ければ −1)
    int m_open = 0;
};

} // namespace optics
} // namespace ofd
