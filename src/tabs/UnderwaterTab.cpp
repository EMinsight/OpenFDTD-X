// UnderwaterTab.cpp
#include "UnderwaterTab.h"
#include "Worker.h"
#include "ReceptionPanel.h"
#include "TabHelpers.h"
#include "../core/Project.h"
#include "../io/BeamPatternCsv.h"
#include "../io/BellhopIO.h"
#include "../io/ShdReader.h"
#include "../io/SoundSpeedCsv.h"
#include "../io/UnderwaterPe.h"
#include "../core/SoundChannel.h"
#include "../core/SourceDirectivity.h"
#include "../widgets/MiniPlot.h"
#include "../widgets/SectionBox.h"
#include "../I18n.h"
#include "../Theme.h"

#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImage>
#include <QLabel>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QStringList>
#include <QTableWidget>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <new>

using namespace ofd;

// ── タブ固有の翻訳キー (uwx_) — file-local 登録 (既存 uw_ は I18n.cpp) ───────
namespace {
const bool s_i18nUnderwater = [] {
    using ofd::I18n;
    // ソルバー / Solver
    I18n::reg("uwx_solver_section", "ソルバー", "Solver");
    I18n::reg("uwx_sv_fdtd", "FDTD (波動)", "FDTD (wave)");
    I18n::reg("uwx_sv_bellhop", "Bellhop", "Bellhop");
    I18n::reg("uwx_sv_pe", "PE (放物方程式)", "PE (parabolic equation)");
    I18n::reg("uwx_sv_hybrid", "ハイブリッド", "Hybrid");
    I18n::reg("uwx_sv_desc_fdtd", "波動FDTD — 近距離・複雑地形の精密解析",
              "Wave FDTD — precise analysis at short range and over complex terrain");
    I18n::reg("uwx_sv_desc_bellhop",
              "ガウシアンビームレイトレース — 長距離(>10km)伝搬の標準手法",
              "Gaussian-beam ray tracing — the standard for long-range (>10 km) "
              "propagation");
    I18n::reg("uwx_sv_desc_pe",
              "放物型方程式 — 低い周波数・浅い海向け。波としてそのまま解くので、"
              "音線が成り立たない条件でも使えます (後方への反射は含みません)",
              "Parabolic equation — for low frequencies and shallow water. It solves the "
              "wave itself, so it works where rays break down (no backscatter)");
    I18n::reg("uwx_sv_desc_hybrid", "近距離FDTD + 遠方Bellhop の段階的解析",
              "Staged analysis: near-field FDTD + far-field Bellhop");
    // Bellhop パラメータ
    I18n::reg("uwx_num_rays", "レイ数", "# rays");
    I18n::reg("uwx_rays_auto", "自動", "auto");
    I18n::reg("uwx_beam_type", "ビーム種別", "Beam type");
    I18n::reg("uwx_beam_geom", "幾何", "Geometric");
    I18n::reg("uwx_beam_gauss", "ガウシアン", "Gaussian");
    I18n::reg("uwx_beam_hat", "Hat関数", "Hat function");
    I18n::reg("uwx_angle_range", "角度範囲 [°]", "Angle range [°]");
    I18n::reg("uwx_calc_mode", "計算モード", "Run mode");
    I18n::reg("uwx_mode_eigen", "固有線", "Eigenrays");
    I18n::reg("uwx_mode_coher", "コヒーレント", "Coherent");
    I18n::reg("uwx_mode_incoh", "インコヒーレント", "Incoherent");
    I18n::reg("uwx_mode_arr", "到達時間", "Arrivals");
    // PE パラメータ
    I18n::reg("uwx_pe_algo", "アルゴリズム", "Algorithm");
    I18n::reg("uwx_pe_pade", "分割ステップ・パデ近似 (%1 項)", "Split-step Padé (%1 terms)");
    I18n::reg("uwx_pe_angular", "計算する角度 [±°]", "Angles computed [±°]");
    I18n::reg("uwx_pe_fine", "刻みを半分にする (検算用、約 4 倍の時間)",
              "Halve the steps (to check convergence, about 4 times as long)");
    I18n::reg("uwx_pe_run", "PE で計算", "Compute with PE");
    I18n::reg("uwx_pe_stop", "中止", "Stop");
    I18n::reg("uwx_pe_grid", "格子: 深さ %1 点 (%2 m おき) × 距離 %3 歩 (%4 m ずつ)。",
              "Grid: %1 points in depth (%2 m apart) × %3 steps in range (%4 m each).");
    I18n::reg("uwx_pe_long", "時間がかかります (%1 分ほど)。",
              "This will take a while (about %1 min).");
    I18n::reg("uwx_pe_angle",
              "海底は水平から %1° までの波を全反射します。計算する角度をそれ以上に"
              "してください。",
              "The seabed totally reflects waves up to %1° from horizontal. Compute at "
              "least that range of angles.");
    I18n::reg("uwx_pe_rough", "海面の粗さは入りません (平らな海面で計算します)。",
              "Sea-surface roughness is not included (the surface is flat).");
    I18n::reg("uwx_pe_rough_short", "波の形は入りますが、形にしなかった短い波の粗さ (σ = %1 m) は入りません。",
              "The shape of the waves is included, but not the roughness of the shorter waves (sigma = %1 m).");
    I18n::reg("uwx_pe_plane", "鉛直面 1 枚だけを計算します。",
              "Only one vertical plane is computed.");
    I18n::reg("uwx_pe_bad", "設定を確かめてください (音速・水深・周波数・距離)。",
              "Check the settings (sound speed, depth, frequency, range).");
    I18n::reg("uwx_pe_seabed", "音源が海底より下にあります (音源の真下の水深 %1 m)。",
              "The source is below the seabed (water depth at the source: %1 m).");
    I18n::reg("uwx_pe_large",
              "格子が大きすぎます (深さ %1 点 × 距離 %2 歩)。周波数か距離を下げてください。"
              "高い周波数では BELLHOP が向いています。",
              "The grid is too large (%1 points × %2 steps). Lower the frequency or range. "
              "BELLHOP suits high frequencies.");
    I18n::reg("uwx_pe_progress", "計算中 %1 %", "Computing %1 %");
    I18n::reg("uwx_pe_stopped", "中止しました。", "Stopped.");
    I18n::reg("uwx_pe_done", "%1 秒で計算しました。", "Computed in %1 s.");
    I18n::reg("uwx_pe_source", "PE、%1 Hz、音源の深さ %2 m", "PE, %1 Hz, source depth %2 m");
    I18n::reg("uwx_sv_none", "水中音響のカーネルがありません (未実装)。",
              "There is no underwater kernel for this (not implemented).");
    I18n::reg("uwx_curve_depth", "曲線の深度 [m]", "Depth of the curve [m]");
    I18n::reg("uwx_curve_src", "音源と同じ", "same as source");
    I18n::reg("uwx_curve_x", "距離 [km]", "Range [km]");
    I18n::reg("uwx_curve_y", "−TL [dB]", "−TL [dB]");
    I18n::reg("uwx_curve_note", "深度 %1 m。%2", "Depth %1 m. %2");
    // 海洋環境 / SSP
    I18n::reg("uwx_c0", "基準音速 c₀", "Reference speed c₀");
    I18n::reg("uwx_calc_value", "(計算値)", "(computed)");
    I18n::reg("uwx_sofar_depth", "→ SOFARチャネル深度 ~%1m",
              "→ SOFAR channel axis ≈ %1 m");
    I18n::reg("uwx_sofar_tip",
              "0 km の音速と音源の深さから、海面にも海底にも触れずに進む音の範囲を求めて、音速の表の下に出します。"
              "BELLHOP の計算には影響しません。",
              "Uses the profile at 0 km and the source depth to find the sound that travels without touching the surface or the "
              "bottom, shown under the sound-speed table. It does not affect the BELLHOP run.");
    I18n::reg("uwx_src_depth", "音源の深さ", "Source depth");
    I18n::reg("uwx_src_auto", "自動 (海底の深さの 10 %)", "Automatic (10 % of the bottom depth)");
    I18n::reg("uwx_src_tip", "0 にすると自動です。海底より深い値は、海底の 1 m 上として計算します。",
              "0 means automatic. A value below the bottom is taken as 1 m above it.");
    I18n::reg("uwx_sofar_none", "→ 音速の最小が海面か海底にあるので、SOFARチャネルはありません。",
              "→ No SOFAR channel: the sound speed is lowest at the surface or the bottom.");
    I18n::reg("uwx_sofar_trapped",
              "音源 (深さ %1 m、音速 %2 m/s) から水平 ±%3° 以内に出た音は、海面にも海底にも触れずに深さ %4〜%5 m の間を進みます。"
              "これより急な音は%6に触れます。",
              "Sound leaving the source (depth %1 m, %2 m/s) within ±%3° of horizontal stays between %4 and %5 m deep and touches "
              "neither the surface nor the bottom. Steeper sound reaches the %6.");
    I18n::reg("uwx_sofar_surface", "海面", "surface");
    I18n::reg("uwx_sofar_bottom", "海底", "bottom");
    I18n::reg("uwx_sofar_open", "音源 (深さ %1 m) から出た音は、どの角度でも海面か海底に触れます。音源を軸の深さに近づけると伝わりやすくなります。",
              "Sound from the source (depth %1 m) always reaches the surface or the bottom. Move the source towards the axis depth.");
    I18n::reg("uwx_sofar_fan", "いまの射出角 %1°〜%2° は、この範囲より広がっています。",
              "The present launch angles, %1° to %2°, extend beyond this range.");
    I18n::reg("uwx_sofar_crit", "臨界深度は %1 m で、海底はそれより %2 m 深い所にあります。海面の近くの音源でも、海底に触れない音が残ります。",
              "The critical depth is %1 m and the bottom is %2 m deeper, so even a source near the surface keeps sound that avoids "
              "the bottom.");
    I18n::reg("uwx_sofar_nocrit", "海底が浅く、音速が海面近くの値まで戻りません。海面の近くの音源の音は海底に触れます。",
              "The water is too shallow for the speed to return to its near-surface value, so sound from a source near the surface "
              "reaches the bottom.");
    I18n::reg("uwx_sofar_flat", "音速が距離で変わらず、海底が平らな場合の値です。",
              "These values hold for a flat bottom and a profile that does not change with range.");
    // 距離で変わる音速 (断面を足したときだけ .ssp を書く)
    I18n::reg("uws_at", "断面の位置", "Profile at");
    I18n::reg("uws_source", "0 km (音源の位置)", "0 km (at the source)");
    I18n::reg("uws_range", "音源からの距離", "Range from the source");
    I18n::reg("uws_add", "断面を追加", "Add a profile");
    I18n::reg("uws_drop", "断面を削除", "Delete the profile");
    I18n::reg("uws_csv", "CSV を読み込む…", "Load CSV…");
    I18n::reg("uws_one",
        "音速は、どの距離でも同じとして計算します。離れた位置の断面を追加すると、距離で変わる海になります。",
        "The sound speed is the same at every range. Add a profile at another range to make the sea change with range.");
    I18n::reg("uws_many",
        "%1 個の断面の間は、音速を距離で直線的に補います。いちばん遠い断面 (%2 km) より先は、その断面と同じです。"
        "図の濃い線が編集中の断面、薄い線がほかの距離の断面です。",
        "Between the %1 profiles the sound speed changes linearly with range. Beyond the farthest profile (%2 km) it stays "
        "the same. The dark line in the plot is the profile being edited; the pale lines are the others.");
    I18n::reg("uws_3d", "方位方向の広がりを計算するときは、伝搬方位と直角の向きには一様とみなします。",
              "With spreading in bearing, the sea is taken as uniform across the track.");
    I18n::reg("uws_csv_tip",
        "列は「距離 [km], 深さ [m], 音速 [m/s]」です。音速の代わりに「水温 [℃], 塩分」の 2 列でも読めます。"
        "距離の列が無ければ、断面 1 つとして読みます。",
        "Columns: range [km], depth [m], sound speed [m/s]. Two columns with temperature [°C] and salinity may replace the "
        "speed. Without a range column the file is read as one profile.");
    I18n::reg("uws_loaded", "%1 から、%2 個の断面 (%3 点) を読み込みました。", "Read %2 profiles (%3 points) from %1.");
    I18n::reg("uws_computed", "音速は水温と塩分から Mackenzie (1981) の式で求めました。",
              "The sound speed was computed from temperature and salinity (Mackenzie 1981).");
    I18n::reg("uws_e_open", "ファイルを開けませんでした。", "The file could not be opened.");
    I18n::reg("uws_e_large", "ファイルが大きすぎます (上限 32 MB)。", "The file is too large (limit 32 MB).");
    I18n::reg("uws_e_cols", "%1 行目: 列が足りないか、見出しから深さと音速 (または水温と塩分) の列を決められません。",
              "Line %1: columns are missing, or the depth and speed (or temperature and salinity) columns cannot be identified.");
    I18n::reg("uws_e_number", "%1 行目: 数値として読めない値があります。", "Line %1: a value is not a number.");
    I18n::reg("uws_e_range", "%1 行目: 距離が 0〜20000 km の範囲にありません。", "Line %1: the range is outside 0–20000 km.");
    I18n::reg("uws_e_depth", "%1 行目: 深さが 0〜12000 m の範囲にありません。", "Line %1: the depth is outside 0–12000 m.");
    I18n::reg("uws_e_speed", "%1 行目: 音速が 1000〜2000 m/s の範囲にありません。",
              "Line %1: the sound speed is outside 1000–2000 m/s.");
    I18n::reg("uws_e_water", "%1 行目: 水温か塩分が海水の範囲 (−4〜45 ℃、0〜45) にありません。",
              "Line %1: the temperature or salinity is outside −4–45 °C or 0–45.");
    I18n::reg("uws_e_empty", "データの行がありません。", "There are no data rows.");
    // 海洋環境 — 水温はモック (i18n.js uw_temp) が「水温 [℃] / Water temp [℃]」。
    // I18n.cpp の共通 uw_temp は旧表記なので、表示だけモックに合わせる。
    I18n::reg("uwx_temp", "水温 [℃]", "Water temp [℃]");
    // 海底特性
    I18n::reg("uwx_bottom_alpha", "吸収係数 α [dB/λ]", "Absorption α [dB/λ]");
    // 底質の種類 — モック (tabs.jsx の 底質 セレクタ) の 4 種 + 既存 .ofdx 値。
    I18n::reg("uwx_bottom_sand", "砂", "Sand");
    I18n::reg("uwx_bottom_silt", "シルト", "Silt");
    I18n::reg("uwx_bottom_clay", "粘土", "Clay");
    I18n::reg("uwx_bottom_rock", "岩盤", "Rock");
    I18n::reg("uwx_bottom_mud", "泥", "Mud");
    I18n::reg("uwx_bottom_gravel", "礫", "Gravel");
    // 海面
    I18n::reg("uwx_surface_section", "海面", "Sea surface");
    I18n::reg("uwx_wave_height", "波高 [m]", "Wave height [m]");
    I18n::reg("uwx_specular", "鏡面反射", "Specular reflection");
    I18n::reg("uwx_bragg", "粗さによる損失", "Loss due to roughness");
    I18n::reg("uwx_shape", "波の形を計算に入れる", "Include the shape of the waves");
    I18n::reg("uwx_shape_kind", "波の種類", "Kind of waves");
    I18n::reg("uwx_shape_wind", "風浪 (いろいろな波長が混ざる)", "Wind sea (a mix of wavelengths)");
    I18n::reg("uwx_shape_swell", "うねり (1 つの波長)", "Swell (a single wavelength)");
    I18n::reg("uwx_shape_length", "うねりの波長 [m]", "Swell wavelength [m]");
    I18n::reg("uwx_shape_short", "形にする最短の波長 [m]", "Shortest wavelength in the shape [m]");
    I18n::reg("uwx_shape_auto", "自動", "Automatic");
    I18n::reg("uwx_shape_seed", "波の並びの番号", "Number of the realization");
    I18n::reg("uwx_shape_x", "距離 [m]", "Range [m]");
    I18n::reg("uwx_shape_y", "高さ [m]", "Height [m]");
    I18n::reg("uwx_shape_wind_now",
              "いちばん強い波の波長は %1 m。波長 %2 m より長い波を形にします (波のエネルギーの %3 %)。",
              "The strongest waves are %1 m long. Waves longer than %2 m make up the shape (%3 % of the wave energy).");
    I18n::reg("uwx_shape_rest", "残りの短い波は、粗さ σ = %1 m として「粗さによる損失」に入ります。",
              "The shorter waves enter “Loss due to roughness” with sigma = %1 m.");
    I18n::reg("uwx_shape_lost",
              "残りの短い波 (σ = %1 m) は計算に入りません。入れるには「鏡面反射」を外して「粗さによる損失」を選んでください。",
              "The shorter waves (sigma = %1 m) are not included. To include them, clear “Specular reflection” and select "
              "“Loss due to roughness”.");
    I18n::reg("uwx_shape_none",
              "波長 %1 m より長い波がほとんど無いので、形にするものがありません。",
              "There are hardly any waves longer than %1 m, so there is nothing to include in the shape.");
    I18n::reg("uwx_shape_range", "計算する範囲では、山が %1 m、谷が %2 m です。",
              "Within the computed range the highest crest is %1 m and the lowest trough %2 m.");
    I18n::reg("uwx_shape_source", "音源 (深さ %1 m) が海面から出ています。深くしてください。",
              "The source (%1 m deep) is above the surface. Place it deeper.");
    I18n::reg("uwx_shape_plane", "波の形は、伝搬の次元が「鉛直面 1 枚 (2D)」のときだけ入ります。今の設定では平らな海面で計算します。",
              "The shape is used only with “One vertical plane (2D)”. With the present settings the surface is flat.");
    I18n::reg("uwx_shape_note",
              "▸ ある瞬間の海面を 1 通り作り、止まった反射面として扱います。波の山の線は伝搬の方位に直角と"
              "します (横へそれる散乱は入りません)。波の動きによる周波数のずれも入りません。番号を変えると、同じ波高で"
              "並びの違う海面になるので、いくつか計算すると結果のばらつきが分かります。BELLHOP には .ati ファイルで渡します。"
              "音の波長が波の山の丸みに比べて短くないときは、音線の計算が粗くなるので、PE と見比べてください。",
              "▸ One surface, frozen at an instant, is generated and used as the reflecting boundary. The crests run at right "
              "angles to the propagation bearing (no sideways scattering), and the frequency shift due to the motion is not "
              "included. Another number gives a different arrangement with the same wave height; computing several shows the "
              "spread of the results. BELLHOP receives it as an .ati file. When the acoustic wavelength is not short compared "
              "with the curvature of the crests, ray theory becomes coarse; compare with the PE.");
    // ソナー
    I18n::reg("uwx_sonar_dir", "ソナー指向性", "Sonar directivity");
    I18n::reg("uwx_dir_omni", "全方位", "Omni");
    I18n::reg("uwx_dir_dir", "指向性", "Directional");
    I18n::reg("uwx_dir_array", "アレイ", "Array");
    I18n::reg("uwx_dir_piston", "円形ピストン", "Circular piston");
    I18n::reg("uwx_beam_width", "ビーム幅 [°]", "Beamwidth [°]");
    // 伝搬損失 (TL)
    I18n::reg("uwx_tl_section", "伝搬損失 (TL)", "Transmission loss (TL)");
    I18n::reg("uwx_tl_spread", "距離依存損失", "Spreading loss");
    I18n::reg("uwx_tl_absorb", "吸収損失 (Thorp)", "Absorption loss (Thorp)");
    I18n::reg("uwx_tl_scatter", "散乱損失", "Scattering loss");
    I18n::reg("uwx_tl_surface", "海面ロス", "Sea-surface loss");
    I18n::reg("uwx_tl_range", "距離 [km]", "Range [km]");
    // 方位方向の広がり
    I18n::reg("uwx_prop", "伝搬の次元", "Dimensions");
    I18n::reg("uwx_prop_2d", "鉛直面 1 枚 (2D)", "One vertical plane (2D)");
    I18n::reg("uwx_prop_n2d", "方位ごとに 2D", "2D per bearing");
    I18n::reg("uwx_prop_3d", "3D (横の屈折を含む)", "3D (with horizontal refraction)");
    I18n::reg("uwx_bear_half", "方位の範囲 [±°]", "Bearing range [±°]");
    I18n::reg("uwx_bear_count", "受波する方位の数", "Receiver bearings");
    I18n::reg("uwx_bear_rays", "方位方向の射線", "Rays in bearing");
    I18n::reg("uwx_prop_tl_only",
              "▸ 射線・到達時間のモードでは鉛直面 1 枚で計算します。方位方向の広がりは"
              "伝搬損失 (コヒーレント / 非干渉) で使えます。",
              "▸ The eigenray and arrival modes compute one vertical plane. Bearings are "
              "available for transmission loss (coherent / incoherent).");
    I18n::reg("uwx_prop_ground_plan", "地形は %1 から読んだ面を使います。",
              "The terrain is the area read from %1.");
    I18n::reg("uwx_prop_ground_section",
              "地形は、断面を伝搬方位に直角な向きへ一様に延ばして使います。面の地形は"
              "海洋環境タブから渡せます。",
              "The section is extended uniformly at right angles to the track. A terrain "
              "area can be passed from the ocean environment tab.");
    I18n::reg("uwx_prop_ground_flat",
              "海底は平らなので、どの方位も同じ結果になります。",
              "The bottom is flat, so every bearing gives the same result.");
    I18n::reg("uwx_prop_n2d_note",
              "▸ 方位ごとに独立な %1 枚の鉛直面を計算します。横への曲がりは入りません。",
              "▸ Computes %1 independent vertical planes. Sideways bending is not included.");
    I18n::reg("uwx_prop_3d_note",
              "▸ 射線は上下 %1 × 方位 %2 = %3 本です。",
              "▸ Rays: %1 in elevation × %2 in bearing = %3.");
    I18n::reg("uwx_prop_heavy",
              "本数が多く、長い時間がかかります。周波数か距離を下げるか、射線の数を"
              "指定してください。",
              "This is a large number and will take long. Lower the frequency or range, or "
              "set the ray counts.");
    I18n::reg("uwx_plan_view", "上から見た TL (計算結果)", "TL seen from above (run result)");
    I18n::reg("uwx_plan_depth", "受波器の深度", "Receiver depth");
    I18n::reg("uwx_plan_note",
              "右が伝搬方位 (真北から %1°)、下がその右手側です。%2 方位 × %3 点、"
              "TL %4〜%5 dB。",
              "Right is the track (%1° from true north), down is to its right. %2 bearings "
              "× %3 points, TL %4–%5 dB.");
    // TL 断面 (.shd の可視化)
    I18n::reg("uwx_tl_view", "TL 断面 (計算結果)", "TL section (run result)");
    I18n::reg("uwx_tl_none", "未計算 — 「計算」を実行すると表示されます",
              "Not computed yet — run the solver to see it here");
    I18n::reg("uwx_tl_ok",
              "%1 × %2 点、TL %3〜%4 dB (TL = -20 log10|p|、小さいほど"
              "よく届く)。出所: %5",
              "%1 x %2 points, TL %3-%4 dB (TL = -20 log10|p|; smaller means "
              "better reach). Source: %5");
    I18n::reg("uwx_tl_err", "TL 断面を読めませんでした: %1",
              "Could not read the TL section: %1");
    I18n::reg("uwx_rx_sec", "受信波形", "Received waveform");
    I18n::reg("uwx_surf_note",
              "▸ 「粗さによる損失」を選ぶと、有義波高 Hs から海面の粗さ σ = Hs/4 を作り、海面で反射するたびに音圧を "
              "exp(−2 (kσ sinθ)²) 倍にします (θ は海面から測った角度)。角度ごとの表を .trc に書いて BELLHOP に読ませます。"
              "鏡面の方向へそろって返る成分だけの式なので、あちこちへ散った音は入りません。"
              "「鏡面反射」を選んでいるときは損失なしです。",
              "▸ With “Loss due to roughness”, the sea-surface roughness sigma = Hs/4 is derived from the significant wave "
              "height Hs, and each surface reflection multiplies the pressure by exp(-2 (k sigma sin(theta))^2), theta being "
              "the angle from the surface. The table over angle is written to a .trc file that BELLHOP reads. The formula "
              "covers only the part returned coherently in the specular direction; scattered sound is not included. With "
              "“Specular reflection” there is no loss.");
    I18n::reg("uwx_surf_now",
              "現在: σ = %1 m。反射 1 回の損失は 5° で %2 dB、15° で %3 dB、45° で %4 dB (%5 kHz)",
              "Now: sigma = %1 m. Loss per reflection: %2 dB at 5°, %3 dB at 15°, %4 dB at 45° (%5 kHz)");
    I18n::reg("uwx_surf_flat", "現在: 損失なし (σ = 0)", "Now: no loss (sigma = 0)");
    I18n::reg("uwx_over", "%1 以上", "over %1");
    I18n::reg("uwx_beam_note",
              "▸ 指向性を選ぶと射出角の扇を ±ビーム幅/2 と交差させます "
              "(現在: %1° 〜 %2°)。ビーム内の重み付けは一様です。",
              "▸ Choosing a directional source intersects the launch-angle fan "
              "with +/- half the beam width (now: %1 to %2 deg). The weighting "
              "inside the beam is uniform.");
    I18n::reg("uwx_beam_note_sbp",
              "▸ 指向パターンを .sbp で渡すので射出角の扇は絞りません "
              "(現在: %1° 〜 %2°)。扇で切ると主ローブの外が完全に消えて"
              "しまうため、代わりに角度ごとの相対レベルで重み付けします。",
              "▸ The pattern is passed as a .sbp file, so the launch-angle fan "
              "is not narrowed (now: %1 to %2 deg). Clipping the fan would "
              "remove everything outside the main lobe; the per-angle level "
              "does the weighting instead.");
    I18n::reg("uwx_sbp_use", "指向パターンを .sbp で渡す",
              "Pass the beam pattern as a .sbp file");
    // 計測パターンの取り込み
    I18n::reg("uwx_sbp_load", "計測パターンを読み込む (CSV)…",
              "Load a measured pattern (CSV)...");
    I18n::reg("uwx_sbp_clear", "計測パターンを外す", "Drop the measured pattern");
    I18n::reg("uwx_sbp_load_tip",
              "1 行 1 点の「角度 [deg], 相対レベル [dB]」。区切りはカンマ・"
              "タブ・空白のいずれでもよく、# ! ; で始まる行は註釈として"
              "読み飛ばします。取り込むとピークが 0 dB になるよう平行移動し"
              "(平行移動量は表示します)、以降は閉形式ではなくこの表を .sbp へ"
              "書きます。",
              "One point per line: angle [deg], relative level [dB]. Commas, "
              "tabs or spaces all work as separators, and lines starting with "
              "# ! ; are skipped as comments. On import the peak is shifted to "
              "0 dB (the shift is reported), and from then on this table -- not "
              "the closed form -- is written to the .sbp file.");
    I18n::reg("uwx_sbp_meas",
              "計測パターン %1 — %2 点、%3° 〜 %4°。ピークを 0 dB へ %5 dB "
              "平行移動しました。この表をそのまま .sbp へ書きます "
              "(閉形式の指向性・ビーム幅は使いません)。",
              "Measured pattern %1 -- %2 points, %3 deg to %4 deg. The peak was "
              "shifted by %5 dB to 0 dB. This table is written to the .sbp file "
              "as-is (the closed-form directivity and beam width are not used).");
    I18n::reg("uwx_sbp_meas_err", "読み込めませんでした: %1",
              "Could not read the file: %1");
    I18n::reg("uwx_sbp_meas_ok", "%1 から %2 点を取り込みました",
              "Imported %2 points from %1");
    I18n::reg("uwx_sbp_plot_x", "軸からの角 [deg]", "Angle from axis [deg]");
    I18n::reg("uwx_sbp_plot_y", "相対レベル [dB]", "Relative level [dB]");
    I18n::reg("uwx_sbp_gauss",
              "ガウス開口 (端を弱めた送波器)。サイドローブを持ちません。"
              "半値全幅 %1°、表 %2 点 (刻み %3°)。等価幅 %4 (sinθ)",
              "Gaussian aperture (an apodised projector); no sidelobes. "
              "-3 dB width %1 deg, table %2 points (step %3 deg). "
              "Equivalent width %4 in sin(theta)");
    I18n::reg("uwx_sbp_line",
              "一様励振の直線開口。第 1 サイドローブ %1 dB、第 1 ヌルは "
              "%2。半値全幅 %3°、表 %4 点 (刻み %5°)。等価幅 %6 (sinθ)",
              "Uniform line aperture. First sidelobe %1 dB, first null at %2. "
              "-3 dB width %3 deg, table %4 points (step %5 deg). "
              "Equivalent width %6 in sin(theta)");
    I18n::reg("uwx_sbp_piston",
              "無限バフル中の一様な円形ピストン (2J₁(u)/u)。第 1 サイドローブ %1 dB、"
              "第 1 ヌルは %2。半値全幅 %3°、表 %4 点 (刻み %5°)。等価幅 %6 (sinθ)。"
              "ビーム軸まわりに軸対称な形を、鉛直面の断面として渡します。",
              "Uniform circular piston in an infinite baffle (2 J1(u)/u). First "
              "sidelobe %1 dB, first null at %2. -3 dB width %3 deg, table %4 "
              "points (step %5 deg). Equivalent width %6 in sin(theta). The "
              "pattern is axisymmetric about the beam axis; its vertical cut is "
              "what is passed.");
    I18n::reg("uwx_sbp_null_at", "%1° (sinθ = %2)", "%1 deg (sin theta = %2)");
    I18n::reg("uwx_sbp_null_none", "可視域の外", "outside the visible region");
    I18n::reg("uwx_sbp_off",
              "指向パターンは渡しません (無指向、または .sbp を使わない設定)。"
              "「指向性」「アレイ」「円形ピストン」のどれかを選んでから有効にしてください。",
              "No beam pattern is passed (omnidirectional, or the .sbp option "
              "is off). Select “directional”, “array” or “circular piston” first, then enable it.");
    I18n::reg("uwx_sbp_dbnote",
              " ※ .sbp の dB は 10^(dB/20) で振幅に戻されます "
              "(表の見出しは Power ですが振幅の dB です)。表の間は振幅で"
              "線形補間されるので、刻みは半値全幅の 1/8 以下にしています。",
              " Note: the dB in a .sbp file is converted with 10^(dB/20), i.e. "
              "it is an amplitude dB despite the “Power” heading in the "
              "printout. Values are interpolated linearly in amplitude, so the "
              "step is kept at or below one eighth of the -3 dB width.");
    I18n::reg("uwx_tl_note",
              "▸ 幾何拡散は BELLHOP の解に内在するので切り替えられません。"
              "体積吸収は Thorp の式で、選ぶと SSPOPT に 'T' が付きます。"
              "散乱・海面反射損失は海面の節の σ で決まるので、ここでは状態を"
              "表示するだけです。",
              "▸ Geometric spreading is inherent in the BELLHOP solution and "
              "cannot be switched off. Volume absorption uses Thorp's formula "
              "and adds 'T' to SSPOPT. Scattering and surface-reflection loss "
              "are governed by sigma in the sea-surface section, so they are "
              "shown here as state only.");
    I18n::reg("uwx_tl_fixed", "BELLHOP の解に内在します (切り替えられません)",
              "Inherent in the BELLHOP solution (cannot be switched off)");
    I18n::reg("uwx_tl_from_surface",
              "海面の節の設定 (粗さ σ) で決まります",
              "Determined by the sea-surface section (roughness sigma)");
    I18n::reg("uwx_uw_solver",
              "FDTD とハイブリッド (水中音響のカーネルがありません)",
              "FDTD and hybrid (there is no underwater kernel)");
    I18n::reg("uwx_uw_solver_ok",
              "BELLHOP の設定 (上部の実行ボタン) と PE の設定 (このタブのボタン)",
              "the BELLHOP settings (run button at the top) and the PE settings (button in "
              "this tab)");
    I18n::reg("uw_ax_depth", "深さ [m]", "depth [m]");
    I18n::reg("uw_flat_bottom", "平らな海底", "flat bottom");
    I18n::reg("uw_flt_table", "表 (*.csv *.txt *.dat);;すべてのファイル (*)",
              "CSV / text (*.csv *.txt *.dat);;All files (*)");
    return true;
}();

// mock の CSS クラス相当 (最小限のスタイル)
;
const char kMuted[] = "color:#888888;";
const char kAccUw[] = "#1E6FBF";     // styles.css --acc-underwater

QLabel *mutedLabel(const QString &text, QWidget *parent)
{
    auto *l = new QLabel(text, parent);
    l->setStyleSheet(kMuted);
    l->setWordWrap(true);
    return l;
}

QCheckBox *makeCheck(const QString &text, bool on, QWidget *parent)
{
    auto *c = new QCheckBox(text, parent);
    c->setChecked(on);
    return c;
}

// <Seg> 相当: 少数選択肢の排他選択 → QComboBox
QComboBox *makeSeg(QWidget *parent, const QStringList &items, int current)
{
    auto *c = new QComboBox(parent);
    c->addItems(items);
    c->setCurrentIndex(current);
    return c;
}

QDoubleSpinBox *makeSpin(QWidget *parent, double lo, double hi, double value,
                         int decimals)
{
    auto *w = new QDoubleSpinBox(parent);
    w->setRange(lo, hi);
    w->setDecimals(decimals);
    w->setValue(value);
    w->setMaximumWidth(120);
    return w;
}

// 海水の音速 (Mackenzie 1981, z = 0 の基準値)。
//   c = 1448.96 + 4.591T − 5.304e-2 T² + 2.374e-4 T³ + 1.340(S−35)
//     − 1.025e-2 T(S−35)
// mock は静的な表示値 (1500.3 m/s) だが、ここでは水温・塩分から実際に計算する。
double refSoundSpeed(double T, double S)
{
    return 1448.96 + 4.591 * T - 5.304e-2 * T * T + 2.374e-4 * T * T * T
         + 1.340 * (S - 35.0) - 1.025e-2 * T * (S - 35.0);
}

} // namespace

// ── UwTlView — TL 断面 (.shd) のヒートマップ ────────────────────────────────
UwTlView::UwTlView(QWidget *parent)
    : QWidget(parent)
{
    setMinimumSize(320, 190);
}

void UwTlView::clear()
{
    m_tl.clear();
    m_nz = m_nr = 0;
    m_caption.clear();
    update();
}

void UwTlView::setField(const ShdField &f, double rangeMax_km,
                        double depthMax_m, const QString &caption)
{
    m_tl = f.tl_dB;
    m_nz = f.nrz;
    m_nr = f.nrr;
    m_lo = f.minTL;
    m_hi = f.maxTL;
    m_rangeMax = rangeMax_km;
    m_depthMax = depthMax_m;
    m_caption = caption;
    update();
}

void UwTlView::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), palette().base());
    p.setPen(QPen(palette().mid().color(), 1));
    p.drawRect(rect().adjusted(0, 0, -1, -1));
    QFont f = p.font();
    f.setPointSizeF(7.5);
    p.setFont(f);
    if (m_nz < 2 || m_nr < 2) {
        p.setPen(palette().mid().color());
        p.drawText(rect(), Qt::AlignCenter, I18n::tr("uwx_tl_none"));
        return;
    }
    const QRectF plot(40, 16, width() - 52, height() - 34);
    // 表示レンジは有効値の下端から 60 dB (慣用の TL カラースケール幅)
    const double lo = m_lo, hi = qMin(m_hi, m_lo + 60.0);
    for (int y = 0; y < int(plot.height()); ++y) {
        const int iz = qBound(0, int(double(y) / plot.height() * m_nz), m_nz - 1);
        for (int x = 0; x < int(plot.width()); ++x) {
            const int ir = qBound(0, int(double(x) / plot.width() * m_nr), m_nr - 1);
            const float tl = m_tl[qsizetype(iz) * m_nr + ir];
            QColor c;
            if (tl >= ShdField::kNoField) {
                c = palette().base().color();      // 到達なし
            } else {
                // TL が小さい (よく届く) ほど暖色。jet 風の 4 区間
                const double t = qBound(0.0, (hi - tl) / qMax(1.0, hi - lo), 1.0);
                c = QColor::fromHsvF((1.0 - t) * 0.66, 0.85, 0.35 + 0.6 * t);
            }
            p.setPen(c);
            p.drawPoint(int(plot.left()) + x, int(plot.top()) + y);
        }
    }
    p.setPen(QPen(palette().mid().color(), 1));
    p.drawRect(plot);
    p.setPen(palette().text().color());
    p.drawText(QPointF(4, plot.top() + 8), QStringLiteral("0 m"));
    p.drawText(QPointF(4, plot.bottom()),
               QStringLiteral("%1 m").arg(m_depthMax, 0, 'f', 0));
    p.drawText(QPointF(plot.left(), height() - 4), QStringLiteral("0 km"));
    p.drawText(QRectF(plot.left(), height() - 14, plot.width(), 12),
               Qt::AlignRight | Qt::AlignVCenter,
               QStringLiteral("%1 km").arg(m_rangeMax, 0, 'f', 1));
    p.setPen(palette().mid().color());
    p.drawText(QRectF(plot.left(), 1, plot.width(), 14),
               Qt::AlignRight | Qt::AlignVCenter, m_caption);
}

// ── UwPlanView — 上から見た TL ──────────────────────────────────────────────
UwPlanView::UwPlanView(QWidget *parent)
    : QWidget(parent)
{
    setMinimumSize(320, 260);
}

void UwPlanView::clear()
{
    m_tl.clear();
    m_nb = m_nr = 0;
    update();
}

void UwPlanView::setField(const ShdField &f, double half_deg, double rangeMin_km,
                          double rangeMax_km)
{
    m_tl = f.tl_dB;
    m_nb = f.nrz;
    m_nr = f.nrr;
    m_lo = f.minTL;
    m_half = half_deg * M_PI / 180.0;
    m_r0 = rangeMin_km;
    m_r1 = rangeMax_km;
    update();
}

void UwPlanView::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), palette().base());
    p.setPen(QPen(palette().mid().color(), 1));
    p.drawRect(rect().adjusted(0, 0, -1, -1));
    if (m_nb < 2 || m_nr < 2 || !(m_r1 > m_r0) || !(m_half > 0)) return;
    // 扇を囲む矩形 [x0, 1] × [−yMax, yMax] (最大距離 = 1) を収める
    const double x0 = qMin(0.0, std::cos(m_half));
    const double yMax = m_half >= M_PI / 2 ? 1.0 : std::sin(m_half);
    const double scale = qMin((width() - 20) / (1.0 - x0), (height() - 20) / (2.0 * yMax));
    const double cx = 0.5 * width() - scale * 0.5 * (1.0 + x0), cy = 0.5 * height();
    QImage img(size(), QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    for (int py = 0; py < height(); ++py) {
        QRgb *row = reinterpret_cast<QRgb *>(img.scanLine(py));
        for (int px = 0; px < width(); ++px) {
            const double x = (px + 0.5 - cx) / scale, y = (py + 0.5 - cy) / scale;
            const double r = std::hypot(x, y), a = std::atan2(y, x);
            if (r > 1.0 || std::fabs(a) > m_half) continue;
            const double km = r * m_r1;
            if (km < m_r0) continue;
            const int ib = qBound(0, qRound((a / m_half + 1.0) * 0.5 * (m_nb - 1)), m_nb - 1);
            const int ir = qBound(0, qRound((km - m_r0) / (m_r1 - m_r0) * (m_nr - 1)), m_nr - 1);
            const float tl = m_tl[qsizetype(ib) * m_nr + ir];
            if (tl >= ShdField::kNoField) continue;
            const double t = qBound(0.0, (m_lo + 60.0 - tl) / 60.0, 1.0);
            row[px] = QColor::fromHsvF(float((1.0 - t) * 0.66), 0.85f,
                                       float(0.35 + 0.6 * t)).rgb();
        }
    }
    p.drawImage(0, 0, img);
    p.setRenderHint(QPainter::Antialiasing);
    QPolygonF edge;
    edge << QPointF(cx, cy);
    for (int i = 0; i <= 90; ++i) {
        const double a = m_half * (i / 45.0 - 1.0);
        edge << QPointF(cx + scale * std::cos(a), cy + scale * std::sin(a));
    }
    p.drawPolygon(edge);
    QFont f = p.font();
    f.setPointSizeF(7.5);
    p.setFont(f);
    p.setPen(palette().text().color());
    p.drawText(QPointF(qMin(cx + scale + 3, width() - 48.0), cy - 3),
               QStringLiteral("%1 km").arg(m_r1, 0, 'f', 1));
}

// ── UwSspPlot ───────────────────────────────────────────────────────────────
UwSspPlot::UwSspPlot(QWidget *parent)
    : QWidget(parent)
{
    setMinimumSize(310, 130);
}

void UwSspPlot::setProfile(const QVector<QPointF> &pts, const QVector<QVector<QPointF>> &others)
{
    m_pts = pts;
    m_others = others;
    update();
}

void UwSspPlot::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), palette().base());

    const QRectF plot(46, 10, width() - 58, height() - 40);
    p.setPen(QPen(palette().mid().color(), 1));
    p.drawRect(plot);

    // mock の xRange=[1480,1540] / yRange=[5000,0] を既定とし、外れる点は含める
    double cLo = 1480, cHi = 1540, dMax = 5000;
    const auto include = [&](const QVector<QPointF> &pts) {
        for (const QPointF &pt : pts) {
            cLo = std::min(cLo, pt.x() - 5.0);
            cHi = std::max(cHi, pt.x() + 5.0);
            dMax = std::max(dMax, pt.y());
        }
    };
    include(m_pts);
    for (const QVector<QPointF> &o : m_others) include(o);
    if (cHi <= cLo) cHi = cLo + 1.0;
    if (dMax <= 0) dMax = 1.0;

    auto X = [&](double c) {
        return plot.left() + (c - cLo) / (cHi - cLo) * plot.width();
    };
    auto Y = [&](double d) { return plot.top() + d / dMax * plot.height(); };

    QFont f = p.font();
    f.setPointSizeF(7.5);
    p.setFont(f);
    for (int i = 0; i <= 4; ++i) {
        const double gc = cLo + (cHi - cLo) * i / 4.0;
        const double gd = dMax * i / 4.0;
        p.setPen(QPen(palette().midlight().color(), 1, Qt::DotLine));
        p.drawLine(QPointF(X(gc), plot.top()), QPointF(X(gc), plot.bottom()));
        p.drawLine(QPointF(plot.left(), Y(gd)), QPointF(plot.right(), Y(gd)));
        p.setPen(palette().text().color());
        p.drawText(QRectF(X(gc) - 30, plot.bottom() + 2, 60, 12), Qt::AlignCenter,
                   QString::number(gc, 'g', 5));
        p.drawText(QRectF(0, Y(gd) - 6, plot.left() - 4, 12),
                   Qt::AlignRight | Qt::AlignVCenter, QString::number(gd, 'g', 4));
    }

    QColor pale(kAccUw);
    pale.setAlpha(90);
    p.setPen(QPen(pale, 1.2));
    for (const QVector<QPointF> &o : m_others)
        for (int i = 1; i < o.size(); ++i)
            p.drawLine(QPointF(X(o[i - 1].x()), Y(o[i - 1].y())), QPointF(X(o[i].x()), Y(o[i].y())));

    // プロファイル (深度は下向き)
    p.setPen(QPen(QColor(kAccUw), 1.8));
    QPainterPath path;
    for (int i = 0; i < m_pts.size(); ++i) {
        const QPointF sp(X(m_pts[i].x()), Y(m_pts[i].y()));
        if (i == 0) path.moveTo(sp); else path.lineTo(sp);
    }
    p.drawPath(path);
    p.setBrush(QColor(kAccUw));
    for (const QPointF &pt : m_pts)
        p.drawEllipse(QPointF(X(pt.x()), Y(pt.y())), 2.2, 2.2);
    p.setBrush(Qt::NoBrush);

    // 軸ラベル
    p.setPen(palette().text().color());
    p.drawText(QRectF(plot.left(), height() - 15, plot.width(), 14),
               Qt::AlignCenter, I18n::tr("uw_speed"));
    p.save();
    p.translate(10, plot.center().y());
    p.rotate(-90);
    p.drawText(QRectF(-60, -6, 120, 12), Qt::AlignCenter,
               I18n::tr("uw_ax_depth"));
    p.restore();
}

// ── UnderwaterTab ───────────────────────────────────────────────────────────
// PE の計算 1 回ぶん (計算するスレッドと共有する)
struct UnderwaterTab::PeJob {
    acoustics::pe::Input in;
    TlSet   out;
    QString source;
    std::atomic<bool> stop{ false };
    std::atomic<int>  percent{ 0 };
    bool    cancelled = false, tooLarge = false;
    QElapsedTimer clock;
};

UnderwaterTab::UnderwaterTab(Project *project, QWidget *parent)
    : QScrollArea(parent), m_p(project)
{
    auto *body = new QWidget(this);
    auto *v = new QVBoxLayout(body);
    v->setContentsMargins(8, 8, 8, 8);
    v->setSpacing(8);

    // ソルバー / Solver (mock の先頭セクション) — 選択に応じた説明文 +
    // 条件付きパラメータ。.ofdx に対応フィールドが無いのでローカル状態。
    auto *sv = new SectionBox(I18n::tr("uwx_solver_section"), body);
    m_solver = makeSeg(sv, { I18n::tr("uwx_sv_fdtd"), I18n::tr("uwx_sv_bellhop"),
                             I18n::tr("uwx_sv_pe"), I18n::tr("uwx_sv_hybrid") }, 1);
    m_solver->setObjectName("uwx_solver");
    if (auto *model = qobject_cast<QStandardItemModel *>(m_solver->model()))
        for (const int i : { 0, 3 }) {
            model->item(i)->setEnabled(false);
            model->item(i)->setToolTip(I18n::tr("uwx_sv_none"));
        }
    sv->vbox()->addWidget(m_solver);
    m_solverDesc = mutedLabel(QString(), sv);
    sv->vbox()->addWidget(m_solverDesc);

    m_bellhopPanel = new QWidget(sv);
    auto *bhForm = new QFormLayout(m_bellhopPanel);
    bhForm->setContentsMargins(0, 0, 0, 0);
    bhForm->setHorizontalSpacing(8);
    bhForm->setVerticalSpacing(4);
    m_numRays = new QSpinBox(m_bellhopPanel);
    // 0 = NBEAMS 自動 (カーネルが決める) — 従来の .env と同じ既定
    m_numRays->setRange(0, 10000000);
    m_numRays->setSpecialValueText(I18n::tr("uwx_rays_auto"));
    m_numRays->setValue(0);
    m_numRays->setMaximumWidth(120);
    bhForm->addRow(I18n::tr("uwx_num_rays"), m_numRays);
    m_beamType = makeSeg(m_bellhopPanel, { I18n::tr("uwx_beam_geom"),
                                           I18n::tr("uwx_beam_gauss"),
                                           I18n::tr("uwx_beam_hat") }, 0);
    bhForm->addRow(I18n::tr("uwx_beam_type"), m_beamType);
    m_angMin = makeSpin(m_bellhopPanel, -90, 90, -45, 0);
    m_angMax = makeSpin(m_bellhopPanel, -90, 90, 45, 0);
    auto *angRow = new QHBoxLayout();
    angRow->addWidget(m_angMin);
    angRow->addWidget(new QLabel(QStringLiteral("~"), m_bellhopPanel));
    angRow->addWidget(m_angMax);
    angRow->addStretch(1);
    bhForm->addRow(I18n::tr("uwx_angle_range"), angRow);
    m_calcMode = makeSeg(m_bellhopPanel, { I18n::tr("uwx_mode_eigen"),
                                           I18n::tr("uwx_mode_coher"),
                                           I18n::tr("uwx_mode_incoh"),
                                           I18n::tr("uwx_mode_arr") }, 1);
    bhForm->addRow(I18n::tr("uwx_calc_mode"), m_calcMode);
    m_prop = makeSeg(m_bellhopPanel, { I18n::tr("uwx_prop_2d"), I18n::tr("uwx_prop_n2d"),
                                       I18n::tr("uwx_prop_3d") }, 0);
    m_prop->setObjectName("uwx_prop");
    bhForm->addRow(I18n::tr("uwx_prop"), m_prop);
    m_bearHalf = makeSpin(m_bellhopPanel, 1, 170, 60, 0);
    m_bearCount = new QSpinBox(m_bellhopPanel);
    m_bearCount->setRange(3, 361);
    m_bearCount->setSingleStep(2);
    m_bearCount->setMaximumWidth(120);
    m_bearRays = new QSpinBox(m_bellhopPanel);
    m_bearRays->setRange(0, 1000000);
    m_bearRays->setSpecialValueText(I18n::tr("uwx_rays_auto"));
    m_bearRays->setMaximumWidth(120);
    bhForm->addRow(I18n::tr("uwx_bear_half"), m_bearHalf);
    bhForm->addRow(I18n::tr("uwx_bear_count"), m_bearCount);
    bhForm->addRow(I18n::tr("uwx_bear_rays"), m_bearRays);
    m_propNote = mutedLabel(QString(), m_bellhopPanel);
    m_propNote->setWordWrap(true);
    m_propNote->setObjectName("uwx_prop_note");
    bhForm->addRow(m_propNote);
    sv->vbox()->addWidget(m_bellhopPanel);

    // TL 断面 (計算結果) — .shd を読めたときだけ中身が入る
    auto *tlBox = new SectionBox(I18n::tr("uwx_tl_view"), sv);
    m_tlView = new UwTlView(tlBox);
    tlBox->vbox()->addWidget(m_tlView);
    m_tlNote = mutedLabel(I18n::tr("uwx_tl_none"), tlBox);
    tlBox->vbox()->addWidget(m_tlNote);
    m_tlCurve = new MiniPlot(tlBox);
    m_tlCurve->setMinimumHeight(150);
    m_tlCurve->setLabels(I18n::tr("uwx_curve_x"), I18n::tr("uwx_curve_y"));
    tlBox->vbox()->addWidget(m_tlCurve);
    m_curveDepth = makeSpin(tlBox, 0.0, 12000.0, 0.0, 1);
    m_curveDepth->setObjectName("uwx_curve_depth");
    m_curveDepth->setSpecialValueText(I18n::tr("uwx_curve_src"));
    tlBox->form()->addRow(I18n::tr("uwx_curve_depth"), m_curveDepth);
    m_curveNote = mutedLabel(QString(), tlBox);
    tlBox->vbox()->addWidget(m_curveNote);
    connect(m_curveDepth, &QDoubleSpinBox::valueChanged, this, &UnderwaterTab::updateTlCurve);
    sv->vbox()->addWidget(tlBox);
    auto *planBox = new SectionBox(I18n::tr("uwx_plan_view"), sv);
    m_planView = new UwPlanView(planBox);
    planBox->vbox()->addWidget(m_planView);
    m_planDepth = new QComboBox(planBox);
    planBox->form()->addRow(I18n::tr("uwx_plan_depth"), m_planDepth);
    m_planNote = mutedLabel(QString(), planBox);
    m_planNote->setWordWrap(true);
    planBox->vbox()->addWidget(m_planNote);
    m_planBox = planBox;
    m_planBox->hide();
    connect(m_planDepth, &QComboBox::currentIndexChanged, this, &UnderwaterTab::showPlan);
    sv->vbox()->addWidget(planBox);

    {
        auto *rxBox = new SectionBox(I18n::tr("uwx_rx_sec"), sv);
        m_reception = new ReceptionPanel(project, rxBox);
        rxBox->vbox()->addWidget(m_reception);
        connect(m_reception, &ReceptionPanel::wavExported, this, &UnderwaterTab::receivedIrExported);
        sv->vbox()->addWidget(rxBox);
    }

    m_pePanel = new QWidget(sv);
    auto *peForm = new QFormLayout(m_pePanel);
    peForm->setContentsMargins(0, 0, 0, 0);
    peForm->setHorizontalSpacing(8);
    peForm->setVerticalSpacing(4);
    peForm->addRow(I18n::tr("uwx_pe_algo"),
                   new QLabel(I18n::tr("uwx_pe_pade").arg(acoustics::pe::kTerms), m_pePanel));
    m_peAngular = makeSpin(m_pePanel, 5, 80, 30, 0);
    peForm->addRow(I18n::tr("uwx_pe_angular"), m_peAngular);
    m_peFine = makeCheck(I18n::tr("uwx_pe_fine"), false, m_pePanel);
    peForm->addRow(m_peFine);
    m_peNote = mutedLabel(QString(), m_pePanel);
    m_peNote->setObjectName("uwx_pe_note");
    peForm->addRow(m_peNote);
    auto *peRow = new QHBoxLayout();
    peRow->setSpacing(8);
    m_peRun = new QPushButton(I18n::tr("uwx_pe_run"), m_pePanel);
    m_peRun->setObjectName("uwx_pe_run");
    m_peStatus = mutedLabel(QString(), m_pePanel);
    m_peStatus->setObjectName("uwx_pe_status");
    peRow->addWidget(m_peRun);
    peRow->addWidget(m_peStatus, 1);
    peForm->addRow(peRow);
    connect(m_peRun, &QPushButton::clicked, this, &UnderwaterTab::runPe);
    m_peTimer = new QTimer(this);
    m_peTimer->setInterval(200);
    // パネルは TL 断面より上に置く (実行した結果がすぐ下に出る)
    sv->vbox()->insertWidget(sv->vbox()->indexOf(tlBox), m_pePanel);
    sv->vbox()->addWidget(tabhelp::unwiredNote(sv, I18n::tr("uwx_uw_solver"), I18n::tr("uwx_uw_solver_ok")));
    v->addWidget(sv);

    // environment
    auto *se = new SectionBox(I18n::tr("uw_env"), body);
    m_temp = new QDoubleSpinBox(se);
    m_temp->setRange(-2, 40);
    m_salinity = new QDoubleSpinBox(se);
    m_salinity->setRange(0, 45);
    m_sofar = new QCheckBox(se);
    se->form()->addRow(I18n::tr("uwx_temp"), m_temp);
    se->form()->addRow(I18n::tr("uw_salinity"), m_salinity);
    // 基準音速 c₀ — 水温・塩分からの計算値 (mock の「基準音速 c₀ … (計算値)」)
    m_c0 = new QLabel(se);
    m_c0->setStyleSheet(Theme::monoQss());
    auto *c0Row = new QHBoxLayout();
    c0Row->addWidget(m_c0);
    c0Row->addWidget(mutedLabel(I18n::tr("uwx_calc_value"), se));
    c0Row->addStretch(1);
    se->form()->addRow(I18n::tr("uwx_c0"), c0Row);
    m_sofar->setObjectName(QStringLiteral("uwSofar"));
    m_sofar->setToolTip(I18n::tr("uwx_sofar_tip"));
    se->form()->addRow(I18n::tr("uw_sofar"), m_sofar);
    v->addWidget(se);

    // SSP table
    auto *sp = new SectionBox(I18n::tr("uw_ssp"), body);
    m_sspAt = new QComboBox(sp);
    m_sspAt->setObjectName(QStringLiteral("uws_at"));
    m_sspRange = new QDoubleSpinBox(sp);
    m_sspRange->setObjectName(QStringLiteral("uws_range"));
    m_sspRange->setRange(0.0, 20000.0);
    m_sspRange->setDecimals(3);
    m_sspRange->setSuffix(QStringLiteral(" km"));
    m_sspRange->setKeyboardTracking(false);
    auto *at = new QFormLayout();
    at->addRow(I18n::tr("uws_at"), m_sspAt);
    at->addRow(I18n::tr("uws_range"), m_sspRange);
    sp->vbox()->addLayout(at);
    auto *sections = new QHBoxLayout();
    auto *sectionAdd = new QPushButton(I18n::tr("uws_add"), sp);
    sectionAdd->setObjectName(QStringLiteral("uws_add"));
    m_sspDrop = new QPushButton(I18n::tr("uws_drop"), sp);
    m_sspDrop->setObjectName(QStringLiteral("uws_drop"));
    auto *csv = new QPushButton(I18n::tr("uws_csv"), sp);
    csv->setToolTip(I18n::tr("uws_csv_tip"));
    sections->addWidget(sectionAdd);
    sections->addWidget(m_sspDrop);
    sections->addWidget(csv);
    sections->addStretch(1);
    sp->vbox()->addLayout(sections);
    m_sspNote = mutedLabel(QString(), sp);
    m_sspNote->setObjectName(QStringLiteral("uws_note"));
    sp->vbox()->addWidget(m_sspNote);
    m_ssp = new QTableWidget(0, 2, sp);
    m_ssp->setHorizontalHeaderLabels({ I18n::tr("uw_depth"), I18n::tr("uw_speed") });
    m_ssp->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_ssp->verticalHeader()->setDefaultSectionSize(22);
    m_ssp->setMinimumHeight(140);
    sp->vbox()->addWidget(m_ssp);
    auto *row = new QHBoxLayout();
    auto *add = new QPushButton(I18n::tr("p2_add"), sp);
    auto *del = new QPushButton(I18n::tr("p2_del"), sp);
    row->addWidget(add); row->addWidget(del); row->addStretch(1);
    sp->vbox()->addLayout(row);
    // SOFAR チャネル軸 (音速最小の深度) — mock の「→ SOFARチャネル深度 ~1200m」
    m_sofarHint = mutedLabel(QString(), sp);
    m_sofarHint->setObjectName(QStringLiteral("uwSofarHint"));
    m_sofarHint->setWordWrap(true);
    sp->vbox()->addWidget(m_sofarHint);
    // 音速プロファイル図 (mock の MiniPlot, 深度下向き)
    m_sspPlot = new UwSspPlot(sp);
    sp->vbox()->addWidget(m_sspPlot);
    v->addWidget(sp);

    // seabed
    auto *sb = new SectionBox(I18n::tr("uw_bottom"), body);
    m_bottomType = new QComboBox(sb);
    // 表示ラベルはモックの語彙 (砂/シルト/粘土/岩盤)、保存値は .ofdx の
    // bottom_type と互換の英小文字コード (OceanEnvironmentTab も "sand"/"mud" を
    // 書く) を itemData に持たせる。既存コード mud/gravel はモック外だが温存。
    struct BottomKind { const char *code; const char *key; };
    static const BottomKind kBottoms[] = {
        { "sand",   "uwx_bottom_sand"   },   // ← モックの 4 種 (この順)
        { "silt",   "uwx_bottom_silt"   },
        { "clay",   "uwx_bottom_clay"   },
        { "rock",   "uwx_bottom_rock"   },
        { "mud",    "uwx_bottom_mud"    },   // ← 既存 .ofdx 値 (モック外)
        { "gravel", "uwx_bottom_gravel" }
    };
    for (const BottomKind &b : kBottoms)
        m_bottomType->addItem(I18n::tr(b.key), QString::fromLatin1(b.code));
    m_bottomC = new QDoubleSpinBox(sb);
    m_bottomC->setRange(1000, 6000);
    m_bottomRho = new QDoubleSpinBox(sb);
    m_bottomRho->setRange(1000, 4000);
    sb->form()->addRow(I18n::tr("uw_bottom_type"), m_bottomType);
    sb->form()->addRow(I18n::tr("uw_bottom_c"), m_bottomC);
    sb->form()->addRow(I18n::tr("uw_bottom_rho"), m_bottomRho);
    // 底質の吸収係数 α [dB/λ] — .ofdx "bottom_alpha_db_lambda" へ永続化し、
    // BellhopIO が底質ハーフスペース行の減衰として .env へ出力する (配線済み)。
    m_bottomAlpha = makeSpin(sb, 0.0, 20.0, 0.5, 2);
    sb->form()->addRow(I18n::tr("uwx_bottom_alpha"), m_bottomAlpha);
    v->addWidget(sb);

    // 海面 / Sea surface (mock 追加分) — すべてローカル状態
    auto *ssf = new SectionBox(I18n::tr("uwx_surface_section"), body);
    m_waveHeight = makeSpin(ssf, 0.0, 30.0, 1.5, 1);
    ssf->form()->addRow(I18n::tr("uwx_wave_height"), m_waveHeight);
    m_surfSpecular = makeCheck(I18n::tr("uwx_specular"), false, ssf);
    m_surfBragg    = makeCheck(I18n::tr("uwx_bragg"), true, ssf);
    auto *surfRow = new QHBoxLayout();
    surfRow->addWidget(m_surfSpecular);
    surfRow->addWidget(m_surfBragg);
    surfRow->addStretch(1);
    ssf->vbox()->addLayout(surfRow);
    // 波高と鏡面 / 粗さの選択は、海面の反射係数の表 (.trc) になって BELLHOP へ渡る
    m_surfNote = mutedLabel(QString(), ssf);
    m_surfNote->setObjectName("uwx_surf_note");
    m_surfNote->setWordWrap(true);
    ssf->vbox()->addWidget(m_surfNote);
    // 波の形: BELLHOP へは .ati、PE へは動く境界
    m_surfShape = makeCheck(I18n::tr("uwx_shape"), false, ssf);
    m_surfShape->setObjectName("uwx_shape");
    ssf->vbox()->addWidget(m_surfShape);
    m_surfPanel = new QWidget(ssf);
    auto *shapeForm = new QFormLayout(m_surfPanel);
    shapeForm->setContentsMargins(0, 0, 0, 0);
    m_surfKind = new QComboBox(m_surfPanel);
    m_surfKind->setObjectName("uwx_shape_kind");
    m_surfKind->addItems({ I18n::tr("uwx_shape_wind"), I18n::tr("uwx_shape_swell") });
    shapeForm->addRow(I18n::tr("uwx_shape_kind"), m_surfKind);
    m_swellLength = makeSpin(m_surfPanel, 5.0, 5000.0, 100.0, 1);
    m_swellLength->setObjectName("uwx_shape_length");
    shapeForm->addRow(I18n::tr("uwx_shape_length"), m_swellLength);
    m_waveShortest = makeSpin(m_surfPanel, 0.0, 5000.0, 0.0, 1);
    m_waveShortest->setObjectName("uwx_shape_short");
    m_waveShortest->setSpecialValueText(I18n::tr("uwx_shape_auto"));
    shapeForm->addRow(I18n::tr("uwx_shape_short"), m_waveShortest);
    m_waveSeed = new QSpinBox(m_surfPanel);
    m_waveSeed->setObjectName("uwx_shape_seed");
    m_waveSeed->setRange(1, 999999);
    shapeForm->addRow(I18n::tr("uwx_shape_seed"), m_waveSeed);
    m_surfPlot = new MiniPlot(m_surfPanel);
    m_surfPlot->setMinimumHeight(110);
    shapeForm->addRow(m_surfPlot);
    m_surfShapeNote = mutedLabel(QString(), m_surfPanel);
    m_surfShapeNote->setObjectName("uwx_shape_note");
    m_surfShapeNote->setWordWrap(true);
    shapeForm->addRow(m_surfShapeNote);
    ssf->vbox()->addWidget(m_surfPanel);
    v->addWidget(ssf);

    // sonar
    auto *ss = new SectionBox(I18n::tr("uw_sonar"), body);
    m_sonarFreq = new QDoubleSpinBox(ss);
    m_sonarFreq->setRange(0.01, 1000);
    m_sonarSL = new QDoubleSpinBox(ss);
    m_sonarSL->setRange(0, 300);
    m_rangeMax = new QDoubleSpinBox(ss);
    m_rangeMax->setRange(0.1, 10000);
    ss->form()->addRow(I18n::tr("uw_freq"), m_sonarFreq);
    m_srcDepth = new QDoubleSpinBox(ss);
    m_srcDepth->setObjectName(QStringLiteral("uwSrcDepth"));
    m_srcDepth->setRange(0.0, 12000.0);
    m_srcDepth->setDecimals(2);
    m_srcDepth->setSuffix(QStringLiteral(" m"));
    m_srcDepth->setSpecialValueText(I18n::tr("uwx_src_auto"));
    m_srcDepth->setToolTip(I18n::tr("uwx_src_tip"));
    ss->form()->addRow(I18n::tr("uwx_src_depth"), m_srcDepth);
    // 指向性 / ビーム幅 (mock 追加分) — ローカル状態
    m_sonarDir = makeSeg(ss, { I18n::tr("uwx_dir_omni"), I18n::tr("uwx_dir_dir"),
                               I18n::tr("uwx_dir_array"),
                               I18n::tr("uwx_dir_piston") }, 1);
    ss->form()->addRow(I18n::tr("uwx_sonar_dir"), m_sonarDir);
    m_beamWidth = makeSpin(ss, 1.0, 180.0, 15.0, 0);
    ss->form()->addRow(I18n::tr("uwx_beam_width"), m_beamWidth);
    // 指向性・ビーム幅は射出角の扇 (ALPHA1,2) になって .env へ渡る
    m_beamNote = mutedLabel(QString(), ss);
    m_beamNote->setWordWrap(true);
    ss->form()->addRow(m_beamNote);
    // 指向パターンを .sbp として渡す (既定は off = 従来どおり .env のみ)
    m_sbpPattern = makeCheck(I18n::tr("uwx_sbp_use"), false, ss);
    ss->form()->addRow(QString(), m_sbpPattern);
    m_sbpPlot = new MiniPlot(ss);
    m_sbpPlot->setMinimumHeight(150);
    m_sbpPlot->setLabels(I18n::tr("uwx_sbp_plot_x"), I18n::tr("uwx_sbp_plot_y"));
    ss->form()->addRow(m_sbpPlot);
    m_sbpNote = mutedLabel(QString(), ss);
    m_sbpNote->setWordWrap(true);
    ss->form()->addRow(m_sbpNote);

    // 計測した指向パターンの取り込み (閉形式より優先する)
    auto *sbpRow = new QWidget(ss);
    auto *sbpH = new QHBoxLayout(sbpRow);
    sbpH->setContentsMargins(0, 0, 0, 0);
    auto *sbpLoad = new QPushButton(I18n::tr("uwx_sbp_load"), sbpRow);
    sbpLoad->setToolTip(I18n::tr("uwx_sbp_load_tip"));
    m_sbpClear = new QPushButton(I18n::tr("uwx_sbp_clear"), sbpRow);
    sbpH->addWidget(sbpLoad);
    sbpH->addWidget(m_sbpClear);
    sbpH->addStretch(1);
    ss->form()->addRow(sbpRow);
    connect(sbpLoad, &QPushButton::clicked, this, &UnderwaterTab::loadBeamCsv);
    connect(m_sbpClear, &QPushButton::clicked, this, [this] {
        UnderwaterOpts &u = m_p->underwater();
        if (u.sbpMeasured.isEmpty()) return;
        u.sbpMeasured.clear();
        u.sbpSource.clear();
        m_p->touch();
        updateBeamPattern();
    });
    ss->form()->addRow(I18n::tr("uw_sl"), m_sonarSL);
    ss->form()->addRow(I18n::tr("uw_range"), m_rangeMax);
    v->addWidget(ss);

    // 伝搬損失 (TL) (mock 追加分) — 損失項はローカル状態、
    // 距離の上限のみ既存の rangeMax_km と同期する。
    auto *st = new SectionBox(I18n::tr("uwx_tl_section"), body);
    m_tlSpread  = makeCheck(I18n::tr("uwx_tl_spread"), true, st);
    m_tlAbsorb  = makeCheck(I18n::tr("uwx_tl_absorb"), true, st);
    m_tlScatter = makeCheck(I18n::tr("uwx_tl_scatter"), false, st);
    m_tlSurface = makeCheck(I18n::tr("uwx_tl_surface"), false, st);
    auto *loss1 = new QHBoxLayout();
    loss1->addWidget(m_tlSpread);
    loss1->addWidget(m_tlAbsorb);
    loss1->addStretch(1);
    st->vbox()->addLayout(loss1);
    auto *loss2 = new QHBoxLayout();
    loss2->addWidget(m_tlScatter);
    loss2->addWidget(m_tlSurface);
    loss2->addStretch(1);
    st->vbox()->addLayout(loss2);
    // 幾何拡散は切り替えられない (BELLHOP の解に内在)。散乱・海面反射損失は
    // 海面の節の σ で決まるので、ここでは状態を映すだけ (二重の操作子を
    // 作らない)。切り替えられるのは体積吸収と距離の下限。
    m_tlSpread->setChecked(true);
    m_tlSpread->setEnabled(false);
    m_tlSpread->setToolTip(I18n::tr("uwx_tl_fixed"));
    for (QCheckBox *c : { m_tlScatter, m_tlSurface }) {
        c->setEnabled(false);
        c->setToolTip(I18n::tr("uwx_tl_from_surface"));
    }
    st->vbox()->addWidget(mutedLabel(I18n::tr("uwx_tl_note"), st));
    // 上限は既存の m_rangeMax と同じ刻み (decimals) にして値ズレを防ぐ
    m_tlRangeMin = makeSpin(st, 0.0, 10000.0, 0.0, 2);
    m_tlRangeMax = makeSpin(st, 0.1, 10000.0, 50.0, 2);
    auto *rangeRow = new QHBoxLayout();
    rangeRow->addWidget(m_tlRangeMin);
    rangeRow->addWidget(new QLabel(QStringLiteral("~"), st));
    rangeRow->addWidget(m_tlRangeMax);
    rangeRow->addStretch(1);
    st->form()->addRow(I18n::tr("uwx_tl_range"), rangeRow);
    v->addWidget(st);

    v->addStretch(1);
    setWidget(body);
    setWidgetResizable(true);
    setFrameShape(QFrame::NoFrame);

    auto applyCb = [this] { apply(); };
    for (auto *s : { m_temp, m_salinity, m_bottomC, m_bottomRho, m_bottomAlpha,
                     m_sonarFreq, m_srcDepth, m_sonarSL, m_rangeMax })
        connect(s, &QDoubleSpinBox::valueChanged, this, applyCb);
    connect(m_sofar, &QCheckBox::toggled, this, applyCb);
    connect(m_bottomType, &QComboBox::currentIndexChanged, this, applyCb);

    // Bellhop 実行設定は .ofdx へ永続化し .env へ渡る (旧: UI だけで
    // どこにも繋がっておらず、変更しても計算内容が変わらなかった)
    for (auto *c : { m_beamType, m_calcMode })
        connect(c, &QComboBox::currentIndexChanged, this, applyCb);
    connect(m_numRays, &QSpinBox::valueChanged, this, applyCb);
    connect(m_prop, &QComboBox::currentIndexChanged, this, applyCb);
    for (auto *s : { m_bearCount, m_bearRays })
        connect(s, &QSpinBox::valueChanged, this, applyCb);
    connect(m_bearHalf, &QDoubleSpinBox::valueChanged, this, applyCb);
    for (auto *s : { m_angMin, m_angMax })
        connect(s, &QDoubleSpinBox::valueChanged, this, applyCb);

    connect(m_peAngular, &QDoubleSpinBox::valueChanged, this, applyCb);
    connect(m_peFine, &QCheckBox::toggled, this, applyCb);

    // ソルバー選択はローカル状態 (Project 非永続) → apply() は呼ばない
    connect(m_solver, &QComboBox::currentIndexChanged,
            this, &UnderwaterTab::updateSolverView);
    updateSolverView();

    // 海面 / 損失項 / 指向性 — .ofdx へ永続化し .env へ渡る
    for (QCheckBox *c : { m_surfSpecular, m_surfBragg, m_surfShape, m_tlAbsorb })
        connect(c, &QCheckBox::toggled, this, applyCb);
    for (auto *sp : { m_waveHeight, m_beamWidth, m_tlRangeMin, m_swellLength, m_waveShortest })
        connect(sp, &QDoubleSpinBox::valueChanged, this, applyCb);
    connect(m_surfKind, &QComboBox::currentIndexChanged, this, applyCb);
    connect(m_waveSeed, &QSpinBox::valueChanged, this, applyCb);
    connect(m_sonarDir, &QComboBox::currentIndexChanged, this, applyCb);
    connect(m_sbpPattern, &QCheckBox::toggled, this, applyCb);

    // TL セクションの距離上限は既存の「最大距離」と同じ値 (二重編集を避ける)
    connect(m_tlRangeMax, &QDoubleSpinBox::valueChanged, this, [this](double val) {
        if (m_updating) return;
        QSignalBlocker block(m_rangeMax);
        m_rangeMax->setValue(val);
        apply();
    });

    connect(m_sspAt, &QComboBox::currentIndexChanged, this, [this] {
        if (!m_updating) showSection();
    });
    connect(m_sspRange, &QDoubleSpinBox::valueChanged, this, [this](double km) {
        auto &all = m_p->underwater().sspSections;
        const int at = m_sspAt->currentIndex() - 1;
        if (m_updating || at < 0 || at >= all.size()) return;
        if (!(km > 0.0)) { showSection(); return; }   // 0 km は音源の位置の断面
        SspSection moved = all.takeAt(at);
        moved.range_km = km;
        int i = 0;
        while (i < all.size() && all[i].range_km <= km) ++i;
        all.insert(i, moved);
        selectSection(i + 1);
        m_p->touch();
    });
    connect(sectionAdd, &QPushButton::clicked, this, [this] {
        UnderwaterOpts &u = m_p->underwater();
        const double last = u.sspSections.isEmpty() ? 0.0 : u.sspSections.last().range_km;
        SspSection s{ last + std::max(1.0, std::round(u.rangeMax_km / 4.0)), profile() };
        if (s.points.isEmpty()) s.points = { { 0.0, 1500.0 }, { 100.0, 1500.0 } };
        u.sspSections.push_back(s);
        selectSection(int(u.sspSections.size()));
        m_p->touch();
    });
    connect(m_sspDrop, &QPushButton::clicked, this, [this] {
        auto &all = m_p->underwater().sspSections;
        const int at = m_sspAt->currentIndex() - 1;
        if (at < 0 || at >= all.size()) return;
        all.removeAt(at);
        selectSection(at);
        m_p->touch();
    });
    connect(csv, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, I18n::tr("uws_csv"), QString(), I18n::tr("uw_flt_table"));
        if (!path.isEmpty()) importSsp(path);
    });
    connect(add, &QPushButton::clicked, this, [this] {
        auto &ssp = profile();
        const double depth = ssp.isEmpty() ? 0 : ssp.last().depth_m + 500;
        ssp.push_back({ depth, 1500 });
        refresh();
        m_p->touch();
    });
    connect(del, &QPushButton::clicked, this, [this] {
        auto &ssp = profile();
        const int r = m_ssp->currentRow();
        if (r >= 0 && r < ssp.size()) {
            ssp.removeAt(r);
            refresh();
            m_p->touch();
        }
    });
    connect(m_ssp, &QTableWidget::cellChanged, this, [this] {
        if (!m_updating) { applySsp(); updateDerived(); m_p->touch(); }
    });

    // 他のタブも同じ値を変える。古い表示のままだと、次の apply() がそれを書き戻してしまう
    // (海の環境・音源・受信の各タブ)。音速の表の編集中に作り直さないよう、共有する値が変わったときだけ取り込む
    connect(project, &Project::changed, this, [this] {
        if (sharedState() != m_shared) refresh();
        else updateChannel();
    });
    connect(project, &Project::loaded, this, [this] {
        // 前のプロジェクトの結果は残さない
        if (m_peJob) m_peJob->stop = true;
        m_tlBellhop = m_tlPe = TlSet();
        m_tlView->clear();
        m_tlNote->setText(I18n::tr("uwx_tl_none"));
        m_planBox->hide();
        refresh();
    });
    refresh();
}

QStringList UnderwaterTab::sharedState() const
{
    const UnderwaterOpts &u = m_p->underwater();
    const auto n = [](double x) { return QString::number(x, 'g', 17); };
    return { n(u.waterTemp_C), n(u.salinity_psu), u.sofar ? "1" : "0", u.bottomType, n(u.bottomC_mps), n(u.bottomRho_kgm3),
             n(u.rangeMax_km), n(u.sonarSL_dB), u.runMode, n(u.srcDepth_m) };
}

void UnderwaterTab::apply()
{
    if (m_updating) return;
    UnderwaterOpts &u = m_p->underwater();
    u.waterTemp_C = m_temp->value();
    u.salinity_psu = m_salinity->value();
    u.sofar = m_sofar->isChecked();
    u.bottomType = m_bottomType->currentData().toString();   // 表示名ではなくコード
    u.bottomC_mps = m_bottomC->value();
    u.bottomRho_kgm3 = m_bottomRho->value();
    u.bottomAlpha_dBlambda = m_bottomAlpha->value();
    u.sonarFreq_kHz = m_sonarFreq->value();
    // 欄の桁に丸めた値で、ファイルの細かい値を上書きしない
    if (std::fabs(m_srcDepth->value() - u.srcDepth_m) > 0.0051) u.srcDepth_m = m_srcDepth->value();
    u.sonarSL_dB = m_sonarSL->value();
    u.rangeMax_km = m_rangeMax->value();
    // Bellhop 実行設定 (.env の RunType / NBEAMS / ALPHA へ渡る)。
    // 既定値は従来 BellhopIO がハードコードしていた挙動と同じ:
    // RunType 'CG' (コヒーレント TL + 幾何 hat ビーム)、NBEAMS 0、±45°。
    static const char *kModes[4] = { "eigenray", "coherent", "incoherent",
                                     "arrivals" };
    static const char *kBeams[3] = { "geometric", "gaussian", "hat" };
    u.runMode = QString::fromLatin1(kModes[qBound(0, m_calcMode->currentIndex(), 3)]);
    u.beamType = QString::fromLatin1(kBeams[qBound(0, m_beamType->currentIndex(), 2)]);
    u.numRays = m_numRays->value();
    u.angleMin_deg = m_angMin->value();
    u.angleMax_deg = m_angMax->value();
    u.propagation = qBound(0, m_prop->currentIndex(), 2);
    u.bearingHalf_deg = m_bearHalf->value();
    u.numBearings = m_bearCount->value();
    u.numBearingRays = m_bearRays->value();
    u.peAngle_deg = m_peAngular->value();
    u.peFine = m_peFine->isChecked();
    // 海面 (σ) / 体積吸収 / 距離の下限 / 送信指向性
    u.waveHeight_m = m_waveHeight->value();
    u.surfSpecular = m_surfSpecular->isChecked();
    u.surfBragg = m_surfBragg->isChecked();
    u.surfShape = m_surfShape->isChecked();
    u.swellLength_m = m_surfKind->currentIndex() == 1 ? m_swellLength->value() : 0.0;
    u.waveShortest_m = m_waveShortest->value();
    u.waveSeed = m_waveSeed->value();
    u.tlAbsorb = m_tlAbsorb->isChecked();
    u.tlRangeMin_km = m_tlRangeMin->value();
    u.sonarDir = qBound(0, m_sonarDir->currentIndex(), 3);
    u.beamWidth_deg = m_beamWidth->value();
    u.sbpPattern = m_sbpPattern->isChecked();
    if (m_tlRangeMax->value() != u.rangeMax_km) {
        QSignalBlocker block(m_tlRangeMax);
        m_tlRangeMax->setValue(u.rangeMax_km);
    }
    updateDerived();
    m_shared = sharedState();
    m_p->touch();
}

QVector<SSPPoint> &UnderwaterTab::profile()
{
    UnderwaterOpts &u = m_p->underwater();
    const int at = m_sspAt->currentIndex() - 1;
    return at >= 0 && at < u.sspSections.size() ? u.sspSections[at].points : u.ssp;
}

void UnderwaterTab::selectSection(int index)
{
    const UnderwaterOpts &u = m_p->underwater();
    {
        QSignalBlocker block(m_sspAt);
        m_sspAt->clear();
        m_sspAt->addItem(I18n::tr("uws_source"));
        for (const SspSection &s : u.sspSections) m_sspAt->addItem(QStringLiteral("%1 km").arg(s.range_km, 0, 'g', 6));
        m_sspAt->setCurrentIndex(qBound(0, index, int(u.sspSections.size())));
    }
    showSection();
}

void UnderwaterTab::showSection()
{
    const UnderwaterOpts &u = m_p->underwater();
    const int at = m_sspAt->currentIndex() - 1;
    const bool side = at >= 0 && at < u.sspSections.size();
    const bool was = m_updating;
    m_updating = true;
    m_sspRange->setValue(side ? u.sspSections[at].range_km : 0.0);
    m_sspRange->setEnabled(side);
    m_sspDrop->setEnabled(side);
    const QVector<SSPPoint> &pts = side ? u.sspSections[at].points : u.ssp;
    m_ssp->setRowCount(pts.size());
    for (int r = 0; r < pts.size(); ++r) {
        m_ssp->setItem(r, 0, new QTableWidgetItem(QString::number(pts[r].depth_m, 'g', 8)));
        m_ssp->setItem(r, 1, new QTableWidgetItem(QString::number(pts[r].c_mps, 'g', 8)));
    }
    m_updating = was;
    if (!m_updating) updateDerived();
}

// 距離ごとの音速の表 (CSV)。読めなければ何も変えない
bool UnderwaterTab::importSsp(const QString &path)
{
    const sspcsv::Result r = sspcsv::load(path);
    static const char *const kErrors[] = { "", "uws_e_open", "uws_e_large", "uws_e_cols", "uws_e_number", "uws_e_range",
                                           "uws_e_depth", "uws_e_speed", "uws_e_water", "uws_e_empty" };
    if (r.error != sspcsv::Error::None) {
        const QString text = I18n::tr(kErrors[int(r.error)]);
        m_sspNote->setText(text.contains(QLatin1String("%1")) ? text.arg(r.line) : text);
        return false;
    }
    sspcsv::apply(r, &m_p->underwater());
    selectSection(0);
    m_p->touch();
    QString text = I18n::tr("uws_loaded").arg(QFileInfo(path).fileName()).arg(r.sections.size()).arg(r.points);
    if (r.computed) text += QLatin1Char('\n') + I18n::tr("uws_computed");
    m_sspNote->setText(text + QLatin1Char('\n') + m_sspNote->text());
    return true;
}

void UnderwaterTab::applySsp()
{
    auto &ssp = profile();
    for (int r = 0; r < m_ssp->rowCount() && r < ssp.size(); ++r) {
        if (auto *it = m_ssp->item(r, 0)) ssp[r].depth_m = it->text().toDouble();
        if (auto *it = m_ssp->item(r, 1)) ssp[r].c_mps = it->text().toDouble();
    }
}

// ソルバー切替 → 説明文と条件付きパラメータの表示 (mock の solver === … 分岐)
void UnderwaterTab::updateSolverView()
{
    static const char *kDesc[4] = { "uwx_sv_desc_fdtd", "uwx_sv_desc_bellhop",
                                    "uwx_sv_desc_pe", "uwx_sv_desc_hybrid" };
    const int i = qBound(0, m_solver->currentIndex(), 3);
    m_solverDesc->setText(I18n::tr(kDesc[i]));
    m_bellhopPanel->setVisible(i == 1);
    m_pePanel->setVisible(i == 2);
    updatePe();
}

// ── PE ──────────────────────────────────────────────────────────────────────
UnderwaterTab::~UnderwaterTab()
{
    if (!m_peThread) return;
    m_peJob->stop = true;
    m_peThread->wait();
    delete m_peThread;
}

void UnderwaterTab::updatePe()
{
    if (m_solver->currentIndex() != 2) return;
    const UnderwaterOpts &u = m_p->underwater();
    const acoustics::pe::Input in = underwaterPeInput(u);
    const PeIssue issue = underwaterPeCheck(in);
    const acoustics::pe::Grid g = acoustics::pe::plan(in);
    QStringList text;
    if (issue == PeIssue::Invalid) text << I18n::tr("uwx_pe_bad");
    if (issue == PeIssue::SourceInSeabed)
        text << I18n::tr("uwx_pe_seabed").arg(acoustics::pe::seabedDepth(in, 0.0), 0, 'f', 1);
    if (issue == PeIssue::TooLarge)
        text << I18n::tr("uwx_pe_large").arg(QLocale().toString(g.cells), QLocale().toString(qlonglong(g.steps)));
    if (issue == PeIssue::None) {
        text << I18n::tr("uwx_pe_grid").arg(QLocale().toString(g.cells)).arg(g.dz, 0, 'g', 3)
                    .arg(QLocale().toString(qlonglong(g.steps))).arg(g.dr, 0, 'g', 3);
        const double minutes = g.work() * 1.2e-7 / 60.0;      // 1 点 1 歩あたりの実測
        if (minutes > 1.0) text << I18n::tr("uwx_pe_long").arg(QLocale().toString(minutes, 'f', 0));
        const double critical = seabedCriticalAngle(in);
        if (critical > in.maxAngle_deg) text << I18n::tr("uwx_pe_angle").arg(critical, 0, 'f', 0);
        if (const double sigma = BellhopIO::surfaceSigma(u); sigma > 0.0)
            text << (in.surface.empty() ? I18n::tr("uwx_pe_rough")
                                        : I18n::tr("uwx_pe_rough_short").arg(sigma, 0, 'f', 3));
        if (u.propagation > 0) text << I18n::tr("uwx_pe_plane");
    }
    m_peNote->setText(text.join(QStringLiteral(" ")));
    m_peRun->setEnabled(m_peThread || issue == PeIssue::None);
}

void UnderwaterTab::runPe()
{
    if (m_peThread) {
        m_peJob->stop = true;
        return;
    }
    const UnderwaterOpts &u = m_p->underwater();
    auto job = std::make_shared<PeJob>();
    job->in = underwaterPeInput(u);
    if (underwaterPeCheck(job->in) != PeIssue::None) return;
    job->source = I18n::tr("uwx_pe_source").arg(job->in.freq_Hz, 0, 'g', 6).arg(job->in.sourceDepth_m, 0, 'f', 1);
    job->out.r0_km = job->in.ranges.front() / 1000.0;
    job->out.r1_km = job->in.ranges.back() / 1000.0;
    job->out.depth_m = job->in.depths.back();
    job->clock.start();
    m_peJob = job;
    m_peThread = createWorker([job] {
        try {
            const acoustics::pe::Result r = acoustics::pe::solve(job->in, [&](double part) {
                job->percent = int(100.0 * part);
                return !job->stop;
            });
            job->cancelled = r.cancelled;
            job->out.field = underwaterPeField(job->in, r);
        } catch (const std::bad_alloc &) {
            job->tooLarge = true;
        }
    });
    connect(m_peThread, &QThread::finished, this, &UnderwaterTab::finishPe);
    connect(m_peTimer, &QTimer::timeout, m_peThread, [this, job] {
        m_peStatus->setText(I18n::tr("uwx_pe_progress").arg(job->percent.load()));
    });
    m_peRun->setText(I18n::tr("uwx_pe_stop"));
    m_peStatus->setText(I18n::tr("uwx_pe_progress").arg(0));
    m_peTimer->start();
    m_peThread->start();
}

void UnderwaterTab::finishPe()
{
    const std::shared_ptr<PeJob> job = m_peJob;
    m_peTimer->stop();
    m_peThread->deleteLater();
    m_peThread = nullptr;
    m_peJob.reset();
    m_peRun->setText(I18n::tr("uwx_pe_run"));
    updatePe();
    if (job->cancelled || job->tooLarge || !job->out.field.isValid()) {
        const acoustics::pe::Grid g = acoustics::pe::plan(job->in);
        m_peStatus->setText(job->cancelled ? I18n::tr("uwx_pe_stopped")
            : I18n::tr("uwx_pe_large").arg(QLocale().toString(g.cells), QLocale().toString(qlonglong(g.steps))));
        return;
    }
    m_peStatus->setText(I18n::tr("uwx_pe_done").arg(job->clock.elapsed() / 1000.0, 0, 'f', 1));
    m_tlPe = job->out;
    const ShdField &f = m_tlPe.field;
    m_planBox->hide();
    m_shdPath.clear();
    m_tlView->setField(f, m_tlPe.r1_km, m_tlPe.depth_m, job->source);
    m_tlNote->setText(I18n::tr("uwx_tl_ok").arg(f.nrz).arg(f.nrr)
                          .arg(f.minTL, 0, 'f', 1).arg(f.maxTL, 0, 'f', 1).arg(job->source));
    updateTlCurve();
}

void UnderwaterTab::updateTlCurve()
{
    // 0 は「音源と同じ深さ」
    const double depth = m_curveDepth->value() > 0.0 ? m_curveDepth->value()
                                                     : BellhopIO::sourceDepth(m_p->underwater());
    QVector<MiniSeries> all;
    QStringList names;
    const auto add = [&](const TlSet &t, const QString &name, const QColor &color, bool dashed) {
        const ShdField &f = t.field;
        if (!f.isValid() || f.nrz < 2 || f.nrr < 2 || depth > t.depth_m) return;
        const int row = qBound(0, qRound(depth / t.depth_m * (f.nrz - 1)), f.nrz - 1);
        MiniSeries s;
        s.color = color;
        s.dashed = dashed;
        s.label = name;
        for (int j = 0; j < f.nrr; ++j) {
            const float tl = f.tl_dB[qsizetype(row) * f.nrr + j];
            if (tl < 200.0f)
                s.pts.push_back({ t.r0_km + (t.r1_km - t.r0_km) * j / (f.nrr - 1), -double(tl) });
        }
        if (s.pts.isEmpty()) return;
        all.push_back(s);
        names << name;
    };
    add(m_tlBellhop, QStringLiteral("BELLHOP"), QColor("#C7701E"), true);
    add(m_tlPe, QStringLiteral("PE"), QColor("#0078D4"), false);
    m_tlCurve->setSeries(all);
    m_tlCurve->setVisible(!all.isEmpty());
    m_curveNote->setText(all.isEmpty() ? QString() : I18n::tr("uwx_curve_note").arg(depth, 0, 'f', 1).arg(names.join(QStringLiteral(" / "))));
}

// 海面の形: 音源から見た最初の部分の図と、形になった波・残った波の内訳
void UnderwaterTab::updateSurfaceShape()
{
    const UnderwaterOpts &u = m_p->underwater();
    const bool swell = m_surfKind->currentIndex() == 1;
    m_surfPanel->setVisible(u.surfShape);
    auto *form = static_cast<QFormLayout *>(m_surfPanel->layout());
    for (auto [w, on] : { std::pair<QWidget *, bool>(m_swellLength, swell), std::pair<QWidget *, bool>(m_waveShortest, !swell),
                          std::pair<QWidget *, bool>(m_waveSeed, true) }) {
        w->setVisible(on);
        if (QWidget *label = form->labelForField(w)) label->setVisible(on);
    }
    if (!u.surfShape) return;
    const QVector<BathyPoint> track = BellhopIO::surfaceTrack(u);
    QStringList text;
    m_surfPlot->setVisible(!track.isEmpty());
    if (track.isEmpty()) {
        text << I18n::tr(BellhopIO::propagation(u) > 0 ? "uwx_shape_plane" : "uwx_surf_flat");
    } else {
        const acoustics::sea::State s = BellhopIO::seaState(u);
        const acoustics::sea::Surface sea = acoustics::sea::make(s);
        double crest = 0.0, trough = 0.0;
        for (const BathyPoint &p : track) {
            crest = std::max(crest, -p.depth_m);
            trough = std::max(trough, p.depth_m);
        }
        const double all = u.waveHeight_m * u.waveHeight_m / 16.0;
        if (sea.waves.empty()) text << I18n::tr("uwx_shape_none").arg(s.shortest_m, 0, 'f', 1);
        else {
            if (!swell)
                text << I18n::tr("uwx_shape_wind_now").arg(sea.peakLength_m, 0, 'f', 0).arg(s.shortest_m, 0, 'f', 1)
                            .arg(100.0 * sea.sigma_m * sea.sigma_m / all, 0, 'f', 0);
            text << I18n::tr("uwx_shape_range").arg(crest, 0, 'f', 2).arg(trough, 0, 'f', 2);
        }
        if (sea.residual_m > 0.0)
            text << I18n::tr(BellhopIO::surfaceSigma(u) > 0.0 ? "uwx_shape_rest" : "uwx_shape_lost").arg(sea.residual_m, 0, 'f', 3);
        if (BellhopIO::sourceDepth(u) <= track.first().depth_m)
            text << I18n::tr("uwx_shape_source").arg(BellhopIO::sourceDepth(u), 0, 'g', 4);
        // 図は、いちばん強い波の 8 山分だけ (全体を描くと 1 つ 1 つの波が見えない)
        const double end = std::min(track.last().range_km * 1000.0,
                                    40.0 * std::ceil(0.2 * std::max(sea.peakLength_m, s.shortest_m)));
        MiniSeries line;
        line.color = QColor("#2a78d6");
        for (int i = 0; i <= 480; ++i) line.pts.append({ end * i / 480.0, sea.at(end * i / 480.0) });
        const double top = 0.2 * std::ceil(5.05 * std::max({ crest, trough, 0.1 }));
        m_surfPlot->setYRange(-top, top);
        m_surfPlot->setLabels(I18n::tr("uwx_shape_x"), I18n::tr("uwx_shape_y"));
        m_surfPlot->setSeries({ line });
    }
    m_surfShapeNote->setText(text.join(QLatin1Char(' ')) + QLatin1Char('\n') + I18n::tr("uwx_shape_note"));
}

// 基準音速 c₀ / SOFAR チャネル深度 / SSP プロファイル図の再計算
void UnderwaterTab::updateDerived()
{
    const UnderwaterOpts &u = m_p->underwater();
    updatePropagation();
    // 海面の形の計算 (cos が 1000 万回ほど) を、文字列の処理が入る前に済ませておく (結果は覚えられる)
    clearVectorState();
    BellhopIO::surfaceTrack(u);
    updatePe();
    updateTlCurve();
    // 海面の粗さ σ と射出角の扇は .env へ渡る導出量。画面にも出して、
    // どの設定がどう効いたかを数字で見えるようにする。
    if (m_surfNote) {
        const auto loss = [&](double deg) {
            const double db = -20.0 * std::log10(std::max(1e-10, BellhopIO::surfaceReflection(u, deg)));
            return db > 100.0 ? I18n::tr("uwx_over").arg(100) : QString::number(db, 'f', 1);
        };
        const double sigma = BellhopIO::surfaceSigma(u);
        m_surfNote->setText(I18n::tr("uwx_surf_note") + QLatin1Char('\n')
            + (sigma > 0.0 ? I18n::tr("uwx_surf_now").arg(QString::number(sigma, 'f', 3), loss(5), loss(15), loss(45))
                                 .arg(u.sonarFreq_kHz, 0, 'g', 6)
                           : I18n::tr("uwx_surf_flat")));
    }
    updateSurfaceShape();
    if (m_beamNote) {
        double a1 = 0.0, a2 = 0.0;
        BellhopIO::beamAngles(u, &a1, &a2);
        m_beamNote->setText(
            I18n::tr(BellhopIO::patternEnabled(u) ? "uwx_beam_note_sbp"
                                                  : "uwx_beam_note")
                .arg(QString::number(a1, 'f', 1), QString::number(a2, 'f', 1)));
    }
    updateBeamPattern();
    // 散乱・海面反射損失は σ の状態を映すだけ (操作子ではない)
    if (m_tlScatter && m_tlSurface) {
        const bool rough = BellhopIO::surfaceSigma(u) > 0.0;
        QSignalBlocker b1(m_tlScatter), b2(m_tlSurface);
        m_tlScatter->setChecked(rough);
        m_tlSurface->setChecked(rough);
    }
    m_c0->setText(QStringLiteral("%1 m/s")
        .arg(refSoundSpeed(u.waterTemp_C, u.salinity_psu), 0, 'f', 1));

    const QVector<SSPPoint> &ssp = profile();
    const auto curve = [](const QVector<SSPPoint> &p) {
        QVector<QPointF> out;
        for (const SSPPoint &s : p) out.push_back(QPointF(s.c_mps, s.depth_m));
        return out;
    };
    QVector<QVector<QPointF>> others;
    if (!u.sspSections.isEmpty()) others.push_back(curve(u.ssp));
    for (const SspSection &s : u.sspSections) others.push_back(curve(s.points));
    m_sspPlot->setProfile(curve(ssp), others);
    QString note = u.sspSections.isEmpty()
        ? I18n::tr("uws_one")
        : I18n::tr("uws_many").arg(u.sspSections.size() + 1).arg(u.sspSections.last().range_km, 0, 'g', 6);
    if (!u.sspSections.isEmpty() && BellhopIO::propagation(u) > 0) note += QLatin1Char('\n') + I18n::tr("uws_3d");
    m_sspNote->setText(note);

    updateChannel();
}

// SOFAR チャネルの説明。海の環境タブが地形だけを変えたときも呼ぶ
void UnderwaterTab::updateChannel()
{
    const QVector<SSPPoint> &ssp = profile();
    int cMinIdx = -1;
    for (int i = 0; i < ssp.size(); ++i)
        if (cMinIdx < 0 || ssp[i].c_mps < ssp[cMinIdx].c_mps) cMinIdx = i;
    // SOFAR チャネル軸 = 音速最小層の深度
    if (cMinIdx >= 0) {
        // 表の端が最小なら音道ではない (値の無い深さは最後の音速が続くとみなす)
        const bool inside = ssp.first().c_mps > ssp[cMinIdx].c_mps && ssp.last().c_mps > ssp[cMinIdx].c_mps;
        QString text = inside ? I18n::tr("uwx_sofar_depth").arg(qRound(ssp[cMinIdx].depth_m)) : I18n::tr("uwx_sofar_none");
        if (m_sofar->isChecked()) text += channelText();
        m_sofarHint->setText(text);
        m_sofarHint->show();
    } else {
        m_sofarHint->hide();
    }
}

// 音源から見た音道 (0 km の音速で)。先頭に改行を付けて返す
QString UnderwaterTab::channelText() const
{
    const UnderwaterOpts &u = m_p->underwater();
    std::vector<channel::Sample> profile;
    for (const SSPPoint &s : u.ssp) profile.push_back({ s.depth_m, s.c_mps });
    const double src = BellhopIO::sourceDepth(u);
    const channel::Result r = channel::analyse(profile, BellhopIO::bottomDepth(u), src);
    if (!r.valid || !r.hasAxis) return QString();
    const auto whole = [](double x) { return QString::number(x, 'f', 0); };
    QString text(QLatin1Char('\n'));
    if (r.trapped) {
        text += I18n::tr("uwx_sofar_trapped")
                    .arg(QString::number(src, 'g', 5), QString::number(r.sourceSpeed_mps, 'f', 1),
                         QString::number(r.limitAngle_deg, 'f', 1), whole(r.upperTurn_m), whole(r.lowerTurn_m),
                         I18n::tr(r.limitedBySurface ? "uwx_sofar_surface" : "uwx_sofar_bottom"));
        double a1 = 0.0, a2 = 0.0;
        BellhopIO::beamAngles(u, &a1, &a2);
        if (std::max(std::fabs(a1), std::fabs(a2)) > r.limitAngle_deg)
            text += I18n::tr("uwx_sofar_fan").arg(QString::number(a1, 'f', 1), QString::number(a2, 'f', 1));
    } else {
        text += I18n::tr("uwx_sofar_open").arg(QString::number(src, 'g', 5));
    }
    text += QLatin1Char('\n')
        + (r.hasCriticalDepth ? I18n::tr("uwx_sofar_crit").arg(whole(r.criticalDepth_m), whole(r.depthExcess_m))
                              : I18n::tr("uwx_sofar_nocrit"));
    if (!u.sspSections.isEmpty() || !u.bathymetry.isEmpty()) text += QLatin1Char('\n') + I18n::tr("uwx_sofar_flat");
    return text;
}

// 計測した指向パターン (CSV) の取り込み。読めなければ**何も変えない**
// (部分的に読めた分を使わない — 欠けた表は別のパターンになるため)。
void UnderwaterTab::loadBeamCsv()
{
    const QString path = QFileDialog::getOpenFileName(
        this, I18n::tr("uwx_sbp_load"), QString(),
        I18n::tr("uw_flt_table"));
    if (path.isEmpty()) return;

    QString err;
    const beamcsv::Result r = beamcsv::load(path, &err);
    if (!r.ok()) {
        m_sbpNote->setText(I18n::tr("uwx_sbp_meas_err").arg(err));
        return;
    }
    UnderwaterOpts &u = m_p->underwater();
    u.sbpMeasured = r.points;
    u.sbpSource = QFileInfo(path).fileName();
    m_sbpShiftDb = r.shift_dB;
    m_p->touch();
    updateBeamPattern();
}

// 指向パターン b(θ) の図と数値。**.sbp に書くのと同じ関数**を呼ぶので、
// 画面とファイルが食い違うことはない。
void UnderwaterTab::updateBeamPattern()
{
    if (!m_sbpPlot || !m_sbpNote) return;
    const UnderwaterOpts &u = m_p->underwater();
    const bool on = BellhopIO::patternEnabled(u);
    m_sbpPlot->setVisible(on);
    if (!on) {
        m_sbpPlot->setSeries({});
        m_sbpNote->setText(I18n::tr("uwx_sbp_off"));
        return;
    }
    // 計測パターンがあるときは、その表をそのまま描く。**閉形式の曲線は
    // 描かない** — 渡すのは表の方なので、画面に別の形を出すと嘘になる。
    if (!u.sbpMeasured.isEmpty()) {
        MiniSeries s;
        s.color = QColor(kAccUw);
        double lo = u.sbpMeasured.front().angle_deg;
        double hi = lo;
        for (const BeamPatternPoint &b : u.sbpMeasured) {
            s.pts.push_back(QPointF(b.angle_deg,
                                    qMax(b.level_dB, u.sbpFloor_dB)));
            lo = qMin(lo, b.angle_deg);
            hi = qMax(hi, b.angle_deg);
        }
        m_sbpPlot->setYRange(qMax(u.sbpFloor_dB, -40.0), 2.0);
        m_sbpPlot->setSeries({ s });
        m_sbpNote->setText(
            I18n::tr("uwx_sbp_meas")
                .arg(u.sbpSource.isEmpty() ? QStringLiteral("-") : u.sbpSource)
                .arg(u.sbpMeasured.size())
                .arg(QString::number(lo, 'f', 1),
                     QString::number(hi, 'f', 1),
                     QString::number(m_sbpShiftDb, 'f', 2))
            + I18n::tr("uwx_sbp_dbnote"));
        return;
    }

    const dir::Shape shape = BellhopIO::patternShape(u);
    const int n = dir::recommendedPoints(u.beamWidth_deg, 180.0);
    // 図は主ローブが見える範囲だけ (表は ±90° 全体を書く)
    const double span = qBound(5.0, 3.0 * u.beamWidth_deg, 180.0);
    const dir::Pattern pat = dir::sample(shape, u.beamWidth_deg,
                                         -0.5 * span, 0.5 * span,
                                         241, u.sbpFloor_dB);
    MiniSeries s;
    s.color = QColor(kAccUw);
    for (std::size_t i = 0; i < pat.angle_deg.size(); ++i)
        s.pts.push_back(QPointF(pat.angle_deg[i], pat.db[i]));
    m_sbpPlot->setYRange(qMax(u.sbpFloor_dB, -40.0), 2.0);
    m_sbpPlot->setSeries({ s });

    const double step = 180.0 / (n - 1);
    const double eqw = dir::equivalentWidthSin(shape, u.beamWidth_deg);
    QString note;
    if (shape == dir::Shape::Gaussian) {
        note = I18n::tr("uwx_sbp_gauss")
                   .arg(QString::number(u.beamWidth_deg, 'f', 1))
                   .arg(n)
                   .arg(QString::number(step, 'f', 3),
                        QString::number(eqw, 'f', 4));
    } else {
        const double sn = dir::firstNullSin(shape, u.beamWidth_deg);
        const QString nullTxt =
            (sn > 0.0)
                ? I18n::tr("uwx_sbp_null_at")
                      .arg(QString::number(std::asin(sn) * 180.0 / M_PI, 'f', 2),
                           QString::number(sn, 'f', 4))
                : I18n::tr("uwx_sbp_null_none");
        note = I18n::tr(shape == dir::Shape::CircularPiston ? "uwx_sbp_piston"
                                                            : "uwx_sbp_line")
                   .arg(QString::number(dir::firstSidelobeDb(shape), 'f', 2),
                        nullTxt,
                        QString::number(u.beamWidth_deg, 'f', 1))
                   .arg(n)
                   .arg(QString::number(step, 'f', 3),
                        QString::number(eqw, 'f', 4));
    }
    m_sbpNote->setText(note + I18n::tr("uwx_sbp_dbnote"));
}

// 方位方向の設定の注意書きと、使える欄
void UnderwaterTab::updatePropagation()
{
    if (!m_propNote) return;
    const UnderwaterOpts &u = m_p->underwater();
    const int dims = BellhopIO::propagation(u);
    m_bearHalf->setEnabled(u.propagation > 0);
    m_bearCount->setEnabled(u.propagation > 0);
    m_bearRays->setEnabled(u.propagation == 2);
    m_propNote->setVisible(u.propagation > 0);
    if (u.propagation == 0) return;
    if (dims == 0) {
        m_propNote->setText(I18n::tr("uwx_prop_tl_only"));
        return;
    }
    QString text;
    if (dims == 2) {
        const double el = BellhopIO::elevationRays(u), be = BellhopIO::bearingRays(u);
        text = I18n::tr("uwx_prop_3d_note").arg(el, 0, 'f', 0).arg(be, 0, 'f', 0)
                   .arg(QLocale().toString(el * be, 'f', 0));
        if (el * be > 2.0e6) text += QLatin1Char(' ') + I18n::tr("uwx_prop_heavy");
    } else {
        text = I18n::tr("uwx_prop_n2d_note").arg(BellhopIO::bearingCount(u));
    }
    text += QLatin1Char(' ')
          + (u.bathyPlan.isValid() ? I18n::tr("uwx_prop_ground_plan").arg(u.bathyPlan.source)
             : I18n::tr(BellhopIO::btyText(*m_p).isEmpty() ? "uwx_prop_ground_flat"
                                                           : "uwx_prop_ground_section"));
    m_propNote->setText(text);
}

// 選んだ深度の、上から見た TL
void UnderwaterTab::showPlan()
{
    if (m_shdPath.isEmpty() || m_planDepth->currentIndex() < 0) return;
    ShdField f;
    QString err;
    if (!ShdReader::readPlan(m_shdPath, m_planDepth->currentIndex(), f, &err)) {
        m_planView->clear();
        m_planNote->setText(I18n::tr("uwx_tl_err").arg(err));
        return;
    }
    m_planView->setField(f, m_planHalf, m_planR0, m_planR1);
    m_planNote->setText(I18n::tr("uwx_plan_note")
                            .arg(m_p->underwater().trackBearing_deg, 0, 'g', 4)
                            .arg(f.nrz).arg(f.nrr)
                            .arg(f.minTL, 0, 'f', 1).arg(f.maxTL, 0, 'f', 1));
}

// 実行完了時 (MainWindow から) — <ケース名>.shd を読んで TL 断面を出す
void UnderwaterTab::showTlResult(const QString &workingDir,
                                 const QString &caseName)
{
    if (!m_tlView || !m_tlNote) return;
    const QString path = workingDir + QLatin1Char('/') + caseName + ".shd";
    ShdField field;
    QString err;
    m_planBox->hide();
    m_shdPath.clear();
    if (!ShdReader::read(path, field, &err)) {
        m_tlView->clear();
        m_tlNote->setText(I18n::tr("uwx_tl_err").arg(err));
        return;
    }
    const UnderwaterOpts &u = m_p->underwater();
    double depthMax = 0.0;
    for (const SSPPoint &s : u.ssp) depthMax = qMax(depthMax, s.depth_m);
    for (const BathyPoint &b : u.bathymetry) depthMax = qMax(depthMax, b.depth_m);
    const QString src = field.ntheta > 1 && u.bathyPlan.isValid() ? u.bathyPlan.source
                      : u.bathymetry.isEmpty()
                            ? I18n::tr("uw_flat_bottom")
                            : u.bathySource;
    if (field.ntheta > 1) {
        const double bottom = BellhopIO::bottomDepth(u);
        depthMax = bottom;
        m_shdPath = path;
        m_planHalf = qBound(1.0, u.bearingHalf_deg, 170.0);
        m_planR0 = u.tlRangeMin_km;
        m_planR1 = u.rangeMax_km;
        {
            QSignalBlocker block(m_planDepth);
            m_planDepth->clear();
            const double step = field.nrz > 1 ? bottom / (field.nrz - 1) : 0.0;
            for (int i = 0; i < field.nrz; ++i)
                m_planDepth->addItem(QStringLiteral("%1 m").arg(i * step, 0, 'f', 1));
            // 初めは音源と同じ深さ
            m_planDepth->setCurrentIndex(step > 0.0 ? qBound(0, qRound(BellhopIO::sourceDepth(u) / step),
                                                             field.nrz - 1) : 0);
        }
        m_planBox->show();
        showPlan();
    }
    m_tlView->setField(field, u.rangeMax_km, depthMax, field.plotType);
    m_tlBellhop = { field, u.tlRangeMin_km, u.rangeMax_km, BellhopIO::bottomDepth(u) };
    updateTlCurve();
    m_tlNote->setText(I18n::tr("uwx_tl_ok")
                          .arg(field.nrz).arg(field.nrr)
                          .arg(field.minTL, 0, 'f', 1)
                          .arg(field.maxTL, 0, 'f', 1)
                          .arg(src));
}

// 実行完了時 — <ケース名>.arr があれば、受信波形をそこから作る
void UnderwaterTab::showArrivalResult(const QString &workingDir, const QString &caseName)
{
    m_reception->setArrivals(workingDir + QLatin1Char('/') + caseName + QStringLiteral(".arr"));
}

void UnderwaterTab::refresh()
{
    m_updating = true;
    m_shared = sharedState();
    const UnderwaterOpts &u = m_p->underwater();
    m_temp->setValue(u.waterTemp_C);
    m_salinity->setValue(u.salinity_psu);
    m_sofar->setChecked(u.sofar);
    // .ofdx の底質コード → コンボ。未知コードは項目として足し、値を落とさない。
    int bi = m_bottomType->findData(u.bottomType);
    if (bi < 0 && !u.bottomType.isEmpty()) {
        m_bottomType->addItem(u.bottomType, u.bottomType);
        bi = m_bottomType->count() - 1;
    }
    m_bottomType->setCurrentIndex(bi < 0 ? 0 : bi);
    m_bottomC->setValue(u.bottomC_mps);
    m_bottomRho->setValue(u.bottomRho_kgm3);
    m_bottomAlpha->setValue(u.bottomAlpha_dBlambda);
    m_sonarFreq->setValue(u.sonarFreq_kHz);
    m_srcDepth->setValue(u.srcDepth_m);
    m_sonarSL->setValue(u.sonarSL_dB);
    m_rangeMax->setValue(u.rangeMax_km);
    m_tlRangeMax->setValue(u.rangeMax_km);
    m_waveHeight->setValue(u.waveHeight_m);
    m_surfSpecular->setChecked(u.surfSpecular);
    m_surfBragg->setChecked(u.surfBragg);
    m_surfShape->setChecked(u.surfShape);
    m_surfKind->setCurrentIndex(u.swellLength_m > 0.0 ? 1 : 0);
    if (u.swellLength_m > 0.0) m_swellLength->setValue(u.swellLength_m);
    m_waveShortest->setValue(u.waveShortest_m);
    m_waveSeed->setValue(u.waveSeed);
    m_tlAbsorb->setChecked(u.tlAbsorb);
    m_tlRangeMin->setValue(u.tlRangeMin_km);
    m_sonarDir->setCurrentIndex(qBound(0, u.sonarDir, 3));
    m_beamWidth->setValue(u.beamWidth_deg);
    m_sbpPattern->setChecked(u.sbpPattern);
    {
        static const char *kModes[4] = { "eigenray", "coherent", "incoherent",
                                         "arrivals" };
        static const char *kBeams[3] = { "geometric", "gaussian", "hat" };
        for (int i = 0; i < 4; ++i)
            if (u.runMode == QLatin1String(kModes[i])) m_calcMode->setCurrentIndex(i);
        for (int i = 0; i < 3; ++i)
            if (u.beamType == QLatin1String(kBeams[i])) m_beamType->setCurrentIndex(i);
        m_numRays->setValue(u.numRays);
        m_angMin->setValue(u.angleMin_deg);
        m_angMax->setValue(u.angleMax_deg);
        m_prop->setCurrentIndex(qBound(0, u.propagation, 2));
        m_bearHalf->setValue(u.bearingHalf_deg);
        m_bearCount->setValue(u.numBearings);
        m_bearRays->setValue(u.numBearingRays);
        m_peAngular->setValue(u.peAngle_deg);
        m_peFine->setChecked(u.peFine);
    }

    selectSection(m_sspAt->currentIndex());
    m_updating = false;
    updateDerived();
}
