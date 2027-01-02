// UltrasoundTab.cpp
#include "UltrasoundTab.h"
#include "SavedInputs.h"
#include "UltrasoundImagePanel.h"
#include "Worker.h"
#include "TabHelpers.h"
#include "../acoustics/core/ArrayBeam.h"
#include "../acoustics/core/AirAbsorption.h"
#include "../acoustics/core/FocusedField.h"
#include "../acoustics/core/UltrasoundHeat.h"
#include "../acoustics/core/UltrasoundProbe.h"
#include "../core/Project.h"
#include "../widgets/FieldHeatmap.h"
#include "../widgets/MiniPlot.h"
#include "../widgets/SectionBox.h"
#include "../widgets/TabReport.h"
#include "../I18n.h"
#include "../Theme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFont>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QVector>

#include <algorithm>
#include <cmath>

using namespace ofd;

// ── タブ固有語彙 (us_) — file-local 登録 ────────────────────────────────────
namespace {
const bool s_i18n = [] {
    using ofd::I18n;
    // タブ名 (MainWindow 配線用)
    I18n::reg("t_ultrasound", "🩺 超音波", "🩺 Ultrasound");
    // 概要
    I18n::reg("us_main_section", "超音波解析 (k-Wave / Field II 相当)",
              "Ultrasound (k-Wave / Field II class)");
    // 誇大ヒントの是正 (CLAUDE.md 絶対規則 5): 未実装であることを明記する
    I18n::reg("us_main_hint",
              "MHz帯の超音波伝搬。医療イメージング・HIFU治療・非破壊検査 (NDT)。\n"
              "アレイの送受信ビームと画像、HIFU の焦点音場と加熱、探触子の近距離音場・DAC・TOFD、パラメトリックアレイの"
              "差音を、線形の音場の式から計算します。時間領域の波動計算 (非線形の伝搬、不均質な媒質) は"
              "ありません。",
              "MHz-band ultrasound propagation: medical imaging, HIFU therapy and "
              "NDT.\nPulse-echo array beams and images, the HIFU focal field and heating, probe near field, DAC and TOFD, and "
              "the parametric-array difference tone are calculated from linear field formulas. There "
              "is no time-domain wave solver (nonlinear propagation, heterogeneous media).");
    I18n::reg("us_app", "用途", "Application");
    I18n::reg("us_app_medical", "医療イメージング", "Medical imaging");
    I18n::reg("us_app_hifu", "HIFU治療", "HIFU therapy");
    I18n::reg("us_app_ndt", "NDT非破壊検査", "NDT inspection");
    I18n::reg("us_app_sonar", "パラメトリックアレイ", "Parametric array");
    // トランスデューサ
    I18n::reg("us_trans_section", "トランスデューサ", "Transducer");
    I18n::reg("us_array_type", "アレイ型式", "Array type");
    I18n::reg("us_arr_linear", "リニア", "Linear");
    I18n::reg("us_arr_convex", "コンベックス", "Convex");
    I18n::reg("us_arr_phased", "フェーズド", "Phased");
    I18n::reg("us_arr_matrix", "2Dマトリクス", "2D matrix");
    I18n::reg("us_elements", "素子数 (送受信に使う数)", "Elements (active)");
    I18n::reg("us_center_freq", "中心周波数", "Center frequency");
    I18n::reg("us_bandwidth", "帯域幅 (送受信、−6 dB)", "Bandwidth (pulse-echo, −6 dB)");
    I18n::reg("us_focus_depth", "フォーカス深度", "Focal depth");
    I18n::reg("us_hifu_type", "型式", "Type");
    I18n::reg("us_hifu_bowl", "球面集束 (単一素子)",
              "Spherical bowl (single element)");
    I18n::reg("us_hifu_array", "256chフェーズドアレイ",
              "256-channel phased array");
    I18n::reg("us_freq", "周波数", "Frequency");
    I18n::reg("us_power", "音響出力", "Acoustic power");
    I18n::reg("us_focal_p", "焦点音圧", "Focal pressure");
    I18n::reg("us_nonlinear_zone", "非線形域", "Nonlinear regime");
    I18n::reg("us_probe", "探触子", "Probe");
    I18n::reg("us_probe_normal", "垂直", "Normal beam");
    I18n::reg("us_probe_angle", "斜角 (45/60/70°)", "Angle beam (45/60/70°)");
    I18n::reg("us_probe_paut", "フェーズドアレイ (PAUT)", "Phased array (PAUT)");
    I18n::reg("us_ndt_target", "検査対象", "Inspection target");
    I18n::reg("us_tgt_weld", "溶接部 (鋼)", "Weld (steel)");
    I18n::reg("us_tgt_cfrp", "CFRP積層板", "CFRP laminate");
    I18n::reg("us_tgt_concrete", "コンクリート", "Concrete");
    I18n::reg("us_tgt_pipe", "配管減肉", "Pipe wall thinning");
    I18n::reg("us_prim_freq", "1次周波数", "Primary frequency");
    I18n::reg("us_diff_freq", "差音", "Difference tone");
    I18n::reg("us_diff_u", "kHz (指向性スピーカー)",
              "kHz (parametric loudspeaker)");
    // 媒質
    I18n::reg("us_med_section", "媒質", "Medium properties");
    I18n::reg("us_h_tissue", "組織/材料", "Tissue / material");
    I18n::reg("us_mat_steel_l", "鋼 (縦波)", "Steel (longitudinal)");
    I18n::reg("us_mat_steel_s", "鋼 (横波)", "Steel (shear)");
    I18n::reg("us_mat_cfrp", "CFRP (0°)", "CFRP (0°)");
    I18n::reg("us_mat_water_c", "水 (接触媒質)", "Water (couplant)");
    I18n::reg("us_mat_water", "水", "Water");
    I18n::reg("us_mat_soft", "軟組織 (平均)", "Soft tissue (average)");
    I18n::reg("us_mat_fat", "脂肪", "Fat");
    I18n::reg("us_mat_liver", "肝臓", "Liver");
    I18n::reg("us_mat_bone", "骨 (皮質)", "Bone (cortical)");
    I18n::reg("us_powerlaw", "べき乗則の吸収 (分数階ラプラシアン)",
              "Power-law absorption (fractional Laplacian)");
    I18n::reg("us_nonlinear", "非線形 (B/A)", "Nonlinear (B/A)");
    // 媒質表 — 文献値データベースであることと、材料への反映
    I18n::reg("us_h_y", "y", "y");
    I18n::reg("us_h_z", "Z [MRayl]", "Z [MRayl]");
    I18n::reg("us_med_source",
              "▸ 文献値データベース (Duck 1990 / IT'IS Tissue Properties V4.1 / "
              "Krautkrämer 1990、B/A は Hamilton & Blackstock 1998)。\n"
              "吸収は α(f) = α₀·f^y [dB/cm]、Z = ρc は表の値からの計算値。"
              "プロジェクトの材料とは独立です — 下のボタンで材料へ反映できます。",
              "▸ Literature database (Duck 1990 / IT'IS Tissue Properties V4.1 / "
              "Krautkrämer 1990; B/A from Hamilton & Blackstock 1998).\n"
              "Absorption follows α(f) = α₀·f^y [dB/cm]; Z = ρc is computed from "
              "the table. This is independent of the project materials — use the "
              "button below to apply a row to a material.");
    I18n::reg("us_apply_target", "反映先の材料", "Target material");
    I18n::reg("us_apply_btn", "選択した媒質を材料へ適用 (ρ, c)",
              "Apply the selected medium to the material (ρ, c)");
    I18n::reg("us_apply_none",
              "プロジェクトに材料がありません (材料タブで追加してください)",
              "The project has no materials (add one in the Materials tab)");
    I18n::reg("us_apply_done",
              "材料 %1 に ρ = %2 kg/m³, c = %3 m/s を設定しました",
              "Set ρ = %2 kg/m³, c = %3 m/s on material %1");
    // HIFU の焦点音場 (実計算)
    I18n::reg("us_focus_section", "焦点音場 (線形集束理論による実計算)",
              "Focal field (computed from linear focusing theory)");
    I18n::reg("us_aperture", "開口径 (直径 2a)", "Aperture diameter (2a)");
    I18n::reg("us_focal_len", "曲率半径 R (幾何焦点距離)",
              "Radius of curvature R (geometric focal length)");
    I18n::reg("us_med_used", "評価に使う媒質", "Medium used");
    I18n::reg("us_focal_i", "焦点強度 I", "Focal intensity I");
    I18n::reg("us_focal_gain", "焦点音圧利得 kh", "Focal pressure gain kh");
    I18n::reg("us_atten", "音源→焦点 減衰", "Source→focus attenuation");
    I18n::reg("us_beamw", "焦点 −6 dB 幅 (強度)",
              "Focal −6 dB width (intensity)");
    I18n::reg("us_mi", "機械指標 MI", "Mechanical index MI");
    I18n::reg("us_shock", "衝撃形成距離 x_sh", "Shock formation distance x_sh");
    I18n::reg("us_goldberg", "Gol'dberg 数 Γ", "Gol'dberg number Γ");
    I18n::reg("us_regime_lin", "準線形 (Γ ≤ 0.1)", "Quasi-linear (Γ ≤ 0.1)");
    I18n::reg("us_regime_trans", "遷移域 (0.1 < Γ < 10)",
              "Transitional (0.1 < Γ < 10)");
    I18n::reg("us_regime_shock", "非線形域 (Γ ≥ 10 — 衝撃形成)",
              "Nonlinear (Γ ≥ 10 — shock formation)");
    I18n::reg("us_regime_unknown", "非線形域 判定不可 (B/A 不明)",
              "Nonlinear regime unknown (B/A not available)");
    I18n::reg("us_hifu_note",
              "▸ 線形集束理論の実計算: 球面集束開口の Rayleigh 積分の軸上閉形式 "
              "(O'Neil 1949) に開口径・曲率半径・周波数・音響出力・媒質を代入。\n"
              "放射インピーダンスは ρc、吸収は片道の単純減衰と仮定。"
              "非線形飽和は含まないため、Γ ≫ 1 では実際の焦点音圧はこれより低い。\n"
              "MI は IEC 62359 の定義 (0.3 dB/cm/MHz デレーティング、正弦波を仮定)。"
              "アレイの素子分割・グレーティングローブは未考慮。",
              "▸ Real calculation from linear focusing theory: the on-axis "
              "closed form of the Rayleigh integral for a spherical bowl "
              "(O'Neil 1949), evaluated with the aperture, radius of curvature, "
              "frequency, acoustic power and medium.\n"
              "Radiation impedance is assumed to be ρc and absorption a simple "
              "one-way decay. Nonlinear saturation is not included, so for "
              "Γ ≫ 1 the true focal pressure is lower than shown.\n"
              "MI follows the IEC 62359 definition (0.3 dB/cm/MHz derating, "
              "sinusoidal waveform assumed). Array element discretisation and "
              "grating lobes are not modelled.");
    I18n::reg("us_hifu_bad",
              "⚠ 入力が不正です (0 < 開口半径 < 曲率半径、周波数 > 0、出力 ≥ 0)",
              "⚠ Invalid input (0 < aperture radius < radius of curvature, "
              "frequency > 0, power ≥ 0)");
    // ビームフォーミング
    I18n::reg("us_bf_section", "ビームフォーミング", "Beamforming");
    I18n::reg("us_tx_focus", "送信フォーカス遅延則", "Transmit focus delay law");
    I18n::reg("us_rx_focus", "ダイナミック受信フォーカス",
              "Dynamic receive focus");
    I18n::reg("us_apod", "アポダイゼーション (Hanning)",
              "Apodization (Hanning)");
    I18n::reg("us_planewave", "平面波コンパウンディング",
              "Plane-wave compounding");
    I18n::reg("us_steer", "ステアリング角", "Steering angle");
    // 評価・出力
    I18n::reg("us_out_section", "評価・出力", "Outputs");
    I18n::reg("us_o_beam", "ビームプロファイル (-6dB幅)",
              "Beam profile (-6 dB width)");
    I18n::reg("us_o_psf", "点像分布関数 PSF", "Point spread function (PSF)");
    I18n::reg("us_o_bmode", "Bモード画像シミュレーション",
              "B-mode image simulation");
    I18n::reg("us_o_miti", "MI / TI (安全指標)",
              "MI / TI (safety indices)");
    I18n::reg("us_o_ispta", "焦点音圧・音響強度 ISPTA",
              "Focal pressure and intensity ISPTA");
    I18n::reg("us_o_cem43", "加熱と熱線量 CEM43",
              "Heating and thermal dose CEM43");
    I18n::reg("us_o_cavitation", "キャビテーションの起こりやすさ",
              "Likelihood of cavitation");
    I18n::reg("us_o_scan", "A/B/C スキャン表示", "A / B / C scan display");
    I18n::reg("us_o_dac", "欠陥エコー DAC曲線", "Flaw echo DAC curve");
    I18n::reg("us_o_saft", "SAFT / TFM 再構成画像",
              "SAFT / TFM reconstruction");
    I18n::reg("us_o_diffeff", "差音生成効率", "Difference-tone efficiency");
    I18n::reg("us_o_pattern", "指向性ビームパターン", "Directivity beam pattern");
    I18n::reg("us_btn_beam", "📊 ビームプロファイル", "📊 Beam profile");
    I18n::reg("us_btn_anim", "🎬 伝搬アニメーション (H5)",
              "🎬 Propagation animation (H5)");
    I18n::reg("us_btn_report", "📄 レポート", "📄 Report");
    // アレイ / NDT / パラメトリックアレイの入力と、ビーム計算の結果
    I18n::reg("us_pitch", "素子ピッチ", "Element pitch");
    I18n::reg("us_radius", "コンベックスの曲率半径", "Convex radius of curvature");
    I18n::reg("us_pw_row", "平面波の本数 / 角度の範囲", "Plane waves: count / angle range");
    I18n::reg("us_pw_unit", "本   ±", "waves   ±");
    I18n::reg("us_ndt_d", "振動子の直径", "Element diameter");
    I18n::reg("us_ndt_fbh", "基準の平底穴の直径", "Reference flat-bottom hole diameter");
    I18n::reg("us_ndt_t", "板厚", "Plate thickness");
    I18n::reg("us_ndt_cw", "くさびの音速 (縦波)", "Wedge sound speed (longitudinal)");
    I18n::reg("us_ndt_pcs", "探触子の間隔 (PCS)", "Probe centre separation (PCS)");
    I18n::reg("us_ndt_cycles", "パルス長", "Pulse length");
    I18n::reg("us_ndt_cycles_u", "周期", "cycles");
    I18n::reg("us_so_d", "放射面の直径", "Radiating diameter");
    I18n::reg("us_so_spl", "1 次波の音圧レベル (放射面、2 つのそれぞれ)",
              "Primary level (at the source, each of the two)");
    I18n::reg("us_so_r", "聴く位置の距離", "Listening distance");
    I18n::reg("us_so_air", "媒質は 20 ℃・50 %・1 気圧の空気 (下の媒質表は使いません)",
              "The medium is air at 20 °C, 50 %, 1 atm (the medium table below is not used)");
    I18n::reg("us_img_section", "画像の合成", "Image formation");
    I18n::reg("us_pressure", "負の最大音圧 (焦点、水中)", "Peak negative pressure (focus, in water)");
    I18n::reg("us_tx_power", "送信の出力 (時間平均)", "Transmitted power (time average)");
    I18n::reg("us_r_miti",
              "\n安全指標: MI = %1 (焦点の深さで 0.3 dB/cm/MHz 弱めた値)、軟部組織の TI (TIS、走査) = %2。"
              "骨の TI (TIB / TIC) は計算していません。",
              "\nSafety indices: MI = %1 (derated by 0.3 dB/cm/MHz to the focus), soft-tissue TI (TIS, "
              "scanned) = %2. The bone indices (TIB / TIC) are not calculated.");
    I18n::reg("us_ndt_hole", "平底穴の深さ", "Flat-bottom hole depth");
    I18n::reg("us_a_title", "時間を深さに直した受信波形 (A スキャン、穴の真上)",
              "Received waveform over depth (A-scan, above the hole)");
    I18n::reg("us_b_title", "B スキャン (横 ±%1 mm、深さ 0〜%2 mm)", "B-scan (lateral ±%1 mm, depth 0 to %2 mm)");
    I18n::reg("us_c_title", "C スキャン (穴の深さのエコー、縦横 ±%1 mm)",
              "C-scan (echo at the hole depth, ±%1 mm both ways)");
    // 加熱と熱線量、キャビテーション
    I18n::reg("us_heat_section", "加熱と組織の値", "Heating and tissue values");
    I18n::reg("us_heat_on", "照射時間", "Exposure time");
    I18n::reg("us_heat_duty", "音を出している割合", "Duty cycle");
    I18n::reg("us_heat_off", "照射のあとに追う時間", "Cooling time followed");
    I18n::reg("us_heat_k", "熱伝導率", "Thermal conductivity");
    I18n::reg("us_heat_c", "比熱", "Specific heat");
    I18n::reg("us_heat_flow", "血流", "Blood flow");
    I18n::reg("us_heat_dose", "壊死とみなす熱線量", "Dose taken as necrosis");
    I18n::reg("us_heat_min", "分 (43 ℃ に換算)", "min (equivalent at 43 °C)");
    I18n::reg("us_cav_p", "キャビテーションのしきい値", "Cavitation threshold");
    I18n::reg("us_cav_s", "しきい値のばらつき", "Threshold spread");
    I18n::reg("us_heat_note",
              "媒質を選び直すと、熱の値にはその組織の代表値が入ります (文献で 1〜2 割、血流はもっと違います)。"
              "壊死の目安は 240 分がよく使われます。キャビテーションのしきい値は、短いパルス 1 発で気泡ができる"
              "確率が半分になる負圧です。水を多く含む軟組織では 26〜30 MPa、脂肪では 15 MPa ほどと"
              "報告されています (Maxwell ほか 2013、1.1 MHz)。測った値があれば書き換えてください。",
              "Choosing another medium fills in typical heat values for that tissue (published values differ "
              "by 10-20 %, blood flow by more). 240 min is the usual figure for necrosis. The cavitation "
              "threshold is the negative pressure at which a single short pulse makes a bubble half of the "
              "time: 26-30 MPa is reported for water-rich soft tissue and about 15 MPa for fat (Maxwell et "
              "al. 2013, 1.1 MHz). Replace it with a measured value if you have one.");
    I18n::reg("us_heat_bad",
              "\n⚠ 加熱の入力が範囲外です (照射 0.001〜3600 秒、割合 0〜100 %、追う時間 0〜3600 秒)",
              "\n⚠ A heating input is out of range (exposure 0.001-3600 s, duty 0-100 %, cooling 0-3600 s)");
    I18n::reg("us_r_heat", "\nいちばん熱くなる点は音源から %1 mm で、最高 %2 ℃ (体温 37 ℃ から)。",
              "\nThe hottest point is %1 mm from the source and reaches %2 °C (from 37 °C).");
    I18n::reg("us_r_lesion", "熱線量が %1 分を超える範囲は、長さ %2 mm、直径 %3 mm、体積 %4 mm³。",
              " The dose exceeds %1 min over a length of %2 mm and a diameter of %3 mm (%4 mm³).");
    I18n::reg("us_r_no_lesion", "熱線量が %1 分を超える点はありません (最大 %2 分)。",
              " Nowhere does the dose exceed %1 min (highest %2 min).");
    I18n::reg("us_r_heat_cut", "この範囲は音源の縁の高さ (そこから手前は体温のままとして計算) に近いので、大きさは下限です。",
              " The region comes close to the rim of the source, below which body temperature is assumed, so "
              "its size is a lower bound.");
    I18n::reg("us_r_heat_water", "水はほとんど音を吸収しないので温まりません。媒質の表で組織を選んでください。",
              " Water hardly absorbs sound and is not heated. Choose a tissue in the medium table.");
    I18n::reg("us_r_heat_near", "吸収が強く、焦点に届く前に熱になるので、音源の近くのほうが熱くなります。",
              " Absorption is strong: the sound turns into heat before the focus, so the region near the "
              "source is hotter.");
    I18n::reg("us_r_boil", "\n⚠ 100 ℃ を超えます。沸騰と気泡で実際の温度と形は変わります (計算に含みません)。",
              "\n⚠ Above 100 °C boiling and bubbles change the real temperature and shape (not included).");
    I18n::reg("us_r_heat_shock",
              "\n⚠ Gol'dberg 数が大きく、波がひずんで発熱が増える条件です。その分は含まないので、実際はもっと熱くなります。",
              "\n⚠ The Gol'dberg number is large: the wave distorts and heats more than calculated here.");
    I18n::reg("us_r_heat_note",
              "\n▸ 減衰した音は全部熱になるとみなします。血流と組織の値は温度で変わらず、皮膚や骨での反射と屈折は含みません。",
              "\n▸ All attenuated sound is taken as heat. Blood flow and tissue values do not change with "
              "temperature; reflection and refraction at skin and bone are not included.");
    I18n::reg("us_r_cav",
              "\n短いパルス 1 発でキャビテーションが起きる確率は、焦点で %1 (負圧 %2 MPa、しきい値 %3 MPa)。",
              "\nA single short pulse causes cavitation at the focus with a probability of %1 (negative "
              "pressure %2 MPa, threshold %3 MPa).");
    I18n::reg("us_r_cav_few", "0.1 % 未満", "less than 0.1 %");
    I18n::reg("us_r_cav_size", "しきい値を超える範囲は長さ %1 mm、直径 %2 mm。",
              " The threshold is exceeded over a length of %1 mm and a diameter of %2 mm.");
    I18n::reg("us_r_cav_note",
              "\n▸ 負圧は線形の計算の振幅です。波がひずむと負圧はこれより小さくなります。長いパルスや繰り返しの照射では、"
              "しきい値より低い音圧でも気泡ができます。",
              "\n▸ The negative pressure is the amplitude of the linear calculation; distortion makes it "
              "smaller. Long or repeated pulses make bubbles below the threshold.");
    I18n::reg("us_x_time", "時刻 [s]", "Time [s]");
    I18n::reg("us_y_temp", "温度 [℃]", "Temperature [°C]");
    I18n::reg("us_heat_line", "いちばん熱くなる点の温度", "Temperature of the hottest point");
    I18n::reg("us_dose_title", "熱線量の分布 (横: 音源から %1〜%2 mm、縦: 中心から ±%3 mm)",
              "Thermal dose (across: %1-%2 mm from the source, up: ±%3 mm from the axis)");
    I18n::reg("us_dose_legend", "熱線量", "Dose");
    I18n::reg("us_dose_unit", "分", "min");
    I18n::reg("us_dose_top", "%1 以上", "≥ %1");
    I18n::reg("us_stale", "「📊 ビームプロファイル」を押すと、いまの設定で計算します。設定はプロジェクトに"
              "保存されません。",
              "Press “📊 Beam profile” to calculate with the current settings. The settings are "
              "not saved in the project.");
    I18n::reg("us_bad", "⚠ 入力が範囲外です", "⚠ An input is out of range");
    I18n::reg("us_bad_array",
              "⚠ 計算できません (素子数 2〜1024、比帯域 2〜150 %、ステアリング ±60°、平面波 2〜201 本・"
              "±45° まで。コンベックスは素子の並びが半周まで)",
              "⚠ Cannot be calculated (2–1024 elements, 2–150 % bandwidth, ±60° steering, 2–201 plane "
              "waves within ±45°; a convex array may span at most half a circle)");
    I18n::reg("us_bad_matrix",
              "2D マトリクスは素子の高さ方向も要るので計算していません",
              "2D matrix arrays need the elevation direction and are not calculated");
    I18n::reg("us_bad_concrete",
              "コンクリートの音速・吸収は媒質表にありません (骨材と配合で大きく変わります)。"
              "ほかの検査対象を選ぶと計算します",
              "Concrete is not in the medium table (it varies widely with aggregate and mix). "
              "Choose another target to calculate");
    I18n::reg("us_r_array",
              "媒質 %1 (c = %2 m/s)、波長 %3 mm、開口 %4 mm、ピッチ %5 波長。\n"
              "焦点 %6 mm での −6 dB 幅: 横 %7 mm、深さ %8 mm。エコーの中心周波数 %9 MHz。",
              "Medium %1 (c = %2 m/s), wavelength %3 mm, aperture %4 mm, pitch %5 wavelengths.\n"
              "−6 dB widths at the %6 mm focus: lateral %7 mm, axial %8 mm. Echo centre "
              "frequency %9 MHz.");
    I18n::reg("us_r_side", " 主ローブの外の最大は %1 dB (%2°)。",
              " The highest level outside the main lobe is %1 dB (at %2°).");
    I18n::reg("us_r_grating",
              "\n⚠ グレーティングローブが %1° に出ます。短いパルスでは弱まりますが、ピッチを %2 mm "
              "以下にすると無くなります。",
              "\n⚠ Grating lobes appear at %1°. Short pulses weaken them; a pitch of %2 mm or less "
              "removes them.");
    I18n::reg("us_r_array_note",
              "\n▸ 点反射体 1 つの送受信エコー。横幅は走査線を固定して反射体を横に動かしたときの、エコーの"
              "最大値の幅です。高さ方向、非線形、音速のむらは含みません。素子の幅はピッチと同じとみなします。",
              "\n▸ Pulse-echo response of a single point reflector. The lateral width is that of the "
              "echo maximum as the reflector moves across a fixed scan line. Elevation, nonlinearity "
              "and sound-speed variations are not included; the element width is taken as the pitch.");
    I18n::reg("us_r_paut", " くさびは含まず、素子が材料に直接触れているとして計算します。",
              " The wedge is not included: the elements are taken to touch the material directly.");
    I18n::reg("us_r_normal",
              "媒質 %1、波長 %2 mm、近距離音場長 N = %3 mm、送受信で −6 dB になる指向角 ±%4°。\n"
              "深さ %5 mm の平底穴 φ%6 mm のエコー: 送信に対して %7 dB。裏面 (%8 mm) のエコーは %9 dB。",
              "Medium %1, wavelength %2 mm, near-field length N = %3 mm, pulse-echo −6 dB half-angle "
              "±%4°.\nEcho of a φ%6 mm flat-bottom hole at %5 mm: %7 dB relative to the transmitted "
              "level; back wall (%8 mm): %9 dB.");
    I18n::reg("us_r_normal_near",
              "媒質 %1、波長 %2 mm、近距離音場長 N = %3 mm、送受信で −6 dB になる指向角 ±%4°。\n"
              "深さ %5 mm は近距離音場の中なので、平底穴のエコーは式で決まりません。",
              "Medium %1, wavelength %2 mm, near-field length N = %3 mm, pulse-echo −6 dB half-angle "
              "±%4°.\nThe depth of %5 mm is inside the near field, where the formula does "
              "not give the hole echo.");
    I18n::reg("us_r_normal_note",
              "\n▸ 円形平板の振動子と、音束より十分小さい平底穴の閉形式 (DGS)。N より深い所だけを描きます。"
              "走査の図は穴と裏面のエコーを重ねたもので、穴が裏面を隠す分と多重反射は含みません。",
              "\n▸ Closed form for a circular plane element and a flat-bottom hole much smaller than "
              "the beam (DGS). Only depths beyond N are drawn. The scans add the hole and back-wall echoes; "
              "shadowing of the back wall and multiple echoes are not included.");
    I18n::reg("us_r_angle", "媒質 %1 (c = %2 m/s)、板厚 %3 mm、くさび c = %4 m/s。",
              "Medium %1 (c = %2 m/s), plate %3 mm, wedge c = %4 m/s.");
    I18n::reg("us_r_angle_row",
              "\n屈折角 %1°: くさびの角度 %2°、0.5 スキップの路程 %3 mm、表面の距離 %4 mm",
              "\nRefracted %1°: wedge angle %2°, half-skip path %3 mm, surface distance %4 mm");
    I18n::reg("us_r_angle_none", "\n屈折角 %1°: このくさびでは作れません",
              "\nRefracted %1°: not possible with this wedge");
    I18n::reg("us_r_angle_both", " (縦波も入ります)", " (longitudinal waves also enter)");
    I18n::reg("us_r_tofd",
              "媒質 %1 (c = %2 m/s)、板厚 %3 mm、探触子の間隔 %4 mm。\n"
              "到達時間: 表面を伝わる波 %5 µs、裏面 %6 µs。表面から %7 mm までは表面の波に重なって"
              "見えません (パルス長 %8 µs)。",
              "Medium %1 (c = %2 m/s), plate %3 mm, separation %4 mm.\nArrival times: lateral wave "
              "%5 µs, back wall %6 µs. Tips within %7 mm of the surface are hidden by the lateral "
              "wave (pulse length %8 µs).");
    I18n::reg("us_r_tofd_note",
              "\n▸ 欠陥の先端が 2 つの探触子の中央にあり、同じ種類の波だけを使うときの関係です。",
              "\n▸ Valid for a tip midway between the probes and a single wave type.");
    I18n::reg("us_r_sonar",
              "差音 %1 kHz: 距離 %2 m の軸上で %3 dB、音圧が −3 dB になる角度 ±%4°。\n"
              "仮想音源の長さ %5 m、1 次波が広がり始める距離 %6 m。",
              "Difference tone %1 kHz: %3 dB on axis at %2 m, −3 dB half-angle ±%4°.\nVirtual array "
              "length %5 m; the primary beam starts to spread at %6 m.");
    I18n::reg("us_r_sonar_spread",
              "\n⚠ 1 次波が吸収される前に広がるので、実際の差音は計算より弱く、角度も広くなります。",
              "\n⚠ The primaries spread before they are absorbed, so the real tone is weaker and "
              "wider than calculated.");
    I18n::reg("us_r_sonar_near",
              "\n⚠ 聴く位置が仮想音源の長さより近いので、距離の式 (1/r) が成り立ちません。",
              "\n⚠ The listener is closer than the virtual array length, where the 1/r formula "
              "does not hold.");
    I18n::reg("us_r_sonar_sat",
              "\n⚠ 1 次波が強く、飽和します (Γ = %1)。実際の差音は計算より弱くなります。",
              "\n⚠ The primaries are strong enough to saturate (Γ = %1); the real tone is weaker "
              "than calculated.");
    I18n::reg("us_r_sonar_note",
              "\n▸ Westervelt の式: 1 次波は広がらない細い音束で、吸収で弱まるとみなします。",
              "\n▸ Westervelt's formula: the primaries form a narrow beam that does not spread and "
              "decays by absorption.");
    I18n::reg("us_r_hifu",
              "軸上の強度の最大は音源から %1 mm、−6 dB の長さ %2 mm。連続波なら ISPTA は焦点強度と同じで、"
              "パルスなら照射時間の割合を掛けた値です。",
              "The on-axis intensity peaks %1 mm from the source with a −6 dB length of %2 mm. For "
              "continuous waves ISPTA equals the focal intensity; for pulses multiply by the duty "
              "cycle.");
    I18n::reg("us_x_angle", "方位 [°]", "Angle [deg]");
    I18n::reg("us_x_depth", "深さ [mm]", "Depth [mm]");
    I18n::reg("us_x_time", "到達時間 [µs]", "Arrival time [µs]");
    I18n::reg("us_y_echo", "エコー [dB]", "Echo [dB]");
    I18n::reg("us_y_width", "横の −6 dB 幅 [mm]", "Lateral −6 dB width [mm]");
    I18n::reg("us_y_p", "音圧 [dB]", "Pressure [dB]");
    I18n::reg("us_y_int", "強度 [W/cm²]", "Intensity [W/cm²]");
    I18n::reg("us_psf_title", "点像 (横 ±%1 mm、縦 %2〜%3 mm)", "PSF (lateral ±%1 mm, depth %2 to %3 mm)");
    I18n::reg("us_psf_env", "エコー", "Echo");
    I18n::reg("us_rep_title", "超音波の計算書", "Ultrasound calculation report");
    return true;
}();

// ── 小物ヘルパー (mock の badge / muted / q-table 相当) ─────────────────────
const char kWarn[] = "#B45309";     // badge warn

QLabel *makeBadge(const QString &text, const char *color, QWidget *parent)
{
    auto *l = new QLabel(text, parent);
    l->setStyleSheet(QString("color:%1; border:1px solid %1; border-radius:3px;"
                             " padding:1px 6px; font-weight:600;").arg(color));
    return l;
}

QLabel *makeHint(const QString &text, QWidget *parent)
{
    auto *l = new QLabel(text, parent);
    l->setWordWrap(true);
    return l;
}

QLabel *makeMono(const QString &text, QWidget *parent)
{
    auto *l = new QLabel(text, parent);
    QFont f = l->font();
    // 実在するファミリのみ指定 (Theme が環境ごとに解決済み)
    if (const QString mf = Theme::monoFontFamily(); !mf.isEmpty())
        f.setFamily(mf);
    f.setStyleHint(QFont::Monospace);
    l->setFont(f);
    return l;
}

QCheckBox *makeCheck(const QString &text, bool on, QWidget *parent)
{
    auto *c = new QCheckBox(text, parent);
    c->setChecked(on);
    return c;
}

QLineEdit *numEdit(const QString &text, QWidget *parent, int w = 80)
{
    auto *e = new QLineEdit(text, parent);
    e->setMaximumWidth(w);
    return e;
}

// <Seg> 相当 (少数選択肢の排他セグメント) — QComboBox で再現
QComboBox *makeSeg(const QStringList &items, int current, QWidget *parent)
{
    auto *c = new QComboBox(parent);
    c->addItems(items);
    c->setCurrentIndex(current);
    return c;
}

QHBoxLayout *unitRow(QWidget *w, const QString &unit, QWidget *parent)
{
    auto *h = new QHBoxLayout();
    h->addWidget(w);
    h->addWidget(new QLabel(unit, parent));
    h->addStretch(1);
    h->setSpacing(6);
    return h;
}

// mock の <Row> 相当: チェックボックスを横並びに
QHBoxLayout *checkRow(const QVector<QCheckBox *> &boxes)
{
    auto *h = new QHBoxLayout();
    h->setSpacing(8);
    for (auto *b : boxes)
        h->addWidget(b);
    h->addStretch(1);
    return h;
}

QTableWidgetItem *textItem(const QString &s) { return new QTableWidgetItem(s); }

QTableWidgetItem *numItem(const QString &s)
{
    auto *it = new QTableWidgetItem(s);
    it->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    return it;
}

QTableWidget *makeTable(const QStringList &headers, int rows, QWidget *parent,
                        int minH)
{
    auto *t = new QTableWidget(rows, headers.size(), parent);
    t->setHorizontalHeaderLabels(headers);
    t->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    t->horizontalHeader()->setStretchLastSection(true);
    t->verticalHeader()->setVisible(false);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setMinimumHeight(minH);
    return t;
}

// 媒質表は文献値データベース (src/acoustics/core/FocusedField) を表示する。
// GUI 側は id → 表示名キーの対応だけを持つ (数値は core 側が出典付きで保持)。
const char *mediumLabelKey(const char *id, bool ndt)
{
    const QLatin1String s(id);
    if (s == QLatin1String("water"))       return ndt ? "us_mat_water_c"
                                                      : "us_mat_water";
    if (s == QLatin1String("soft_tissue")) return "us_mat_soft";
    if (s == QLatin1String("fat"))         return "us_mat_fat";
    if (s == QLatin1String("liver"))       return "us_mat_liver";
    if (s == QLatin1String("bone"))        return "us_mat_bone";
    if (s == QLatin1String("steel_long"))  return "us_mat_steel_l";
    if (s == QLatin1String("steel_shear")) return "us_mat_steel_s";
    if (s == QLatin1String("cfrp"))        return "us_mat_cfrp";
    return id;
}
} // namespace

// ── UltrasoundTab ───────────────────────────────────────────────────────────
UltrasoundTab::UltrasoundTab(Project *project, QWidget *parent)
    : QScrollArea(parent), m_p(project)
{
    auto *body = new QWidget(this);
    auto *v = new QVBoxLayout(body);
    v->setContentsMargins(8, 8, 8, 8);
    v->setSpacing(8);

    // ── 超音波解析 (概要 + 用途) ────────────────────────────────────────────
    auto *sm = new SectionBox(I18n::tr("us_main_section"), body);
    sm->vbox()->addWidget(makeHint(I18n::tr("us_main_hint"), sm));
    m_app = makeSeg({ I18n::tr("us_app_medical"), I18n::tr("us_app_hifu"),
                      I18n::tr("us_app_ndt"), I18n::tr("us_app_sonar") },
                    0, sm);
    sm->form()->addRow(I18n::tr("us_app"), m_app);
    v->addWidget(sm);

    // ── トランスデューサ (用途ごとに切替) ───────────────────────────────────
    auto *st = new SectionBox(I18n::tr("us_trans_section"), body);
    m_transStack = new QStackedWidget(st);
    m_transStack->addWidget(buildMedicalTrans());   // 0 medical
    m_transStack->addWidget(buildHifuTrans());      // 1 hifu
    m_transStack->addWidget(buildNdtTrans());       // 2 ndt
    m_transStack->addWidget(buildSonarTrans());     // 3 sonar
    st->vbox()->addWidget(m_transStack);
    st->vbox()->addWidget(buildArrayBox());         // 医療と NDT の PAUT で共用
    v->addWidget(st);

    // ── 焦点音場 (HIFU のみ / 実計算) ───────────────────────────────────────
    m_focusSection = buildFocusSection(body);
    v->addWidget(m_focusSection);
    m_heatSection = buildHeatSection(body);
    v->addWidget(m_heatSection);

    // ── 媒質 (文献値データベース + プロジェクト材料への反映) ────────────────
    auto *sd = new SectionBox(I18n::tr("us_med_section"), body);
    m_medTable = makeTable({ I18n::tr("us_h_tissue"), "c [m/s]",
                             QString::fromUtf8("ρ [kg/m³]"),
                             QString::fromUtf8("α₀ [dB/cm/MHz^y]"),
                             I18n::tr("us_h_y"), "B/A", I18n::tr("us_h_z") },
                           5, sd, 170);
    m_medTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_medTable->setSelectionMode(QAbstractItemView::SingleSelection);
    sd->vbox()->addWidget(m_medTable);
    // 「サンプル」ではなく出典付きの文献値データベースであることを明示する
    auto *medNote = makeHint(I18n::tr("us_med_source"), sd);
    medNote->setStyleSheet("font-size:11px; color:palette(mid);");
    sd->vbox()->addWidget(medNote);
    // 選択した媒質を Project の材料 (ρ, c) へ反映する導線
    m_matTarget = tabhelp::contentsCombo(sd);
    m_applyMedium = new QPushButton(I18n::tr("us_apply_btn"), sd);
    auto *applyRow = new QHBoxLayout();
    applyRow->addWidget(m_matTarget);
    applyRow->addWidget(m_applyMedium);
    applyRow->addStretch(1);
    sd->form()->addRow(I18n::tr("us_apply_target"), applyRow);
    m_applyStatus = makeHint(QString(), sd);
    sd->vbox()->addWidget(m_applyStatus);
    m_powerLaw  = makeCheck(I18n::tr("us_powerlaw"),  true,  sd);
    m_nonlinear = makeCheck(I18n::tr("us_nonlinear"), false, sd);
    sd->vbox()->addLayout(checkRow({ m_powerLaw, m_nonlinear }));
    v->addWidget(sd);

    // ── ビームフォーミング ──────────────────────────────────────────────────
    auto *sb = new SectionBox(I18n::tr("us_bf_section"), body);
    m_bfSection = sb;
    m_txFocus   = makeCheck(I18n::tr("us_tx_focus"),  true,  sb);
    m_rxFocus   = makeCheck(I18n::tr("us_rx_focus"),  true,  sb);
    m_apod      = makeCheck(I18n::tr("us_apod"),      true,  sb);
    m_planeWave = makeCheck(I18n::tr("us_planewave"), false, sb);
    sb->vbox()->addLayout(checkRow({ m_txFocus, m_rxFocus }));
    sb->vbox()->addLayout(checkRow({ m_apod, m_planeWave }));
    m_steerAngle = numEdit("0", sb);
    sb->form()->addRow(I18n::tr("us_steer"),
                       unitRow(m_steerAngle, QString::fromUtf8("±60°"), sb));
    m_pwCount = numEdit("11", sb, 50);
    m_pwAngle = numEdit("10", sb, 50);
    auto *pw = new QHBoxLayout();
    pw->addWidget(m_pwCount);
    pw->addWidget(new QLabel(I18n::tr("us_pw_unit"), sb));
    pw->addWidget(m_pwAngle);
    pw->addWidget(new QLabel(QString::fromUtf8("°"), sb));
    pw->addStretch(1);
    sb->form()->addRow(I18n::tr("us_pw_row"), pw);
    v->addWidget(sb);

    // ── 評価・出力 (用途ごとに切替 + 共通ボタン) ────────────────────────────
    auto *so = new SectionBox(I18n::tr("us_out_section"), body);
    m_outStack = new QStackedWidget(so);
    m_outStack->addWidget(buildMedicalOut());   // 0 medical
    m_outStack->addWidget(buildHifuOut());      // 1 hifu
    m_outStack->addWidget(buildNdtOut());       // 2 ndt
    m_outStack->addWidget(buildSonarOut());     // 3 sonar
    so->vbox()->addWidget(m_outStack);
    auto *hb = new QHBoxLayout();
    auto *beamBtn   = new QPushButton(I18n::tr("us_btn_beam"), so);
    beamBtn->setObjectName("us_beam");
    auto *animBtn   = new QPushButton(I18n::tr("us_btn_anim"), so);
    auto *reportBtn = new QPushButton(I18n::tr("us_btn_report"), so);
    // 時間領域の波動計算が無いので、伝搬の動画は作れない
    tabhelp::markNotImplemented(animBtn, I18n::tr(tabhelp::notimpl::kEngine));
    for (QPushButton *b : { beamBtn, animBtn, reportBtn }) hb->addWidget(b);
    connect(beamBtn, &QPushButton::clicked, this, &UltrasoundTab::computeBeam);
    connect(reportBtn, &QPushButton::clicked, this, [this] {
        tabreport::exportTab(this, *m_p, I18n::tr("us_rep_title"), QStringLiteral("ultrasound"));
    });
    hb->addStretch(1);
    so->vbox()->addLayout(hb);
    m_result = makeHint(QString(), so);
    m_result->setObjectName("us_result");
    so->vbox()->addWidget(m_result);
    m_plot = new MiniPlot(so);
    m_plot2 = new MiniPlot(so);
    m_psf = new FieldHeatmap(so);
    m_cscan = new FieldHeatmap(so);
    m_cscan->setSquare(true);
    m_cscan->setMinimumHeight(260);
    for (QWidget *w : { static_cast<QWidget *>(m_plot), static_cast<QWidget *>(m_plot2) })
        w->setMinimumHeight(200);
    m_psf->setMinimumHeight(260);
    for (QWidget *w : { static_cast<QWidget *>(m_plot), static_cast<QWidget *>(m_plot2),
                        static_cast<QWidget *>(m_psf), static_cast<QWidget *>(m_cscan) })
        so->vbox()->addWidget(w);
    v->addWidget(so);

    // ── 画像の合成 (医療のアレイと NDT の PAUT) ────────────────────────────
    auto *si = new SectionBox(I18n::tr("us_img_section"), body);
    m_imageSection = si;
    m_imagePanel = new UltrasoundImagePanel(
        [this](acoustics::ultrasound::ArrayBeamInput *in) { return arrayInput(in); }, si);
    si->vbox()->addWidget(m_imagePanel);
    v->addWidget(si);

    v->addStretch(1);
    setWidget(body);
    setWidgetResizable(true);
    setFrameShape(QFrame::NoFrame);

    connect(m_app, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (m_updating) return;
        m_appIdx = i;
        onAppChanged();
    });
    // 媒質の選択は焦点音場の実計算に効く
    connect(m_medTable, &QTableWidget::itemSelectionChanged, this,
            &UltrasoundTab::updateHifu);
    connect(m_applyMedium, &QPushButton::clicked, this,
            &UltrasoundTab::applyMediumToMaterial);
    connect(project, &Project::loaded, this, &UltrasoundTab::refresh);
    connect(project, &Project::materialsEdited, this,
            &UltrasoundTab::refreshMaterials);
    // どの設定を変えても、古い結果は消す
    for (QLineEdit *e : body->findChildren<QLineEdit *>())
        if (!m_imagePanel->isAncestorOf(e)) connect(e, &QLineEdit::textChanged, this, &UltrasoundTab::clearResult);
    for (QCheckBox *c : body->findChildren<QCheckBox *>())
        if (!m_imagePanel->isAncestorOf(c)) connect(c, &QCheckBox::toggled, this, &UltrasoundTab::clearResult);
    connect(m_medTable, &QTableWidget::itemSelectionChanged, this, &UltrasoundTab::fillHeat);
    for (QCheckBox *c : { m_oCem43, m_oCavitation }) connect(c, &QCheckBox::toggled, this, &UltrasoundTab::syncInputs);
    for (QCheckBox *c : { m_oBmode, m_oSaft }) connect(c, &QCheckBox::toggled, this, &UltrasoundTab::syncImage);
    for (QComboBox *c : { m_arrayType, m_hifuType, m_probeType, m_ndtTarget })
        connect(c, &QComboBox::currentIndexChanged, this, &UltrasoundTab::syncInputs);
    connect(m_medTable, &QTableWidget::itemSelectionChanged, this, &UltrasoundTab::clearResult);
    connect(m_planeWave, &QCheckBox::toggled, this, &UltrasoundTab::syncInputs);
    for (QCheckBox *c : { m_powerLaw, m_nonlinear })
        connect(c, &QCheckBox::toggled, this, &UltrasoundTab::updateHifu);
    onAppChanged();
    registerInputs();
    refresh();
}

UltrasoundTab::~UltrasoundTab() = default;

// 用途 → 探触子と検査対象 → 媒質 → ほかの順に登録する (戻すときもこの順)。前のものを変えると、
// 媒質・非線形・熱の代表値が自動で入れ替わるので、保存した値はその後に入れる
void UltrasoundTab::registerInputs()
{
    using namespace ofd::acoustics::ultrasound;
    m_saved.reset(new SavedInputs([this] {
        QJsonObject &saved = m_p->acoustic().ultrasound;
        const QJsonObject now = m_saved->collect(saved);
        if (now == saved) return;
        saved = now;
        m_p->setModified(true);          // ほかの画面は使わないので touch() はしない
    }));
    SavedInputs &s = *m_saved;
    s.add("use", m_app, { "medical", "hifu", "ndt", "parametric" });
    s.add("ndt.probe", m_probeType, { "normal", "angle", "paut", "tofd" });
    s.add("ndt.target", m_ndtTarget, { "weld", "cfrp", "concrete", "pipe" });
    const auto medium = [this](int row) {
        return QString::fromLatin1(m_appIdx == 2 ? ndtMedium(row).id : bioMedium(row).id);
    };
    s.add("medium", [this, medium] { return QJsonValue(medium(std::max(0, m_medTable->currentRow()))); },
          [this, medium](const QJsonValue &v) {
              for (int i = 0; i < m_medTable->rowCount(); ++i)
                  if (medium(i) == v.toString()) { m_medTable->selectRow(i); return true; }
              return false;
          });
    connect(m_medTable, &QTableWidget::itemSelectionChanged, this, [this] { m_saved->edited("medium"); });
    s.add("heat.medium", [this] { return QJsonValue(m_heatId); },
          [this](const QJsonValue &v) { m_heatId = v.toString(); return v.isString(); });
    s.add("heat.on_s", m_heatOn);
    s.add("heat.duty_pct", m_heatDuty);
    s.add("heat.off_s", m_heatOff);
    s.add("heat.conductivity", m_heatK);
    s.add("heat.capacity", m_heatC);
    s.add("heat.perfusion", m_heatFlow);
    s.add("heat.dose_min", m_heatDose);
    s.add("heat.cavitation_MPa", m_cavP);
    s.add("heat.cavitation_spread_MPa", m_cavSigma);
    s.add("power_law", m_powerLaw);
    s.add("nonlinear", m_nonlinear);
    s.add("medical.array", m_arrayType, { "linear", "convex", "phased", "matrix" });
    s.add("medical.frequency_MHz", m_centerFreq);
    s.add("medical.pressure_MPa", m_pressure);
    s.add("medical.power_mW", m_txPower);
    s.add("array.elements", m_elements);
    s.add("array.pitch_mm", m_pitch);
    s.add("array.radius_mm", m_radius);
    s.add("array.bandwidth_pct", m_bandwidth);
    s.add("array.focus_mm", m_focusDepth);
    s.add("hifu.type", m_hifuType, { "bowl", "array" });
    s.add("hifu.frequency_MHz", m_hifuFreq);
    s.add("hifu.power_W", m_hifuPower);
    s.add("hifu.aperture_mm", m_hifuAperture);
    s.add("hifu.radius_mm", m_hifuFocal);
    s.add("ndt.frequency_MHz", m_ndtFreq);
    s.add("ndt.diameter_mm", m_ndtD);
    s.add("ndt.hole_mm", m_ndtFbh);
    s.add("ndt.hole_depth_mm", m_ndtDepth);
    s.add("ndt.thickness_mm", m_ndtT);
    s.add("ndt.wedge_mps", m_ndtCw);
    s.add("ndt.separation_mm", m_ndtPcs);
    s.add("ndt.cycles", m_ndtCycles);
    s.add("parametric.primary_kHz", m_primFreq);
    s.add("parametric.difference_kHz", m_diffFreq);
    s.add("parametric.diameter_mm", m_sonarD);
    s.add("parametric.level_dB", m_sonarSpl);
    s.add("parametric.distance_m", m_sonarR);
    s.add("beam.transmit_focus", m_txFocus);
    s.add("beam.receive_focus", m_rxFocus);
    s.add("beam.apodization", m_apod);
    s.add("beam.plane_waves", m_planeWave);
    s.add("beam.steer_deg", m_steerAngle);
    s.add("beam.plane_wave_count", m_pwCount);
    s.add("beam.plane_wave_deg", m_pwAngle);
    s.add("output.beam", m_oBeam);
    s.add("output.psf", m_oPsf);
    s.add("output.b_mode", m_oBmode);
    s.add("output.mi_ti", m_oMiTi);
    s.add("output.ispta", m_oIspta);
    s.add("output.cem43", m_oCem43);
    s.add("output.cavitation", m_oCavitation);
    s.add("output.scan", m_oScan);
    s.add("output.dac", m_oDac);
    s.add("output.saft", m_oSaft);
    s.add("output.conversion", m_oDiffEff);
    s.add("output.pattern", m_oBeamPattern);
    m_imagePanel->addInputs(s);
}

void UltrasoundTab::refresh()
{
    refreshMaterials();
    m_saved->restore(m_p->acoustic().ultrasound);
}

void UltrasoundTab::onAppChanged()
{
    const bool ndt  = (m_appIdx == 2);
    const bool hifu = (m_appIdx == 1);
    // 見えていないページの高さは取らない
    for (QStackedWidget *s : { m_transStack, m_outStack }) {
        for (int i = 0; i < s->count(); ++i)
            s->widget(i)->setSizePolicy(QSizePolicy::Preferred,
                                        i == m_appIdx ? QSizePolicy::Preferred : QSizePolicy::Ignored);
        s->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
        s->adjustSize();
    }
    m_transStack->setCurrentIndex(m_appIdx);
    m_focusSection->setVisible(hifu);   // 焦点音場の実計算は HIFU のみ
    m_outStack->setCurrentIndex(m_appIdx);
    fillMediumTable(ndt);
    // mock: <Check label="非線形 (B/A)" checked={app==="hifu"} />
    m_nonlinear->setChecked(hifu);
    m_nonlinear->setEnabled(hifu);     // 効くのは焦点音場の非線形の指標だけ
    fillHeat();
    syncInputs();
    updateHifu();      // 媒質が変わったので焦点音場を再計算
}

// 文献値データベース (src/acoustics/core/FocusedField) を表示する。
// Z = ρc は表の値からの計算値。B/A が不明な材料は「—」。
void UltrasoundTab::fillMediumTable(bool ndt)
{
    using namespace ofd::acoustics::ultrasound;
    const int n = ndt ? ndtMediumCount() : bioMediumCount();
    m_medTable->clearContents();
    m_medTable->setRowCount(n);
    for (int i = 0; i < n; ++i) {
        const MediumEntry &e = ndt ? ndtMedium(i) : bioMedium(i);
        const Medium &m = e.medium;
        m_medTable->setItem(i, 0, textItem(I18n::tr(mediumLabelKey(e.id, ndt))));
        m_medTable->setItem(i, 1, numItem(QString::number(m.c, 'g', 5)));
        m_medTable->setItem(i, 2, numItem(QString::number(m.rho, 'g', 5)));
        m_medTable->setItem(i, 3,
                            numItem(QString::number(m.alpha0_dBcmMHz, 'g', 3)));
        m_medTable->setItem(i, 4,
                            numItem(QString::number(m.alphaExponent, 'g', 3)));
        m_medTable->setItem(i, 5,
                            numItem(m.bOverA >= 0.0
                                        ? QString::number(m.bOverA, 'g', 3)
                                        : QString::fromUtf8("—")));
        m_medTable->setItem(i, 6,
                            numItem(QString::number(
                                acousticImpedance(m) * 1.0e-6, 'f', 2)));
    }
    if (m_medTable->currentRow() < 0 || m_medTable->currentRow() >= n)
        m_medTable->selectRow(0);
}

// ── 材料一覧の再構築 (Project::materials) ──────────────────────────────────
void UltrasoundTab::refreshMaterials()
{
    const QVector<Material> &mats = m_p->materials();
    const int keep = m_matTarget->currentIndex();
    m_matTarget->clear();
    for (int i = 0; i < mats.size(); ++i) {
        // 表示 ID は 0=真空 / 1=PEC の次から (MaterialTab と同じ流儀)
        const QString name = mats[i].name.isEmpty()
                                 ? QString::number(i + 2)
                                 : QString("%1: %2").arg(i + 2).arg(mats[i].name);
        m_matTarget->addItem(name);
    }
    const bool has = !mats.isEmpty();
    m_matTarget->setEnabled(has);
    m_applyMedium->setEnabled(has);
    if (has && keep >= 0 && keep < mats.size())
        m_matTarget->setCurrentIndex(keep);
    if (!has) m_applyStatus->setText(I18n::tr("us_apply_none"));
}

// ── 選択した媒質 (文献値) を Project の材料 (ρ, c) へ反映 ──────────────────
void UltrasoundTab::applyMediumToMaterial()
{
    QVector<Material> &mats = m_p->materials();
    const int mi = m_matTarget->currentIndex();
    if (mi < 0 || mi >= mats.size()) {
        m_applyStatus->setText(I18n::tr("us_apply_none"));
        return;
    }
    const ofd::acoustics::ultrasound::Medium med = currentMedium();
    mats[mi].rho = med.rho;
    mats[mi].soundSpeed = med.c;
    m_p->touch();
    emit m_p->materialsEdited();
    m_applyStatus->setText(I18n::tr("us_apply_done")
                               .arg(m_matTarget->currentText())
                               .arg(QString::number(med.rho, 'g', 5))
                               .arg(QString::number(med.c, 'g', 5)));
}

// ── 医療イメージング / medical ──────────────────────────────────────────────
QWidget *UltrasoundTab::buildMedicalTrans()
{
    auto *page = new QWidget;
    auto *fl = new QFormLayout(page);
    fl->setContentsMargins(0, 0, 0, 0);

    m_arrayType = makeSeg({ I18n::tr("us_arr_linear"), I18n::tr("us_arr_convex"),
                            I18n::tr("us_arr_phased"),
                            I18n::tr("us_arr_matrix") }, 0, page);
    fl->addRow(I18n::tr("us_array_type"), m_arrayType);
    m_centerFreq = numEdit("5.0", page);
    fl->addRow(I18n::tr("us_center_freq"), unitRow(m_centerFreq, "MHz", page));
    m_pressure = numEdit("2.0", page);
    fl->addRow(I18n::tr("us_pressure"), unitRow(m_pressure, "MPa", page));
    m_txPower = numEdit("50", page);
    fl->addRow(I18n::tr("us_tx_power"), unitRow(m_txPower, "mW", page));
    return page;
}

// アレイの寸法 (医療と NDT の PAUT で共用)
QWidget *UltrasoundTab::buildArrayBox()
{
    m_arrayBox = new QWidget;
    auto *fl = new QFormLayout(m_arrayBox);
    fl->setContentsMargins(0, 0, 0, 0);
    m_elements = numEdit("64", m_arrayBox);
    fl->addRow(I18n::tr("us_elements"), m_elements);
    m_pitch = numEdit("0.30", m_arrayBox);
    fl->addRow(I18n::tr("us_pitch"), unitRow(m_pitch, "mm", m_arrayBox));
    m_radius = numEdit("60", m_arrayBox);
    fl->addRow(I18n::tr("us_radius"), unitRow(m_radius, "mm", m_arrayBox));
    m_bandwidth = numEdit("70", m_arrayBox);
    fl->addRow(I18n::tr("us_bandwidth"), unitRow(m_bandwidth, "%", m_arrayBox));
    m_focusDepth = numEdit("40", m_arrayBox);
    fl->addRow(I18n::tr("us_focus_depth"), unitRow(m_focusDepth, "mm", m_arrayBox));
    return m_arrayBox;
}

// ── HIFU治療 / hifu ─────────────────────────────────────────────────────────
QWidget *UltrasoundTab::buildHifuTrans()
{
    auto *page = new QWidget;
    auto *fl = new QFormLayout(page);
    fl->setContentsMargins(0, 0, 0, 0);

    m_hifuType = makeSeg({ I18n::tr("us_hifu_bowl"), I18n::tr("us_hifu_array") },
                         0, page);
    fl->addRow(I18n::tr("us_hifu_type"), m_hifuType);
    m_hifuFreq = numEdit("1.0", page);
    fl->addRow(I18n::tr("us_freq"), unitRow(m_hifuFreq, "MHz", page));
    m_hifuPower = numEdit("150", page);
    fl->addRow(I18n::tr("us_power"), unitRow(m_hifuPower, "W", page));
    // 焦点音場の計算に必要な開口寸法 (既定は代表的な単一素子 HIFU トランスデューサ)
    m_hifuAperture = numEdit("64", page);
    fl->addRow(I18n::tr("us_aperture"), unitRow(m_hifuAperture, "mm", page));
    m_hifuFocal = numEdit("62.6", page);
    fl->addRow(I18n::tr("us_focal_len"), unitRow(m_hifuFocal, "mm", page));

    for (QLineEdit *e : { m_hifuFreq, m_hifuPower, m_hifuAperture, m_hifuFocal })
        connect(e, &QLineEdit::textChanged, this, &UltrasoundTab::updateHifu);
    return page;
}

// ── 焦点音場 (実計算) — HIFU のときだけ表示する独立セクション ──────────────
// 計算実体は src/acoustics/core/FocusedField (O'Neil 1949 の閉形式)。
QWidget *UltrasoundTab::buildFocusSection(QWidget *parent)
{
    auto *s = new SectionBox(I18n::tr("us_focus_section"), parent);

    m_hifuMedium = makeMono(QString::fromUtf8("—"), s);
    s->form()->addRow(I18n::tr("us_med_used"), m_hifuMedium);

    m_hifuPressure = makeMono(QString::fromUtf8("—"), s);
    auto *h = new QHBoxLayout();
    h->addWidget(m_hifuPressure);
    m_hifuRegime = makeBadge(I18n::tr("us_regime_unknown"), kWarn, s);
    h->addWidget(m_hifuRegime);
    h->addStretch(1);
    s->form()->addRow(I18n::tr("us_focal_p"), h);

    m_hifuIntensity = makeMono(QString::fromUtf8("—"), s);
    s->form()->addRow(I18n::tr("us_focal_i"), m_hifuIntensity);
    m_hifuGain = makeMono(QString::fromUtf8("—"), s);
    s->form()->addRow(I18n::tr("us_focal_gain"), m_hifuGain);
    m_hifuAtten = makeMono(QString::fromUtf8("—"), s);
    s->form()->addRow(I18n::tr("us_atten"), m_hifuAtten);
    m_hifuBeamWidth = makeMono(QString::fromUtf8("—"), s);
    s->form()->addRow(I18n::tr("us_beamw"), m_hifuBeamWidth);
    m_hifuMi = makeMono(QString::fromUtf8("—"), s);
    s->form()->addRow(I18n::tr("us_mi"), m_hifuMi);
    m_hifuShock = makeMono(QString::fromUtf8("—"), s);
    s->form()->addRow(I18n::tr("us_shock"), m_hifuShock);
    m_hifuGoldberg = makeMono(QString::fromUtf8("—"), s);
    s->form()->addRow(I18n::tr("us_goldberg"), m_hifuGoldberg);

    m_hifuNote = makeHint(I18n::tr("us_hifu_note"), s);
    m_hifuNote->setStyleSheet("font-size:11px; color:palette(mid);");
    s->vbox()->addWidget(m_hifuNote);
    return s;
}

// ── HIFU: 加熱の条件と組織の熱の値 ──────────────────────────────────────────
QWidget *UltrasoundTab::buildHeatSection(QWidget *parent)
{
    auto *s = new SectionBox(I18n::tr("us_heat_section"), parent);
    const auto row = [s](QLineEdit *&e, const char *name, const char *value, const QString &unit) {
        e = numEdit(value, s);
        e->setObjectName(name);
        s->form()->addRow(I18n::tr(name), unitRow(e, unit, s));
    };
    row(m_heatOn, "us_heat_on", "1", "s");
    row(m_heatDuty, "us_heat_duty", "100", "%");
    row(m_heatOff, "us_heat_off", "20", "s");
    row(m_heatK, "us_heat_k", "0.49", "W/(m·K)");
    row(m_heatC, "us_heat_c", "3421", "J/(kg·K)");
    row(m_heatFlow, "us_heat_flow", "37", "mL/min/kg");
    row(m_heatDose, "us_heat_dose", "240", I18n::tr("us_heat_min"));
    row(m_cavP, "us_cav_p", "28", "MPa");
    row(m_cavSigma, "us_cav_s", "1", "MPa");
    s->vbox()->addWidget(makeHint(I18n::tr("us_heat_note"), s));
    return s;
}

void UltrasoundTab::fillHeat()
{
    using namespace ofd::acoustics::ultrasound;
    if (m_appIdx != 1 || !m_heatK || m_medTable->currentRow() < 0) return;
    const QString id = QString::fromLatin1(bioMedium(m_medTable->currentRow()).id);
    if (id == m_heatId) return;    // 同じ媒質のままなら、書き換えた値を残す
    m_heatId = id;
    const HeatValues v = typicalHeat(id.toLatin1().constData());
    m_heatK->setText(QString::number(v.conductivity));
    m_heatC->setText(QString::number(v.heat));
    m_heatFlow->setText(QString::number(v.flow_mLminkg));
    m_cavP->setText(id == QLatin1String("fat") ? QStringLiteral("15.4") : QStringLiteral("28"));
}

// 媒質表で選択されている行の物性 (文献値データベース) を返す。
ofd::acoustics::ultrasound::Medium UltrasoundTab::currentMedium() const
{
    using namespace ofd::acoustics::ultrasound;
    const bool ndt = (m_appIdx == 2);
    const int n = ndt ? ndtMediumCount() : bioMediumCount();
    int row = 0;
    if (m_medTable && m_medTable->currentRow() >= 0)
        row = m_medTable->currentRow();
    if (row >= n) row = 0;
    Medium m = ndt ? ndtMedium(row).medium : bioMedium(row).medium;
    if (m_powerLaw && !m_powerLaw->isChecked()) m.alpha0_dBcmMHz = 0.0;
    return m;
}

// ── HIFU: 焦点音場の実計算 (入力 → O'Neil の閉形式 + MI / Gol'dberg 数) ─────
void UltrasoundTab::updateHifu()
{
    using namespace ofd::acoustics::ultrasound;
    if (!m_hifuPressure) return;

    bool okF = false, okW = false, okA = false, okR = false;
    const double fMHz  = m_hifuFreq->text().trimmed().toDouble(&okF);
    const double powerW = m_hifuPower->text().trimmed().toDouble(&okW);
    const double apMm  = m_hifuAperture->text().trimmed().toDouble(&okA);
    const double rMm   = m_hifuFocal->text().trimmed().toDouble(&okR);

    const Medium med = currentMedium();
    const bool ndt = (m_appIdx == 2);
    const int row = (m_medTable && m_medTable->currentRow() >= 0)
                        ? m_medTable->currentRow() : 0;
    const char *id = ndt ? ndtMedium(row).id : bioMedium(row).id;
    m_hifuMedium->setText(I18n::tr(mediumLabelKey(id, ndt)));

    FocusedSource src;
    src.frequency_Hz = fMHz * 1.0e6;
    src.power_W = powerW;
    src.apertureRadius_m = 0.5 * apMm * 1.0e-3;
    src.focalLength_m = rMm * 1.0e-3;

    const QString dash = QString::fromUtf8("—");
    FocusedFieldResult r;
    if (okF && okW && okA && okR)
        r = evaluateFocus(src, med);
    if (!r.valid) {
        for (QLabel *l : { m_hifuPressure, m_hifuIntensity, m_hifuGain,
                           m_hifuAtten, m_hifuBeamWidth, m_hifuMi,
                           m_hifuShock, m_hifuGoldberg })
            l->setText(dash);
        m_hifuPressure->setText(I18n::tr("us_hifu_bad"));
        m_hifuRegime->setText(I18n::tr("us_regime_unknown"));
        return;
    }

    m_hifuPressure->setText(QString::fromUtf8("%1 MPa")
        .arg(QString::number(r.focalPressure_Pa * 1.0e-6, 'f', 2)));
    m_hifuIntensity->setText(QString::fromUtf8("%1 W/cm²  (%2 MW/m²)")
        .arg(QString::number(r.focalIntensity_Wm2 * 1.0e-4, 'f', 0))
        .arg(QString::number(r.focalIntensity_Wm2 * 1.0e-6, 'f', 2)));
    m_hifuGain->setText(QString::number(r.pressureGain, 'f', 1));
    m_hifuAtten->setText(QString::fromUtf8("%1 dB")
        .arg(QString::number(r.attenuation_dB, 'f', 2)));
    m_hifuBeamWidth->setText(QString::fromUtf8("%1 mm  (F# = %2)")
        .arg(QString::number(r.beamWidth6dB_m * 1.0e3, 'f', 2))
        .arg(QString::number(r.fNumber, 'f', 2)));
    m_hifuMi->setText(QString::number(r.mechanicalIndex, 'f', 2));

    if (r.nonlinearValid && m_nonlinear->isChecked()) {
        m_hifuShock->setText(QString::fromUtf8("%1 mm")
            .arg(QString::number(r.shockDistance_m * 1.0e3, 'f', 2)));
        m_hifuGoldberg->setText(r.goldberg < 0.0
            ? QString::fromUtf8("∞")
            : QString::number(r.goldberg, 'g', 3));
        const char *key = (r.regime == RegimeShock)        ? "us_regime_shock"
                          : (r.regime == RegimeTransitional) ? "us_regime_trans"
                                                             : "us_regime_lin";
        m_hifuRegime->setText(I18n::tr(key));
    } else {
        m_hifuShock->setText(dash);
        m_hifuGoldberg->setText(dash);
        m_hifuRegime->setText(I18n::tr("us_regime_unknown"));
    }
}

// ── NDT非破壊検査 / ndt ─────────────────────────────────────────────────────
QWidget *UltrasoundTab::buildNdtTrans()
{
    auto *page = new QWidget;
    auto *fl = new QFormLayout(page);
    fl->setContentsMargins(0, 0, 0, 0);

    m_probeType = makeSeg({ I18n::tr("us_probe_normal"),
                            I18n::tr("us_probe_angle"),
                            I18n::tr("us_probe_paut"), "TOFD" }, 1, page);
    fl->addRow(I18n::tr("us_probe"), m_probeType);
    m_ndtFreq = numEdit("5.0", page);
    fl->addRow(I18n::tr("us_freq"), unitRow(m_ndtFreq, "MHz", page));
    m_ndtTarget = makeSeg({ I18n::tr("us_tgt_weld"), I18n::tr("us_tgt_cfrp"),
                            I18n::tr("us_tgt_concrete"),
                            I18n::tr("us_tgt_pipe") }, 0, page);
    fl->addRow(I18n::tr("us_ndt_target"), m_ndtTarget);
    const auto row = [&](QLineEdit *&e, const char *value, const char *label, const QString &unit) {
        e = numEdit(value, page);
        auto *w = new QWidget(page);
        QHBoxLayout *h = unitRow(e, unit, w);
        h->setContentsMargins(0, 0, 0, 0);
        w->setLayout(h);
        fl->addRow(I18n::tr(label), w);
    };
    row(m_ndtD, "10", "us_ndt_d", "mm");
    row(m_ndtFbh, "3", "us_ndt_fbh", "mm");
    row(m_ndtDepth, "25", "us_ndt_hole", "mm");
    row(m_ndtT, "30", "us_ndt_t", "mm");
    row(m_ndtCw, "2730", "us_ndt_cw", "m/s");
    row(m_ndtPcs, "50", "us_ndt_pcs", "mm");
    row(m_ndtCycles, "2", "us_ndt_cycles", I18n::tr("us_ndt_cycles_u"));
    return page;
}

// ── パラメトリックアレイ / sonar ────────────────────────────────────────────
QWidget *UltrasoundTab::buildSonarTrans()
{
    auto *page = new QWidget;
    auto *fl = new QFormLayout(page);
    fl->setContentsMargins(0, 0, 0, 0);

    m_primFreq = numEdit("40", page);
    fl->addRow(I18n::tr("us_prim_freq"), unitRow(m_primFreq, "kHz", page));
    m_diffFreq = numEdit("2", page);
    fl->addRow(I18n::tr("us_diff_freq"),
               unitRow(m_diffFreq, I18n::tr("us_diff_u"), page));
    m_sonarD = numEdit("200", page);
    fl->addRow(I18n::tr("us_so_d"), unitRow(m_sonarD, "mm", page));
    m_sonarSpl = numEdit("115", page);
    fl->addRow(I18n::tr("us_so_spl"), unitRow(m_sonarSpl, "dB re 20 µPa", page));
    m_sonarR = numEdit("5", page);
    fl->addRow(I18n::tr("us_so_r"), unitRow(m_sonarR, "m", page));
    fl->addRow(makeHint(I18n::tr("us_so_air"), page));
    return page;
}

// ── 出力 (用途別) ───────────────────────────────────────────────────────────
QWidget *UltrasoundTab::buildMedicalOut()
{
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    m_oBeam  = makeCheck(I18n::tr("us_o_beam"),  true,  page);
    m_oPsf   = makeCheck(I18n::tr("us_o_psf"),   true,  page);
    m_oBmode = makeCheck(I18n::tr("us_o_bmode"), true,  page);
    m_oMiTi  = makeCheck(I18n::tr("us_o_miti"),  true,  page);
    v->addLayout(checkRow({ m_oBeam, m_oPsf }));
    v->addLayout(checkRow({ m_oBmode, m_oMiTi }));
    return page;
}

QWidget *UltrasoundTab::buildHifuOut()
{
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    m_oIspta      = makeCheck(I18n::tr("us_o_ispta"),      true,  page);
    m_oCem43      = makeCheck(I18n::tr("us_o_cem43"),      false, page);
    m_oCavitation = makeCheck(I18n::tr("us_o_cavitation"), false, page);
    v->addLayout(checkRow({ m_oIspta, m_oCem43 }));
    v->addLayout(checkRow({ m_oCavitation }));
    return page;
}

QWidget *UltrasoundTab::buildNdtOut()
{
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    m_oScan = makeCheck(I18n::tr("us_o_scan"), true,  page);
    m_oDac  = makeCheck(I18n::tr("us_o_dac"),  true,  page);
    m_oSaft = makeCheck(I18n::tr("us_o_saft"), true,  page);
    v->addLayout(checkRow({ m_oScan, m_oDac }));
    v->addLayout(checkRow({ m_oSaft }));
    return page;
}

QWidget *UltrasoundTab::buildSonarOut()
{
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    m_oDiffEff     = makeCheck(I18n::tr("us_o_diffeff"), true, page);
    m_oBeamPattern = makeCheck(I18n::tr("us_o_pattern"), true, page);
    v->addLayout(checkRow({ m_oDiffEff, m_oBeamPattern }));
    return page;
}

// ── ビーム計算 ──────────────────────────────────────────────────────────────

void UltrasoundTab::clearResult()
{
    if (!m_result || !m_imagePanel) return;
    clearBeam();
    m_imagePanel->clear();
}

// 画像の欄は、医療のアレイ (B モード) と NDT の PAUT (SAFT / TFM) で使う
void UltrasoundTab::syncImage()
{
    const bool paut = m_appIdx == 2 && m_probeType->currentIndex() == 2;
    m_imageSection->setVisible((m_appIdx == 0 && m_oBmode->isChecked()) || (paut && m_oSaft->isChecked()));
    m_imagePanel->setUse(paut, paut || m_arrayType->currentIndex() == 2);
}

void UltrasoundTab::clearBeam()
{
    m_result->setText(QStringLiteral("▸ ") + I18n::tr("us_stale"));
    for (QWidget *w : { static_cast<QWidget *>(m_plot), static_cast<QWidget *>(m_plot2),
                        static_cast<QWidget *>(m_psf), static_cast<QWidget *>(m_cscan) })
        w->hide();
}

// 用途と型式で、使う入力だけを見せる
void UltrasoundTab::syncInputs()
{
    const int probe = m_probeType->currentIndex();       // 0 垂直 1 斜角 2 PAUT 3 TOFD
    const bool ndt = m_appIdx == 2, array = m_appIdx == 0 || (ndt && probe == 2);
    m_arrayBox->setVisible(array);
    // 加熱の入力は、使う出力を選んだときだけ見せる
    const bool dose = m_oCem43->isChecked(), bubbles = m_oCavitation->isChecked();
    m_heatSection->setVisible(m_appIdx == 1 && (dose || bubbles));
    auto *hf = static_cast<SectionBox *>(m_heatSection)->form();
    for (int i = 0; i < hf->rowCount(); ++i) hf->setRowVisible(i, i < 7 ? dose : bubbles);
    m_bfSection->setVisible(array);
    auto *af = static_cast<QFormLayout *>(m_arrayBox->layout());
    af->setRowVisible(2, m_appIdx == 0 && m_arrayType->currentIndex() == 1);
    m_pwCount->setEnabled(m_planeWave->isChecked());
    m_pwAngle->setEnabled(m_planeWave->isChecked());
    m_txFocus->setEnabled(!m_planeWave->isChecked());

    auto *nf = static_cast<QFormLayout *>(m_ndtD->parentWidget()->parentWidget()->layout());
    const auto show = [nf](QLineEdit *e, bool on) { nf->setRowVisible(e->parentWidget(), on); };
    m_oDac->setEnabled(probe == 0);
    m_oScan->setEnabled(probe == 0);
    m_oSaft->setEnabled(probe == 2);
    show(m_ndtDepth, probe == 0);
    show(m_ndtD, probe == 0);
    show(m_ndtFbh, probe == 0);
    show(m_ndtT, probe != 2);
    show(m_ndtCw, probe == 1);
    show(m_ndtPcs, probe == 3);
    show(m_ndtCycles, probe == 0 || probe == 3);      // A スキャンの波の長さにも使う
    // 検査対象と探触子に合う媒質の行 (並びは FocusedField の ndtMedium)
    if (ndt && (sender() == m_probeType || sender() == m_ndtTarget || sender() == m_app)) {
        const char *id = m_ndtTarget->currentIndex() == 1 ? "cfrp"
                       : probe == 1 ? "steel_shear" : "steel_long";
        for (int i = 0; i < acoustics::ultrasound::ndtMediumCount(); ++i)
            if (qstrcmp(acoustics::ultrasound::ndtMedium(i).id, id) == 0) m_medTable->selectRow(i);
    }
    syncImage();
    clearResult();
}

void UltrasoundTab::computeBeam()
{
    using namespace ofd::acoustics::ultrasound;
    clearBeam();
    const Medium med = currentMedium();
    const QTableWidgetItem *cell = m_medTable->item(std::max(0, m_medTable->currentRow()), 0);
    const QString name = cell ? cell->text() : QString();
    const int probe = m_probeType->currentIndex();
    const auto num = [](double v, int digits = 2) { return QString::number(v, 'f', digits); };
    // 正の数だけを受ける
    bool ok = true;
    const auto val = [&ok](QLineEdit *e, double scale, bool positive = true) {
        bool one = false;
        const double v = e->text().trimmed().toDouble(&one);
        if (!one || !std::isfinite(v) || (positive && !(v > 0.0))) ok = false;
        return v * scale;
    };
    const auto db = [](double v) { return 20.0 * std::log10(std::max(v, 1e-10)); };
    const auto draw = [](MiniPlot *p, const QVector<QPointF> &pts, const char *x, const char *y) {
        MiniSeries s;
        s.pts = pts;
        p->clearYRange();
        p->setSeries({ s });
        p->setLabels(I18n::tr(x), I18n::tr(y));
        p->show();
    };

    // ── HIFU: 軸上の強度 ────────────────────────────────────────────────────
    if (m_appIdx == 1) {
        FocusedSource src;
        src.frequency_Hz = val(m_hifuFreq, 1e6);
        src.power_W = val(m_hifuPower, 1.0);
        src.apertureRadius_m = val(m_hifuAperture, 0.5e-3);
        src.focalLength_m = val(m_hifuFocal, 1e-3);
        const FocusedFieldResult r = evaluateFocus(src, med);
        if (!ok || !r.valid) { m_result->setText(I18n::tr("us_hifu_bad")); return; }
        const double a = attenuation_Np_per_m(med, src.frequency_Hz), R = src.focalLength_m;
        QVector<QPointF> pts;
        int top = 0;
        const int n = 1600;
        for (int i = 0; i <= n; ++i) {
            const double z = R * (0.2 + 1.6 * i / n);
            const double p = axialPressureAmplitude(src, med, r.surfaceVelocity_mps, z) * std::exp(-a * z);
            pts.append({ z * 1e3, p * p / (2.0 * med.rho * med.c) * 1e-4 });
            if (pts[i].y() > pts[top].y()) top = i;
        }
        int lo = top, hi = top;
        while (lo > 0 && pts[lo].y() > 0.25 * pts[top].y()) --lo;
        while (hi < n && pts[hi].y() > 0.25 * pts[top].y()) ++hi;
        m_result->setText(I18n::tr("us_r_hifu")
            .arg(num(pts[top].x(), 1), lo > 0 && hi < n ? num(pts[hi].x() - pts[lo].x(), 1)
                                                        : QStringLiteral("—"))
            + heatReport(src, med, r.nonlinearValid && r.regime == RegimeShock && m_nonlinear->isChecked()));
        if (m_oIspta->isChecked()) draw(m_plot, pts, "us_x_depth", "us_y_int");
        return;
    }

    // ── パラメトリックアレイ ────────────────────────────────────────────────
    if (m_appIdx == 3) {
        ParametricInput p;
        p.primary_Hz = val(m_primFreq, 1e3);
        p.difference_Hz = val(m_diffFreq, 1e3);
        const double d = val(m_sonarD, 1e-3), dist = val(m_sonarR, 1.0);
        p.area_m2 = 0.25 * 3.14159265358979 * d * d;
        p.pressure_Pa = 20e-6 * std::sqrt(2.0) * std::pow(10.0, val(m_sonarSpl, 1.0) / 20.0);
        p.alphaPrimary_NpPerM = acoustics::air::absorptionDbPerM(p.primary_Hz, 20, 50) / 8.685889638;
        p.alphaDifference_NpPerM = acoustics::air::absorptionDbPerM(p.difference_Hz, 20, 50) / 8.685889638;
        const ParametricResult r = parametricArray(p);
        if (!ok || !r.valid) { m_result->setText(I18n::tr("us_bad")); return; }
        const double level = db(r.pressureAt1m_Pa * std::exp(-p.alphaDifference_NpPerM * dist)
                                / dist / std::sqrt(2.0) / 20e-6);
        QString t = I18n::tr("us_r_sonar")
            .arg(num(p.difference_Hz * 1e-3, 2), num(dist, 1),
                 m_oDiffEff->isChecked() ? num(level, 1) : QStringLiteral("—"),
                 num(r.halfPowerHalfAngle_deg, 1), num(r.arrayLength_m, 2), num(r.rayleigh_m, 2));
        if (r.rayleigh_m < r.arrayLength_m) t += I18n::tr("us_r_sonar_spread");
        if (dist < r.arrayLength_m) t += I18n::tr("us_r_sonar_near");
        if (r.goldberg > 1.0) t += I18n::tr("us_r_sonar_sat").arg(num(r.goldberg, 1));
        m_result->setText(t + I18n::tr("us_r_sonar_note"));
        if (m_oBeamPattern->isChecked()) {
            QVector<QPointF> pts;
            for (int a = -90; a <= 90; ++a) pts.append({ double(a), db(parametricDirectivity(p, a)) });
            draw(m_plot, pts, "us_x_angle", "us_y_p");
        }
        return;
    }

    if (m_appIdx == 2 && m_ndtTarget->currentIndex() == 2) {
        m_result->setText(I18n::tr("us_bad_concrete"));
        return;
    }
    // ── NDT: 垂直・斜角・TOFD ──────────────────────────────────────────────
    if (m_appIdx == 2 && probe != 2) {
        const double f = val(m_ndtFreq, 1e6), T = val(m_ndtT, 1e-3), lam = med.c / f;
        if (probe == 0) {
            const double D = val(m_ndtD, 1e-3), h = val(m_ndtFbh, 1e-3), z = val(m_ndtDepth, 1e-3);
            if (!ok || !(D > lam) || h > 0.5 * D || z > T) { m_result->setText(I18n::tr("us_bad")); return; }
            const double N = pistonNearField(D, lam), a = attenuation_Np_per_m(med, f);
            QString t = I18n::tr(z < N ? "us_r_normal_near" : "us_r_normal")
                            .arg(name, num(lam * 1e3), num(N * 1e3, 1),
                                 num(pistonPulseEchoHalfAngle(D, lam), 1), num(z * 1e3, 1));
            if (z >= N) {
                t = t.arg(num(h * 1e3, 1), num(db(flatBottomHoleEcho(D, h, lam, a, z)), 1), num(T * 1e3, 1),
                          num(db(backWallEcho(D, lam, a, T)), 1));
                if (m_oScan->isChecked()) drawNormalScan(D, h, z, T, f, a, med.c);
            }
            m_result->setText(t + I18n::tr("us_r_normal_note"));
            if (m_oDac->isChecked()) {
                QVector<QPointF> pts;
                const double end = std::max(8.0 * N, 1.5 * T);
                for (int i = 0; i <= 200; ++i) {
                    const double z = N + (end - N) * i / 200;
                    pts.append({ z * 1e3, db(flatBottomHoleEcho(D, h, lam, a, z)) });
                }
                draw(m_plot, pts, "us_x_depth", "us_y_echo");
            }
        } else if (probe == 1) {
            const double cw = val(m_ndtCw, 1.0);
            if (!ok) { m_result->setText(I18n::tr("us_bad")); return; }
            QString t = I18n::tr("us_r_angle").arg(name, num(med.c, 0), num(T * 1e3, 1), num(cw, 0));
            // 鋼の横波では、第 1 臨界角より小さいくさびだと縦波も入る
            double cl = 0.0;
            if (qstrcmp(ndtMedium(std::max(0, m_medTable->currentRow())).id, "steel_shear") == 0)
                for (int i = 0; i < ndtMediumCount(); ++i)
                    if (qstrcmp(ndtMedium(i).id, "steel_long") == 0) cl = ndtMedium(i).medium.c;
            for (int deg : { 45, 60, 70 }) {
                const double w = wedgeAngle(deg, cw, med.c), q = deg * 3.14159265358979 / 180.0;
                if (w < 0.0) { t += I18n::tr("us_r_angle_none").arg(deg); continue; }
                t += I18n::tr("us_r_angle_row").arg(QString::number(deg), num(w, 1),
                        num(T / std::cos(q) * 1e3, 1), num(T * std::tan(q) * 1e3, 1));
                if (cl > 0.0 && std::sin(w * 3.14159265358979 / 180.0) * cl < cw)
                    t += I18n::tr("us_r_angle_both");
            }
            m_result->setText(t);
        } else {
            const double pcs = val(m_ndtPcs, 1e-3), pulse = val(m_ndtCycles, 1.0) / f;
            if (!ok) { m_result->setText(I18n::tr("us_bad")); return; }
            m_result->setText(I18n::tr("us_r_tofd")
                .arg(name, num(med.c, 0), num(T * 1e3, 1), num(pcs * 1e3, 1),
                     num(tofdTime(pcs, 0.0, med.c) * 1e6), num(tofdTime(pcs, T, med.c) * 1e6),
                     num(tofdDeadZone(pcs, pulse, med.c) * 1e3, 1), num(pulse * 1e6))
                + I18n::tr("us_r_tofd_note"));
            QVector<QPointF> pts;
            for (int i = 0; i <= 100; ++i)
                pts.append({ tofdTime(pcs, T * i / 100, med.c) * 1e6, T * i / 100 * 1e3 });
            draw(m_plot, pts, "us_x_time", "us_x_depth");
        }
        return;
    }

    // ── アレイの送受信ビーム (医療 / PAUT) ──────────────────────────────────
    const bool medical = m_appIdx == 0;
    ArrayBeamInput in;
    const QString error = arrayInput(&in);
    if (!error.isEmpty()) { m_result->setText(error); return; }
    const double pressure = medical ? val(m_pressure, 1e6) : 0.0, power = medical ? val(m_txPower, 1e-3) : 0.0;
    if (!ok && m_oMiTi->isChecked()) { m_result->setText(I18n::tr("us_bad")); return; }
    const ArrayBeam beam(in);

    const double F = in.focus_m, lam = beam.wavelength_m();
    const double lateral = beam.lateralWidth(F), axial = beam.axialWidth(F);
    double fx, fz;
    beam.point(F, 0.0, &fx, &fz);
    const EchoEnvelope centre = beam.echo(F, fx, fz);
    const BeamPattern pat = beamPattern(beam, F);
    const auto width = [&](double w) { return w > 0.0 ? num(w * 1e3) : QStringLiteral("—"); };
    QString t = I18n::tr("us_r_array")
        .arg(name, num(med.c, 0), num(lam * 1e3), num(beam.aperture_m() * 1e3, 1), num(in.pitch_m / lam),
             num(F * 1e3, 1), width(lateral), width(axial), num(centre.centroid_Hz * 1e-6));
    if (pat.hasSidelobe && pat.sidelobe_dB > -60.0)
        t += I18n::tr("us_r_side").arg(num(pat.sidelobe_dB, 0), num(pat.sidelobeAngle_deg, 0));
    const std::vector<double> gl = beam.gratingAngles();
    if (!gl.empty()) {
        QStringList a;
        for (double g : gl) a << num(g, 0);
        t += I18n::tr("us_r_grating")
                 .arg(a.join(QStringLiteral("°, ")),
                      num(std::floor(1e5 * lam / (1.0 + std::fabs(std::sin(in.steer_deg * 3.14159265358979 / 180.0))))
                          * 1e-2, 2));
    }
    if (medical && m_oMiTi->isChecked())
        t += I18n::tr("us_r_miti").arg(num(mechanicalIndex(pressure, in.frequency_Hz, F)),
                                      num(softTissueThermalIndex(power, beam.aperture_m(), in.frequency_Hz)));
    t += I18n::tr("us_r_array_note");
    if (!medical) t += I18n::tr("us_r_paut");
    m_result->setText(t);

    if (!medical || m_oBeam->isChecked()) {
        QVector<QPointF> p1, p2;
        for (size_t i = 0; i < pat.angle_deg.size(); ++i)
            p1.append({ pat.angle_deg[i], std::max(-80.0, pat.level_dB[i]) });
        draw(m_plot, p1, "us_x_angle", "us_y_echo");
        for (int i = 0; i <= 28; ++i) {
            const double z = F * (0.25 + 1.75 * i / 28), w = beam.lateralWidth(z);
            if (w > 0.0) p2.append({ z * 1e3, w * 1e3 });
        }
        draw(m_plot2, p2, "us_x_depth", "us_y_width");
    }
    if ((!medical || m_oPsf->isChecked()) && lateral > 0.0 && axial > 0.0) {
        const int cols = 81, rows = 81;
        const double sx = 4.0 * lateral, dz = 4.0 * axial, z0 = centre.peakDepth_m;
        QVector<double> cells(cols * rows, 0.0);
        for (int c = 0; c < cols; ++c) {
            double x, z;
            beam.point(F, sx * (2.0 * c / (cols - 1) - 1.0), &x, &z);
            const EchoEnvelope e = beam.echo(F, x, z);
            for (int r = 0; r < rows; ++r) {
                const double at = (z0 + dz * (2.0 * r / (rows - 1) - 1.0) - e.depth0_m) / e.step_m;
                if (!(at >= 0.0) || at + 1.0 >= double(e.amp.size())) continue;
                const size_t i = size_t(at);
                const double v = e.amp[i] + (at - i) * (e.amp[i + 1] - e.amp[i]);
                cells[r * cols + c] = std::max(0.0, std::min(1.0, 1.0 + db(v / centre.peak) / 60.0));
            }
        }
        m_psf->setData(cells, cols, rows);
        m_psf->setTitle(I18n::tr("us_psf_title").arg(num(sx * 1e3), num((z0 - dz) * 1e3), num((z0 + dz) * 1e3)));
        m_psf->setLegend(I18n::tr("us_psf_env"), "dB", "0", QStringLiteral("−60"));
        m_psf->show();
    }
}

QString UltrasoundTab::heatReport(const ofd::acoustics::ultrasound::FocusedSource &src,
                                  const ofd::acoustics::ultrasound::Medium &med, bool shock)
{
    using namespace ofd::acoustics::ultrasound;
    const auto num = [](double v, int d) { return QString::number(v, 'f', d); };
    const auto val = [](QLineEdit *e) {
        bool ok = false;
        const double v = e->text().trimmed().toDouble(&ok);
        return ok ? v : std::nan("");
    };
    QString t;
    if (m_oCem43->isChecked()) {
        Sonication s;
        s.source = src;
        s.medium = med;
        s.on_s = val(m_heatOn);
        s.duty = 0.01 * val(m_heatDuty);
        s.off_s = val(m_heatOff);
        s.conductivity = val(m_heatK);
        s.heat = val(m_heatC);
        s.flow_mLminkg = val(m_heatFlow);
        s.dose_min = val(m_heatDose);
        clearVectorState();        // 描画のあとの状態のままだと、下の計算が数倍遅くなる (Worker.h)
        const SonicationResult r = sonicate(s);
        if (!r.ok) t += I18n::tr("us_heat_bad");
        else {
            const double most = *std::max_element(r.dose.begin(), r.dose.end());
            t += I18n::tr("us_r_heat").arg(num(r.hottestZ_m * 1e3, 1), num(r.hottest_C, 1));
            if (r.lesionLength_m > 0.0)
                t += I18n::tr("us_r_lesion").arg(num(s.dose_min, 0), num(r.lesionLength_m * 1e3, 1),
                                                num(r.lesionWidth_m * 1e3, 1), num(r.lesionVolume_m3 * 1e9, 1));
            else t += I18n::tr("us_r_no_lesion").arg(num(s.dose_min, 0), QString::number(most, 'g', 2));
            if (r.lesionCut) t += I18n::tr("us_r_heat_cut");
            if (m_heatId == QLatin1String("water")) t += I18n::tr("us_r_heat_water");
            else if (r.hottestZ_m < 0.5 * src.focalLength_m) t += I18n::tr("us_r_heat_near");
            if (r.hottest_C >= 100.0) t += I18n::tr("us_r_boil");
            if (shock) t += I18n::tr("us_r_heat_shock");
            t += I18n::tr("us_r_heat_note");

            MiniSeries line;
            for (std::size_t i = 0; i < r.time.size(); ++i) line.pts.append({ r.time[i], r.focus_C[i] });
            line.label = I18n::tr("us_heat_line");
            m_plot2->clearYRange();
            m_plot2->setSeries({ line });
            m_plot2->setLabels(I18n::tr("us_x_time"), I18n::tr("us_y_temp"));
            m_plot2->show();

            // 線量の図: 範囲 (無ければ焦点) のまわり。しきい値の 1 万分の 1 までを段階に分ける
            const FocusedFieldResult f = evaluateFocus(src, med);
            const bool any = r.lesionLength_m > 0.0;
            const double long0 = any ? r.lesionLength_m : 7.0 * med.c / src.frequency_Hz * f.fNumber * f.fNumber;
            const double wide0 = any ? r.lesionWidth_m : f.beamWidth6dB_m;
            const double mid = any ? r.lesionZ0_m + 0.5 * long0 : r.hottestZ_m;
            const double z0 = std::max(r.grid.z.front(), mid - 1.2 * long0), z1 = std::min(r.grid.z.back(), mid + 1.2 * long0);
            const double side = std::min(1.5 * wide0, r.grid.r.back());
            const int cols = 240, rows = 81;
            QVector<double> map(cols * rows);
            // セルの中心の間を、線量の対数で補間する (端の外は端のセルの値)
            struct Spot { std::size_t i; double f; };
            const auto spot = [](const std::vector<double> &edge, double v) {
                const std::size_t n = edge.size() - 1;
                std::size_t i = 0;
                while (i + 2 < n && 0.5 * (edge[i + 1] + edge[i + 2]) < v) ++i;
                const double c0 = 0.5 * (edge[i] + edge[i + 1]), c1 = 0.5 * (edge[i + 1] + edge[i + 2]);
                return Spot{ i, std::max(0.0, std::min(1.0, (v - c0) / (c1 - c0))) };
            };
            std::vector<Spot> across(cols);
            for (int c = 0; c < cols; ++c) across[std::size_t(c)] = spot(r.grid.z, z0 + (z1 - z0) * c / (cols - 1));
            const auto level = [&](std::size_t i, std::size_t k) {
                return std::log10(std::max(r.dose[r.grid.at(i, k)] / s.dose_min, 1e-30));
            };
            for (int j = 0; j < rows; ++j) {
                const Spot q = spot(r.grid.r, std::fabs(side * (2.0 * j / (rows - 1) - 1.0)));
                for (int c = 0; c < cols; ++c) {
                    const Spot w = across[std::size_t(c)];
                    const double d = (1.0 - q.f) * ((1.0 - w.f) * level(q.i, w.i) + w.f * level(q.i, w.i + 1))
                                   + q.f * ((1.0 - w.f) * level(q.i + 1, w.i) + w.f * level(q.i + 1, w.i + 1));
                    map[j * cols + c] = d >= 0.0 ? 1.0 : std::max(0.0, 0.8 * (1.0 + d / 4.0));
                }
            }
            m_psf->setData(map, cols, rows);
            m_psf->setTitle(I18n::tr("us_dose_title").arg(num(z0 * 1e3, 1), num(z1 * 1e3, 1), num(side * 1e3, 1)));
            m_psf->setLegend(I18n::tr("us_dose_legend"), I18n::tr("us_dose_unit"),
                             I18n::tr("us_dose_top").arg(QString::number(s.dose_min, 'g', 4)),
                             QString::number(1e-4 * s.dose_min, 'g', 2));
            m_psf->show();
        }
    }
    if (m_oCavitation->isChecked()) {
        const double limit = val(m_cavP) * 1e6, spread = val(m_cavSigma) * 1e6;
        if (!(limit > 0.0) || !(spread >= 0.0)) return t + QLatin1Char('\n') + I18n::tr("us_bad");
        const FieldExtent e = fieldExtent(src, med, limit);
        const double p = 100.0 * cavitationProbability(e.peak_Pa, limit, spread);
        t += I18n::tr("us_r_cav").arg(p > 0.0 && p < 0.1 ? I18n::tr("us_r_cav_few") : num(p, 1) + QStringLiteral(" %"),
                                      num(e.peak_Pa * 1e-6, 1),
                                      num(limit * 1e-6, 1));
        if (e.length_m > 0.0)
            t += I18n::tr("us_r_cav_size").arg(num(e.length_m * 1e3, 2), num(e.width_m * 1e3, 2));
        t += I18n::tr("us_r_cav_note");
    }
    return t;
}

QString UltrasoundTab::arrayInput(ofd::acoustics::ultrasound::ArrayBeamInput *out) const
{
    using namespace ofd::acoustics::ultrasound;
    const bool medical = m_appIdx == 0;
    if (medical && m_arrayType->currentIndex() == 3) return I18n::tr("us_bad_matrix");
    if (!medical && m_ndtTarget->currentIndex() == 2) return I18n::tr("us_bad_concrete");
    bool ok = true;
    const auto val = [&ok](QLineEdit *e, double scale, bool positive = true) {
        bool one = false;
        const double v = e->text().trimmed().toDouble(&one);
        if (!one || !std::isfinite(v) || (positive && !(v > 0.0))) ok = false;
        return v * scale;
    };
    ArrayBeamInput in;
    const double n = val(m_elements, 1.0);
    in.elements = n >= 2 && n <= 1024 ? int(n) : 0;
    in.pitch_m = val(m_pitch, 1e-3);
    if (medical && m_arrayType->currentIndex() == 1) in.radius_m = val(m_radius, 1e-3);
    in.frequency_Hz = val(medical ? m_centerFreq : m_ndtFreq, 1e6);
    in.bandwidth = val(m_bandwidth, 0.01);
    in.focus_m = val(m_focusDepth, 1e-3);
    in.steer_deg = val(m_steerAngle, 1.0, false);
    in.txFocus = m_txFocus->isChecked();
    in.rxDynamic = m_rxFocus->isChecked();
    in.hanning = m_apod->isChecked();
    if (m_planeWave->isChecked()) {
        const double count = val(m_pwCount, 1.0);
        in.planeWaves = count >= 2 && count <= 201 ? int(count) : -1;
        in.planeMax_deg = val(m_pwAngle, 1.0);
    }
    in.medium = currentMedium();
    if (!ok || !ArrayBeam(in).valid()) return I18n::tr("us_bad_array");
    *out = in;
    return QString();
}

// 垂直探触子の A / B / C スキャン: 平底穴と裏面のエコーを、探触子を動かしながら並べる
void UltrasoundTab::drawNormalScan(double D, double h, double z, double T, double f, double alpha, double c)
{
    using namespace ofd::acoustics::ultrasound;
    const double lam = c / f, wide = std::max(1.5 * D, 2.0 * z * std::tan(std::asin(std::min(0.9, 1.22 * lam / D))));
    const double wall = backWallEcho(D, lam, alpha, T), end = 1.15 * T, k = 4.0 * 3.14159265358979 / lam;
    // ガウス形の包絡線。長さ (−6 dB) は入力の周期の数
    const double cycles = m_ndtCycles->text().toDouble(), len = (cycles > 0.0 ? cycles : 2.0) * lam / 2.0;
    const double a = 4.0 * std::log(2.0) / (len * len);
    const auto echo = [&](double depth, double hole, double at) {
        const double u = depth - at, v = depth - T;
        return std::abs(std::polar(hole * std::exp(-a * u * u), k * at) + std::polar(wall * std::exp(-a * v * v), k * T));
    };
    const auto db = [](double v) { return 20.0 * std::log10(std::max(v, 1e-10)); };
    const double top = flatBottomHoleScan(D, h, lam, alpha, z, 0.0), peak = std::max(top, wall);

    MiniSeries s;
    for (int i = 0; i <= 800; ++i)
        s.pts.append({ end * i / 800 * 1e3, std::max(-80.0, db(echo(end * i / 800, top, z))) });
    s.label = I18n::tr("us_a_title");
    m_plot2->clearYRange();
    m_plot2->setSeries({ s });
    m_plot2->setLabels(I18n::tr("us_x_depth"), I18n::tr("us_y_echo"));
    m_plot2->show();

    const double range = 40.0;
    const auto shade = [range](double level) { return std::max(0.0, std::min(1.0, 1.0 + level / range)); };
    const int cols = 121, rows = 240;
    QVector<double> b(cols * rows);
    for (int i = 0; i < cols; ++i) {
        const double x = wide * (2.0 * i / (cols - 1) - 1.0), hole = flatBottomHoleScan(D, h, lam, alpha, z, std::fabs(x));
        for (int r = 0; r < rows; ++r) b[r * cols + i] = shade(db(echo(end * r / (rows - 1), hole, std::hypot(z, x)) / peak));
    }
    m_psf->setData(b, cols, rows);
    m_psf->setTitle(I18n::tr("us_b_title").arg(QString::number(wide * 1e3, 'f', 0), QString::number(end * 1e3, 'f', 0)));
    m_psf->setLegend(I18n::tr("us_psf_env"), "dB", "0", QString::fromUtf8("−%1").arg(range));
    m_psf->show();

    const int n = 81;
    QVector<double> along(256), map(n * n);
    for (int i = 0; i < along.size(); ++i)
        along[i] = flatBottomHoleScan(D, h, lam, alpha, z, 1.5 * wide * i / (along.size() - 1));
    for (int r = 0; r < n; ++r)
        for (int i = 0; i < n; ++i) {
            const double at = std::hypot(2.0 * i / (n - 1) - 1.0, 2.0 * r / (n - 1) - 1.0) / 1.5 * (along.size() - 1);
            const int j = std::min(int(along.size()) - 2, int(at));
            map[r * n + i] = shade(db((along[j] + (at - j) * (along[j + 1] - along[j])) / top));
        }
    m_cscan->setData(map, n, n);
    m_cscan->setTitle(I18n::tr("us_c_title").arg(QString::number(wide * 1e3, 'f', 0)));
    m_cscan->setLegend(I18n::tr("us_psf_env"), "dB", "0", QString::fromUtf8("−%1").arg(range));
    m_cscan->show();
}
