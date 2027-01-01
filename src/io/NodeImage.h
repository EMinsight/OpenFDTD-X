// NodeImage.h — 節点値の行列を、実際の寸法の画像へ直す。
//
// 計算格子は場所によって刻みが違う (物体の近くだけ細かい) ことが多い。
// 行列を 1 節点 = 1 画素のまま引き伸ばすと、細かく刻んだ所ほど大きく写り、
// 上に重ねる物体の輪郭 (こちらは座標 [m] で描く) と場の位置が合わない。
// ここでは画素の中心の座標にいちばん近い節点の値を置く (補間はしない)。
#pragma once
#include <QImage>
#include <QSize>
#include <QVector>

namespace ofd {

// 座標として使えるか (2 点以上・有限・単調増加)
bool nodeAxisValid(const QVector<double> &nodes);

// 画素 0..px-1 の中心にいちばん近い節点の番号。使えない座標なら空
QVector<int> nodeOfPixel(const QVector<double> &nodes, int px);

// 節点の並びを描くのに要る画素数 (最小の刻みを 2 画素で表す。maxPx で頭打ち)
int nodePixels(const QVector<double> &nodes, int maxPx);

// cells: 1 画素 = step x step 節点の画像 (列 = u、行 0 = v の + 側)。
// size の大きさの、座標どおりの画像を返す。座標が使えなければ cells のまま
QImage nodeImage(const QImage &cells, const QVector<double> &u,
                 const QVector<double> &v, const QSize &size, int step = 1);

// 実寸の縦横比で box に収まる大きさ。極端に細長いときも短い側を minPx は残す
QSize aspectFit(double width, double height, const QSize &box, int minPx = 24);

} // namespace ofd
