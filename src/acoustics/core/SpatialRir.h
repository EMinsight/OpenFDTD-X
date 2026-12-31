// SpatialRir.h — 鏡像法の反射を、来る向きを保ったまま多チャネルの RIR にする。
// Qt 非依存 / C++14
//
//   モノラル     全部の経路の和
//   両耳         剛な球の頭 (SphericalHead) か、測定した頭 (MeasuredHead)。経路ごとに、耳への向きに応じた時間差と音色
//                頭の中心から 2.5 m までの音源と鏡像は点音源の厳密解 (測定した頭には、球での比を掛ける)。
//                それより遠ければ平面波とみなす。頭で跳ね返った音が壁へ戻る分は入らない
//   Ambisonics   ACN の順・SN3D の規格化 (AmbiX)。1〜3 次
//   5.1ch        ITU-R BS.775 の配置 (0, ±30, ±110°)。隣り合う 2 本で挟む (2 次元の VBAP)。
//                上下の向きは水平に倒す。LFE は無音
//   22.2ch       ITU-R BS.2051 の配置 H の公称角度。3 本で挟む (3 次元の VBAP)。LFE は無音
// VBAP: V. Pulkki, J. Audio Eng. Soc. 45(6), 456-466 (1997)。
//
// 経路は小数の遅延のまま足す (32 点の窓つき sinc)。帯域ごとの強さは、オクターブの中心の間を
// 対数の周波数で滑らかにつなぐ (和が 1 の重み。ゼロ位相なので、直接音の時刻は動かない)。
// 125 Hz より下と 16 kHz より上は端の値のまま。
//
// 振幅は、利得 1 の無指向の音源から 1 m の直接音を 1 とする。
#pragma once
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "AcousticError.h"
#include "AudioBuffer.h"
#include "ImageSource.h"
#include "MeasuredHead.h"
#include "SphericalHead.h"

namespace ofd {
namespace acoustics {

enum class SpatialFormat { Mono, Binaural, Ambisonics1, Ambisonics2, Ambisonics3, Surround51, Surround222 };

// ファイルに並ぶ順のチャネルの名前
std::vector<std::string> spatialChannelNames(SpatialFormat f);

// 音源は、頭の中心から半径のこの倍より離れていること (両耳のとき)。球なら表面から 4 mm
constexpr double kNearestRadii = 1.05;

// 頭の向き [°]。左右 (上から見て反時計回りが正)、上下 (上が正)、傾き (右の耳が下がる向きが正) の順に回す
struct HeadPose {
    double yaw, pitch, roll;
    HeadPose(double yaw_deg = 0.0, double pitch_deg = 0.0, double roll_deg = 0.0) : yaw(yaw_deg), pitch(pitch_deg), roll(roll_deg) {}
};
// 室の座標の向き → 頭から見た向き (x = 正面、y = 左、z = 頭の上)
void toHead(const double from[3], const HeadPose &pose, double out[3]);

struct SpatialRirConfig {
    double sampleRateHz;          // 32000 以上
    SpatialFormat format;
    double facing_deg;            // 正面の方位 (x 軸から反時計回り)
    double pitch_deg, roll_deg;   // 上下の向きと傾き (HeadPose と同じ)。0 で水平
    SphericalHead head;           // 音速は室の値を使う
    std::shared_ptr<const MeasuredHead> measured;   // あれば head の代わりに使う (サンプリング周波数は同じこと)
    int    maxOrder;              // < 0 なら回数で切らない
    int    skipOrder;             // この回数までの鏡面反射 (0 = 直接音) を入れない。散乱した分は入れる。既定 −1
    double durationSeconds;       // 0 なら、残響が 60 dB 落ちるまで
    std::size_t maxPaths;         // これを超えないように長さを縮める
    SpatialRirConfig();
};

struct SpatialRir {
    AudioBuffer rir;
    std::size_t paths;
    int    maxOrder;              // 入った反射の最大の回数
    double directSeconds;         // 最初の音源の直接音の時刻 (受音点の中心)
    double nearestMeters;         // 最も近い音源と受音点の距離
    bool   shortened;             // 経路の数か記憶の上限で、頼まれた長さより短くした
    SpatialRir() : paths(0), maxOrder(0), directSeconds(0.0), nearestMeters(1e300), shortened(false) {}
};

// 壁の散乱 (room.scatter、面ごと) は、反射のたびにその面の 1 − s だけを鏡面反射に残し、減った分のエネルギーを
// 向きと時刻をばらつかせた音に移す。その音の減り方は、最後の反射で初めて散乱した分は元の経路の
// 吸音、それより前に散乱した分は Eyring の式。鏡面反射が十分に小さくなった後は、ばらついた音だけを毎秒 2 万本足す。
// ばらつきは決まった乱数列なので、同じ入力なら同じ結果になる (どの出力形式でも同じ経路)。
// progress は 0〜1 を受け取り、false を返すと中止 (エラーを返す)
AcousticResult<SpatialRir> renderSpatialRir(const ShoeboxRoom &room, const std::vector<IsmSource> &sources,
                                            const double receiver[3], const SpatialRirConfig &c,
                                            const std::function<bool(double)> &progress = nullptr);

// 室の残響時間の見込み [s] (Eyring、帯域 b)。空気吸収を含む。吸音が無ければ 0
double eyringTime(const ShoeboxRoom &room, int band);
// 直方体の室の鏡面反射だけの残響が、定常から drop_dB だけ落ちるまでの時間 [s]。
// 向き n の音は、軸 k の壁に毎秒 c|n_k|/L_k 回当たる。向きごとの指数減衰を全方向で足す
// (Sabine / Eyring と違い、吸音の少ない壁の間を往復する音が長く残る)。散乱で減る分も入る
double specularDecayTime(const ShoeboxRoom &room, int band, double drop_dB);

// ── 向きの情報から出る指標 (ISO 3382-1:2009 附属書 A・B) ────────────────────
struct SpatialMetrics {
    bool   valid;
    double lf, lfc;               // 初期の側方エネルギー比。125 Hz〜1 kHz の 4 帯域の平均
    double iaccEarly, iaccLate;   // 0〜80 ms / 80 ms 以降。500 Hz〜2 kHz の 3 帯域の平均
    double strength_dB;           // 音の強さ G (500 Hz と 1 kHz の平均)。自由音場の 10 m が基準
    double bqi() const { return 1.0 - iaccEarly; }
    SpatialMetrics() : valid(false), lf(0.0), lfc(0.0), iaccEarly(0.0), iaccLate(0.0), strength_dB(0.0) {}
};
// 両耳は c.measured か剛な球の頭。球はダミーヘッドの測定値とは一致しない (耳介・胴が無い)。
// lateSeconds = 80 ms 以降を見る長さ。0 なら iaccLate と strength_dB を出さない (初期の経路だけで速い)
AcousticResult<SpatialMetrics> spatialMetrics(const ShoeboxRoom &room, const std::vector<IsmSource> &sources,
                                              const double receiver[3], const SpatialRirConfig &c,
                                              double lateSeconds, const std::function<bool(double)> &progress = nullptr);
// 両耳間の相互相関の最大 (|τ| ≤ 1 ms)。from〜to はサンプル
double interauralCorrelation(const std::vector<double> &left, const std::vector<double> &right,
                             double sampleRateHz, std::size_t from, std::size_t to);

// ── 部品 (検証用に公開) ─────────────────────────────────────────────────────
// 向き (単位ベクトル、x = 前、y = 左、z = 上) の球面調和関数。ACN・SN3D、(order+1)² 個
void ambisonicGains(const double dir[3], int order, double *out);

// スピーカーの配置と、向きを挟む利得 (二乗和 = 1)。LFE は常に 0
class SpeakerPanner {
public:
    explicit SpeakerPanner(SpatialFormat f);
    std::size_t size() const { return m_dir.size(); }
    void gains(const double dir[3], double *out) const;
    bool isLfe(std::size_t i) const { return m_lfe[i]; }
    const double *direction(std::size_t i) const { return m_dir[i].v; }

private:
    struct Vec { double v[3]; };
    struct Tri { int s[3]; double inv[9]; };
    std::vector<Vec>  m_dir;
    std::vector<bool> m_lfe;
    std::vector<Tri>  m_tri;      // 3 次元。5.1 では空
};

// この距離までの経路は、点音源の式で 1 本ずつ計算する。ここでの平面波との差は低い音で 0.5 dB ほど
constexpr double kNearMeters = 2.5;

// 動く音源 (MovingSource) も使う部品 ───────────────────────────────────────
// オクターブ帯域の重み (kIsmBands 個、和は 1)
void spatialBandWeights(double hz, double *weight);

// 小数の遅延。weights は、時刻 at [標本] のパルスを置く重み kTaps 個と、その最初の標本の番号
class FractionalDelay {
public:
    enum { kTaps = 32 };
    FractionalDelay();
    long long weights(double at, double *out) const;
private:
    std::vector<double> m_v;
};

// 音の来る向き (受音点から見た単位ベクトル、室の座標) → チャネルの利得。両耳には使わない
class ChannelPanner {
public:
    ChannelPanner(SpatialFormat f, double facing_deg);
    void gains(const double from[3], double *out) const;
private:
    SpeakerPanner m_panner;
    int    m_order, m_channels;
    double m_facing;
};

// 両耳の応答を、波面の着く時刻と、それを除いた FIR (pre() 標本の遅れ) に分けたもの。
// 着く時刻 = sphereArrival + measuredDelay (頭の中心に着く時刻が基準)。distance は音源との距離
class EarModel {
public:
    EarModel(const SphericalHead &head, std::shared_ptr<const MeasuredHead> measured, double soundSpeed, double sampleRateHz,
             double facing_deg);
    int taps() const { return m_taps; }
    int pre() const { return m_pre; }
    bool isNear(double distance) const;                  // 点音源として扱う距離か
    double sphereArrival(bool nearField, int ear, const double from[3], double distance) const;
    double measuredDelay(int ear, const double from[3], double distance) const;
    void fir(int ear, const double from[3], double distance, double *out) const;
private:
    double cosine(int ear, const double from[3], double *turned = nullptr) const;
    SphericalHead m_head;
    std::shared_ptr<const MeasuredHead> m_measured;
    std::shared_ptr<const void> m_table;
    double m_fs, m_ear[2][3];                            // 耳の向き (室の座標)
    double m_facing;
    int m_taps, m_pre;
};

} // namespace acoustics
} // namespace ofd
