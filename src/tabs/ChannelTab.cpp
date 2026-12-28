// ChannelTab.cpp
#include "ChannelTab.h"
#include "FloorPlanPanel.h"
#include "TabHelpers.h"
#include "../core/Project.h"
#include "../em/RadioPropagation.h"
#include "../io/MeshImporter.h"
#include "../widgets/FieldHeatmap.h"
#include "../widgets/MiniPlot.h"
#include "../widgets/SectionBox.h"
#include "../I18n.h"

#include <algorithm>
#include <cmath>

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStringList>
#include <QTableWidget>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>

using namespace ofd;

// ── タブ固有語彙 (chn_) — file-local 登録 ───────────────────────────────────
namespace {
const bool s_i18n = [] {
    using ofd::I18n;
    // タブ名 (MainWindow 配線用)
    I18n::reg("t_channel", "📡 電波伝搬", "📡 Propagation");

    // 概要
    I18n::reg("chn_title", "電波伝搬・チャネル解析 / Propagation & channel",
              "Propagation & channel");
    I18n::reg("chn_hint",
              "屋内・市街地の電波カバレッジとチャネル特性。FDTDは近傍・小規模、"
              "レイトレースは広域を担当。",
              "Indoor and urban radio coverage plus channel characteristics. FDTD "
              "handles the near field and small scales, ray tracing the wide area.");
    I18n::reg("chn_env_indoor", "屋内 (オフィス/工場)", "Indoor (office / factory)");
    I18n::reg("chn_env_urban", "市街地", "Urban");
    I18n::reg("chn_env_vehicle", "車内・車車間", "In-vehicle / V2V");
    I18n::reg("chn_env_tunnel", "トンネル/地下", "Tunnel / underground");
    I18n::reg("chn_band", "周波数帯", "Frequency band");
    I18n::reg("chn_band_sub1", "< 1GHz", "< 1 GHz");
    I18n::reg("chn_band_sub6", "Sub-6 (3.5G)", "Sub-6 (3.5 G)");
    I18n::reg("chn_band_mmw", "ミリ波 (28/39G)", "mmWave (28 / 39 G)");
    I18n::reg("chn_band_thz", "サブTHz (100G+, 6G)", "Sub-THz (100 G+, 6G)");
    I18n::reg("chn_method", "解析手法", "Method");
    I18n::reg("chn_method_rt", "レイトレース (広域)", "Ray tracing (wide area)");
    I18n::reg("chn_method_fdtd", "FDTD (詳細・回折)",
              "FDTD (detailed, diffraction)");
    I18n::reg("chn_method_hybrid", "ハイブリッド", "Hybrid");

    // 環境モデル
    I18n::reg("chn_envm_section", "環境モデル / Environment", "Environment");
    I18n::reg("chn_layout", "間取り/地形", "Floor plan / terrain");
    I18n::reg("chn_browse", "📁 参照…", "📁 Browse…");
    I18n::reg("chn_envm_hint",
              "▸ 図面 (DXF) か 3D モデル (STL / OBJ / PLY / 3MF など) から壁を読みます。"
              "3D モデルは水平に切った断面を使います。IFC・OpenStreetMap は読めません。"
              "地形の起伏は扱いません",
              "▸ Reads walls from a drawing (DXF) or a 3D model (STL / OBJ / PLY / 3MF ...); "
              "3D models are cut horizontally. IFC and OpenStreetMap cannot be read, and "
              "terrain relief is not modelled");
    I18n::reg("chn_plan_filter", "図面・3D モデル (%1)", "Drawings and 3D models (%1)");
    I18n::reg("chn_file_none", "取り込んだファイル", "Imported file");
    I18n::reg("chn_material", "材料", "Materials");
    I18n::reg("chn_mat_db", "壁の材料の表を使う (ITU-R P.2040)",
              "Use the table of wall materials (ITU-R P.2040)");
    I18n::reg("chn_mat_db_tip",
              "コンクリート・石膏ボード・ガラスなどの誘電率と導電率から、反射と透過を周波数と"
              "角度ごとに計算します。外すと、壁 1 枚ごとに決まった損失を引きます",
              "Reflection and penetration follow from the permittivity and conductivity of concrete, "
              "plasterboard, glass and so on at each frequency and angle. When off, a fixed loss is taken "
              "per wall");
    I18n::reg("chn_why_scatter",
              "物の表面での散乱の強さは形と材質ごとの実測値が要り、同梱できる表がありません",
              "Scattering needs measured data for each object, and no table can be bundled");
    I18n::reg("chn_mat_scatter", "家具・人体の散乱",
              "Scattering from furniture and people");

    // 送受信
    I18n::reg("chn_txrx_section", "送受信 / TX-RX", "TX-RX");
    I18n::reg("chn_ap", "基地局/AP", "Base stations / APs");
    I18n::reg("chn_ap_unit", "台 · ", "units · ");
    I18n::reg("chn_mimo", "MIMO 4×4", "MIMO 4×4");
    I18n::reg("chn_beamforming", "ビームフォーミング", "Beamforming");
    I18n::reg("chn_rx", "受信点", "Receive points");
    I18n::reg("chn_rx_grid", "格子 (カバレッジマップ)", "Grid (coverage map)");
    I18n::reg("chn_rx_route", "経路 (移動体)", "Route (mobile)");
    I18n::reg("chn_rx_points", "指定点", "Specified points");

    // ── リンク条件 (計算入力) ──
    I18n::reg("chn_link_section", "リンク条件 / Link budget inputs",
              "Link budget inputs");
    I18n::reg("chn_link_hint",
              "▸ 下のチャネル特性は、この条件を見通し内 (LOS) の伝搬モデルに"
              "入れて実計算します。周波数は選択した周波数帯の代表値を入れて"
              "ありますが、直接編集できます。",
              "▸ The channel metrics below are computed from these inputs with "
              "line-of-sight propagation models. The frequency is prefilled "
              "with a representative value for the selected band and can be "
              "edited directly.");
    I18n::reg("chn_freq", "中心周波数", "Centre frequency");
    I18n::reg("chn_dist", "送受信距離 d", "TX-RX distance d");
    I18n::reg("chn_htx", "送信アンテナ高", "TX antenna height");
    I18n::reg("chn_hrx", "受信アンテナ高", "RX antenna height");
    I18n::reg("chn_eirp", "送信 EIRP", "TX EIRP");
    I18n::reg("chn_grx", "受信アンテナ利得", "RX antenna gain");
    I18n::reg("chn_bw", "帯域幅", "Bandwidth");
    I18n::reg("chn_nf", "受信機雑音指数 NF", "RX noise figure NF");
    I18n::reg("chn_refl", "大地反射係数 |Γ|", "Ground reflection |Γ|");
    I18n::reg("chn_bad_input",
              "⚠ 入力に数値でない値、または範囲外の値があります — 計算できません",
              "⚠ Some inputs are not numbers or are out of range — cannot "
              "compute");

    // チャネル特性
    I18n::reg("chn_metrics_section", "チャネル特性 / Channel metrics",
              "Channel metrics");
    I18n::reg("chn_col_metric", "指標", "Metric");
    I18n::reg("chn_col_value", "値", "Value");
    I18n::reg("chn_col_note", "備考", "Notes");
    I18n::reg("chn_notcalc", "未計算", "not computed");
    I18n::reg("chn_m_fspl", "自由空間損失 (Friis)", "Free-space loss (Friis)");
    I18n::reg("chn_m_fspl_note", "L = 20log10(4πd/λ), λ = %1 · ITU-R P.525",
              "L = 20log10(4πd/λ), λ = %1 · ITU-R P.525");
    I18n::reg("chn_m_2ray", "経路損失 (2波モデル)",
              "Path loss (two-ray model)");
    I18n::reg("chn_m_2ray_note",
              "直接波 + 大地反射 (Γ = −%1) の干渉。建物透過・散乱は含まない",
              "interference of the direct and ground-reflected rays "
              "(Γ = −%1); no building penetration or scattering");
    I18n::reg("chn_m_env", "経路損失 (環境モデル)",
              "Path loss (environment model)");
    I18n::reg("chn_m_env_indoor",
              "ITU-R P.1238 屋内 (N = %1, 階層貫通損 0 dB)",
              "ITU-R P.1238 indoor (N = %1, no floor penetration)");
    I18n::reg("chn_m_env_hata", "奥村-秦 市街地 (Hata 1980)",
              "Okumura-Hata urban (Hata 1980)");
    I18n::reg("chn_m_env_hata_big", "奥村-秦 市街地・大都市補正 (Hata 1980)",
              "Okumura-Hata urban, large-city correction (Hata 1980)");
    I18n::reg("chn_m_env_cost", "COST-231 Hata 市街地 (%1 dB 都市補正)",
              "COST-231 Hata urban (%1 dB city correction)");
    I18n::reg("chn_m_env_2ray", "2 波モデル (見通し内)",
              "two-ray model (line of sight)");
    I18n::reg("chn_m_env_none", "—", "—");
    I18n::reg("chn_m_env_note_indoor",
              "L = 20log10(f[MHz]) + N·log10(d[m]) − 28。N は距離損失係数で、"
              "自由空間が 20、屋内オフィスの代表値が 30 (ITU-R P.1238-11)",
              "L = 20log10(f[MHz]) + N·log10(d[m]) − 28. N is the distance "
              "power-loss coefficient: 20 in free space, 30 for a typical "
              "office (ITU-R P.1238-11)");
    I18n::reg("chn_m_env_note_hata",
              "測定データの当てはめ (適用範囲: f 150–1500 MHz, 基地局高 "
              "30–200 m, 移動局高 1–10 m, 距離 1–20 km)",
              "an empirical fit to measurements (valid for f 150–1500 MHz, "
              "base 30–200 m, mobile 1–10 m, distance 1–20 km)");
    I18n::reg("chn_m_env_note_cost",
              "奥村-秦の 1.5–2 GHz 拡張 (適用範囲: 基地局高 30–200 m, "
              "移動局高 1–10 m, 距離 1–20 km)",
              "the 1.5–2 GHz extension of Okumura-Hata (base 30–200 m, "
              "mobile 1–10 m, distance 1–20 km)");
    I18n::reg("chn_m_env_note_2ray",
              "車内・車車間は見通しが基本なので、2 波モデルをそのまま使います",
              "in-vehicle and V2V links are line-of-sight, so the two-ray "
              "model is used as it stands");
    I18n::reg("chn_m_env_out",
              "適用範囲の外なので出しません (%1)。範囲外で経験式を外挿すると"
              "数字の形をした嘘になります",
              "outside the model's validity range, so no value is shown (%1). "
              "Extrapolating an empirical fit would be a lie in the shape of "
              "a number");
    I18n::reg("chn_m_env_tunnel",
              "トンネル・地下の経路損失は公表の経験式を持っていません "
              "(導波管モードの解析かレイトレースが要ります)",
              "there is no published empirical model for tunnels and "
              "underground here (a waveguide-mode analysis or ray tracing is "
              "needed)");
    I18n::reg("chn_m_bp", "ブレークポイント距離", "Breakpoint distance");
    I18n::reg("chn_m_bp_note", "d_bp = 4·h_t·h_r/λ — これより遠方は n ≈ 4",
              "d_bp = 4·h_t·h_r/λ — beyond this the exponent tends to 4");
    I18n::reg("chn_m_rx", "受信電力", "Received power");
    I18n::reg("chn_m_rx_note", "EIRP − 経路損失(2波) + 受信利得",
              "EIRP − two-ray path loss + RX gain");
    I18n::reg("chn_m_rx_env_note", "EIRP − 経路損失(%1) + 受信利得",
              "EIRP − path loss (%1) + RX gain");
    I18n::reg("chn_m_ds", "遅延スプレッド (RMS)", "Delay spread (RMS)");
    I18n::reg("chn_m_ds_note",
              "多重波の分布が要ります。「間取り」を使うと計算します "
              "(2波だけの遅延差は上の「遅延差 τ (2波)」の行)",
              "needs the multipath distribution; computed when a floor plan is "
              "used (the two-ray-only delay difference is in the “excess delay "
              "τ” row above)");
    I18n::reg("chn_m_tau", "遅延差 τ (2波)", "Excess delay τ (two-ray)");
    I18n::reg("chn_m_tau_note", "τ = (d_ref − d_los)/c",
              "τ = (d_ref − d_los)/c");
    I18n::reg("chn_m_as", "角度スプレッド (方位)", "Angular spread (azimuth)");
    I18n::reg("chn_m_as_note",
              "到来角の分布が要ります。「間取り」を使うと計算します",
              "needs the angle-of-arrival distribution; computed when a floor "
              "plan is used");
    I18n::reg("chn_m_k", "K-factor (2波モデル)", "K-factor (two-ray)");
    I18n::reg("chn_m_k_note", "直接波/反射波の電力比 = (d_ref/(d_los·|Γ|))²",
              "direct-to-reflected power ratio = (d_ref/(d_los·|Γ|))²");
    I18n::reg("chn_m_n", "経路損失指数 n", "Path-loss exponent n");
    I18n::reg("chn_m_n_note", "2波モデルの d〜2d 局所勾配 (自由空間 n = 2)",
              "local slope of the two-ray model between d and 2d "
              "(free space n = 2)");
    I18n::reg("chn_m_noise", "雑音電力 / SNR", "Noise power / SNR");
    I18n::reg("chn_m_noise_note", "N = kT0B + NF (T0 = 290 K), SNR = Prx − N",
              "N = kT0B + NF (T0 = 290 K), SNR = Prx − N");
    I18n::reg("chn_m_cap", "チャネル容量 (SISO Shannon)",
              "Channel capacity (SISO Shannon)");
    I18n::reg("chn_m_cap_note",
              "C = B·log2(1+SNR)。MIMO 4×4 の多重利得はチャネル行列が要るため"
              "未計算",
              "C = B·log2(1+SNR). The 4×4 MIMO multiplexing gain needs the "
              "channel matrix and is not computed");
    I18n::reg("chn_btn_heat", "🗺 カバレッジヒートマップ", "🗺 Coverage heat map");
    I18n::reg("chn_btn_paths", "💾 経路の一覧 (.csv) 書出",
              "💾 Export paths (.csv)");
    I18n::reg("chn_paths_tip",
              "経路ごとの遅延・利得・位相・出る向き・来る向きを書き出します (「間取り」を使ったとき)",
              "Writes the delay, gain, phase and departure / arrival angles of every path "
              "(when a floor plan is used)");
    I18n::reg("chn_pdp_x", "遅延 [ns]", "Delay [ns]");
    I18n::reg("chn_pdp_y", "受信電力 [dBm]", "Received power [dBm]");
    // 3 ボタンの「できない理由」— 汎用の「エンジンが無い」では実態と食い違う
    I18n::reg("chn_why_heat",
              "ボタンは要りません — カバレッジ図は上の「送受信構成」節に"
              "常時描いています (AP 台数・しきい値を変えるとその場で更新されます)",
              "no button is needed — the coverage map is always drawn in the "
              "transmit/receive section above, and it updates as you change "
              "the AP count or the threshold");
    I18n::reg("chn_metrics_hint",
              "▸ 3GPP TR 38.901 形式のチャネルモデル係数の書出は未実装です。",
              "▸ Export as 3GPP TR 38.901 channel-model coefficients is not "
              "implemented yet.");
    I18n::reg("chn_model_note",
              "▸ 値は「平面大地・完全反射の 2 波モデル (見通し内)」と Friis の"
              "自由空間損失による実計算です (式と出典は src/em/RadioPropagation.h)。"
              "「間取り」を使うと、名前に「間取り」とある行・受信電力・SNR・容量は、"
              "壁での反射と透過を追った結果に変わります (式と出典は src/em/FloorPlan.h)。"
              "環境の選択は経路損失の経験式 (屋内 = ITU-R P.1238、市街地 = "
              "奥村-秦 / COST-231、車内・車車間 = 2 波モデル) を選び、受信電力・"
              "SNR・容量に効きます。解析手法 (レイトレース / FDTD / "
              "ハイブリッド) の選択は計算に反映されません。",
              "▸ The values are computed with the flat-earth perfectly-"
              "reflecting two-ray model (line of sight) and the Friis "
              "free-space loss (formulas and sources in "
              "src/em/RadioPropagation.h). With a floor plan, the rows named "
              "“floor plan”, the received power, SNR and capacity come from "
              "tracing reflections and wall penetration instead (see "
              "src/em/FloorPlan.h). The environment selection "
              "picks the empirical path-loss model (indoor = ITU-R P.1238, "
              "urban = Okumura-Hata / COST-231, in-vehicle and V2V = the "
              "two-ray model) and drives the received power, SNR and "
              "capacity. The analysis-method selection (ray tracing / FDTD / "
              "hybrid) does not enter the calculation.");
    // 間取り
    I18n::reg("chn_plan_busy", "計算しています…", "Computing…");
    I18n::reg("chn_plan_name", "間取り (反射 %1 回まで)", "floor plan (up to %1 reflections)");
    I18n::reg("chn_plan_name_loss", "間取り (壁 1 枚 %1 dB)", "floor plan (%1 dB per wall)");
    I18n::reg("chn_plan_link", "AP%1 から (%2, %3) m まで。経路 %4 本、直進する経路が通る壁 %5 枚",
              "from AP%1 to (%2, %3) m; %4 paths, the straight one crosses %5 walls");
    I18n::reg("chn_plan_k", "K-factor (間取り)", "K-factor (floor plan)");
    I18n::reg("chn_plan_k_note", "最も強い経路 / 残りの経路の和", "strongest path / sum of the others");
    I18n::reg("chn_plan_ds", "遅延スプレッド (RMS、間取り)", "Delay spread (RMS, floor plan)");
    I18n::reg("chn_plan_ds_note", "経路の電力で重み付け。帯域が %1 MHz (= 1/5τ) より狭ければ、ほぼ平坦",
              "weighted by path power; nearly flat for bandwidths below %1 MHz (= 1/5τ)");
    I18n::reg("chn_plan_as", "角度スプレッド (方位、間取り)", "Angular spread (azimuth, floor plan)");
    I18n::reg("chn_plan_as_v", "受信 %1° / 送信 %2°", "RX %1° / TX %2°");
    I18n::reg("chn_plan_as_note", "3GPP TR 38.901 の円周統計", "circular statistic of 3GPP TR 38.901");
    I18n::reg("chn_plan_mimo", "MIMO の容量 (間取り)", "MIMO capacity (floor plan)");
    I18n::reg("chn_plan_mimo_note",
              "%1×%2、半波長間隔の直線アレイどうしの行列を経路から作り、帯域の中で平均した容量。"
              "行列の条件が良いときの上限は %3 Mbps",
              "%1x%2 matrix between half-wavelength linear arrays built from the paths, averaged over the "
              "band. The upper bound for an ideal matrix is %3 Mbps");
    I18n::reg("chn_plan_dist", "間取りを使うときは、局と「経路を調べる受信点」の距離になります",
              "With a floor plan this is the distance from the AP to the receiver chosen for the path "
              "analysis");
    I18n::reg("chn_plan_e_ceiling", "天井 (%1 m) より高い局か受信点があります。アンテナの高さを直してください。",
              "An AP or receiver is above the ceiling (%1 m). Lower the antenna heights.");
    I18n::reg("chn_plan_e_none", "壁がありません。図面を取り込むか、表に壁を足してください。",
              "There are no walls. Import a drawing or add walls to the table.");
    I18n::reg("chn_plan_w_order", "壁が多いので、図は反射 %1 回まで、1 点の経路は %2 回までで計算しました。",
              "There are many walls, so the map uses up to %1 reflections and the path analysis up to %2.");
    I18n::reg("chn_plan_w_range",
              "%1 の材料の値は %2〜%3 GHz のものです。今の周波数では目安です。",
              "Values for %1 apply from %2 to %3 GHz; at this frequency they are only a guide.");
    I18n::reg("chn_cov_note_plan",
              "半幅 %1 の水平面に受信点を並べ、壁 %2 枚の間取りで、各点で最も強い局に繋いだ図。"
              "%3 … %4 %5。残りの局は同一チャネル干渉として SINR に入れている。"
              "閾値 %6 dBm 以上が %7 %。壁の端での回折は含まない",
              "Receive points over a horizontal plane of half-span %1 in a floor plan with %2 walls, each "
              "attached to its strongest AP; %3 to %4 %5. The other APs enter the SINR as co-channel "
              "interference. %7 % of the points are at or above %6 dBm. Diffraction at wall ends is not "
              "included");
    I18n::reg("chn_model_row", "経路損失モデル", "Path-loss model");
    I18n::reg("chn_indoor_n", "距離損失係数 N", "Distance coefficient N");
    I18n::reg("chn_city", "都市規模", "City size");
    I18n::reg("chn_large_city", "大都市 (移動局高補正)",
              "Large city (mobile-height correction)");
    I18n::reg("chn_m_array", "アレイ利得 (ビームフォーミング)",
              "Array gain (beamforming)");
    I18n::reg("chn_m_array_note",
              "10log10(N) — N 素子を同相合成した上限。"
              "単一素子に対する増分なので、EIRP に既にアレイ分が入っていれば"
              "二重計上になる (上の受信電力には加えていません)",
              "10log10(N) - the upper bound for N elements combined in phase. "
              "It is the increment over a single element, so adding it on top "
              "of an EIRP that already includes the array double-counts "
              "(it is not added to the received power above)");
    I18n::reg("chn_m_array_off",
              "ビームフォーミングのチェックが外れています (単一素子)",
              "Beamforming is unchecked (single element)");
    I18n::reg("chn_m_mimo", "空間多重の容量上限 (MIMO)",
              "Spatial-multiplexing capacity (MIMO)");
    I18n::reg("chn_m_mimo_note",
              "min(Nt,Nr)·B·log2(1+SNR/Nt) — %1×%2、送信電力を Nt 本へ等分し"
              "等利得な固有モードが立つと仮定した上限。"
              "実チャネルの相関やランク落ちは含みません",
              "min(Nt,Nr)*B*log2(1+SNR/Nt) - %1x%2, an upper bound assuming the "
              "transmit power is split evenly over Nt and equal-gain "
              "eigenmodes exist. Channel correlation and rank loss are not "
              "included");
    I18n::reg("chn_m_mimo_off",
              "MIMO のチェックが外れています (1×1 = 上の Shannon 容量と同じ)",
              "MIMO is unchecked (1x1 - same as the Shannon capacity above)");
    I18n::reg("chn_cov_title", "カバレッジ (受信電力 [dBm])",
              "Coverage (received power [dBm])");
    I18n::reg("chn_cov_note",
              "半幅 %1 の水平面に受信点を並べ、2 波モデルで受信電力を求めた図。"
              "%2 … %3 dBm。送信点は「中央」で、アンテナ指向性と遮蔽物は"
              "含まないので円対称になる (見通し内の距離依存を見る図)",
              "Received power over a horizontal plane of half-span %1, from the "
              "two-ray model; %2 to %3 dBm. The transmitter sits at the centre; "
              "antenna patterns and obstacles are not included, so the map is "
              "circularly symmetric (it shows the line-of-sight distance "
              "dependence)");
    I18n::reg("chn_cov_bad",
              "リンク条件の入力が不正なためカバレッジ図を描けません",
              "The coverage map needs valid link-budget inputs");
    I18n::reg("chn_ap_layout", "局の配置", "AP layout");
    I18n::reg("chn_ap_ring", "円周上に等間隔", "Evenly spaced ring");
    I18n::reg("chn_ap_custom", "座標を指定", "Given coordinates");
    I18n::reg("chn_place_ring", "半径 %1 の円周上に等間隔",
              "evenly spaced on a ring of radius %1");
    I18n::reg("chn_place_custom", "指定した座標", "at the given coordinates");
    I18n::reg("chn_place_centre", "中央", "at the centre");
    I18n::reg("chn_ap_coords", "局の座標", "AP coordinates");
    I18n::reg("chn_ap_coords_tip",
              "1 行に 1 局: x, y [, 高さ m [, EIRP dBm]]。中心が原点、単位は m。"
              "高さと EIRP を省くと、下のリンク条件の値を使います",
              "One AP per line: x, y [, height m [, EIRP dBm]], in metres from "
              "the centre. Height and EIRP default to the link inputs below");
    I18n::reg("chn_rx_coords", "受信点の座標", "Receive points");
    I18n::reg("chn_rx_coords_tip",
              "1 行に 1 点: x, y (m)。経路では、書いた順に直線で結びます",
              "One point per line: x, y in metres. A route joins them in order");
    I18n::reg("chn_bad_ap", "局の座標の %1 行目を読めません。",
              "Line %1 of the AP coordinates cannot be read.");
    I18n::reg("chn_bad_ap_h", "局の高さは 0 以上にしてください (%1 局目)。",
              "AP heights must not be negative (AP %1).");
    I18n::reg("chn_no_ap", "局の座標を 1 行以上入れてください。",
              "Enter at least one AP.");
    I18n::reg("chn_bad_rx", "受信点の座標の %1 行目を読めません。",
              "Line %1 of the receive points cannot be read.");
    I18n::reg("chn_no_rx", "受信点の座標を入れてください (経路は 2 点以上)。",
              "Enter the receive points (at least two different ones for a route).");
    I18n::reg("chn_rxt_no", "点", "Point");
    I18n::reg("chn_rxt_pos", "x, y [m]", "x, y [m]");
    I18n::reg("chn_rxt_ap", "接続先", "Serving AP");
    I18n::reg("chn_rxt_p", "受信電力 [dBm]", "Received power [dBm]");
    I18n::reg("chn_rxt_s", "SINR [dB]", "SINR [dB]");
    I18n::reg("chn_route_x", "経路に沿った距離 [m]", "Distance along the route [m]");
    I18n::reg("chn_route_res",
              "経路 %1、接続先の切り替わり %2 回。閾値 %3 dBm 以上は経路の %4 %。",
              "Route %1, %2 change(s) of serving AP. %4 % of it is at or above "
              "%3 dBm.");
    // 複数 AP のカバレッジ
    I18n::reg("chn_ap_radius", "配置半径", "Ring radius");
    I18n::reg("chn_cov_quantity", "図に出す量", "Map quantity");
    I18n::reg("chn_cov_rsrp", "受信電力 (最良サーバ)", "Received power (best server)");
    I18n::reg("chn_cov_sinr", "SINR", "SINR");
    I18n::reg("chn_cov_thr", "カバー判定の閾値", "Coverage threshold");
    I18n::reg("chn_cov_title_sinr", "カバレッジ (SINR [dB])",
              "Coverage (SINR [dB])");
    I18n::reg("chn_cov_note_multi",
              "半幅 %1 の水平面に受信点を並べ、%2 局を%3に置いて、"
              "各点で最も強い局に繋いだ図。%4 … %5 %6。"
              "残りの局は同一チャネル干渉として SINR = C/(I+N) に入れている "
              "(電力は真値で足す)。閾値 %7 dBm 以上が %8 %。"
              "最も強い局は最も近い局とは限らない (2 波モデルの干渉ヌルで"
              "近い局が弱くなる点がある)。アンテナ指向性と遮蔽物は含まない",
              "Receive points over a horizontal plane of half-span %1, with %2 "
              "APs %3, each point attaching to "
              "its strongest AP; %4 to %5 %6. The remaining APs enter the "
              "SINR = C/(I+N) as co-channel interference (powers added in linear "
              "units). %8 % of the points are at or above the %7 dBm threshold. "
              "The strongest AP is not always the nearest one — two-ray "
              "interference nulls can weaken a near AP. Antenna patterns and "
              "obstacles are not included");
    return true;
}();

// ── 小物ヘルパー (mock の muted / q-table / Seg 相当) ───────────────────────
QLabel *makeHint(const QString &text, QWidget *parent)
{
    auto *l = new QLabel(text, parent);
    l->setWordWrap(true);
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

// 上の widget 版 (表示・非表示を切り替えたい行はこちらを使う — 返した
// QWidget ごと setVisible できる)
QWidget *formRowWidget(const QString &label, QWidget *field, QWidget *parent)
{
    auto *box = new QWidget(parent);
    auto *f = new QFormLayout(box);
    f->setContentsMargins(0, 0, 0, 0);
    f->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    f->setLabelAlignment(Qt::AlignLeft);
    f->setHorizontalSpacing(8);
    f->setVerticalSpacing(4);
    f->addRow(label, field);
    return box;
}

// mock の <Row label> 単発版。SectionBox::form() は 1 枚しか持てないため、
// hint を間に挟むセクションではこれで 1 行ずつ vbox に積む。
QFormLayout *formRow(const QString &label, QLayout *field)
{
    auto *f = new QFormLayout();
    f->setContentsMargins(0, 0, 0, 0);
    f->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    f->setLabelAlignment(Qt::AlignLeft);
    f->setHorizontalSpacing(8);
    f->setVerticalSpacing(4);
    f->addRow(label, field);
    return f;
}

// <Seg> 相当: 排他 checkable QPushButton 行を 1 ウィジェットに畳む
QWidget *segRow(QWidget *parent, QButtonGroup **out, const QStringList &labels,
                int current)
{
    auto *w = new QWidget(parent);
    auto *h = new QHBoxLayout(w);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(1);
    auto *grp = new QButtonGroup(w);
    grp->setExclusive(true);
    for (int i = 0; i < labels.size(); ++i) {
        auto *b = new QPushButton(labels[i], w);
        b->setCheckable(true);
        b->setStyleSheet("padding:2px 10px;");
        grp->addButton(b, i);
        h->addWidget(b);
    }
    if (auto *b = grp->button(current)) b->setChecked(true);
    h->addStretch(1);
    if (out) *out = grp;
    return w;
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
    t->verticalHeader()->setDefaultSectionSize(24);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setMinimumHeight(minH);
    return t;
}

// チャネル特性表の行 (値は fillMetricsTable が実計算で埋める)。
// note が計算値を含む行は書式引数を持つので、行ごとに fillMetricsTable で作る。
enum MetricRow {
    RowFspl = 0, RowTwoRay, RowEnv, RowBreak, RowRx, RowN, RowK, RowTau,
    RowDelaySpread, RowAngleSpread, RowNoise, RowCapacity,
    RowArrayGain, RowMimoCap, RowCount
};
const char *kMetricNameKey[RowCount] = {
    "chn_m_fspl", "chn_m_2ray", "chn_m_env", "chn_m_bp", "chn_m_rx",
    "chn_m_n", "chn_m_k", "chn_m_tau", "chn_m_ds", "chn_m_as", "chn_m_noise",
    "chn_m_cap", "chn_m_array", "chn_m_mimo",
};

// 環境の選択 (屋内 / 市街地 / 車内・車車間 / トンネル) から使う経験式を決める。
// **周波数と幾何が適用範囲の外なら使わない** — 経験式は測定データの当てはめ
// なので、範囲外の外挿は数字の形をした嘘になる。
struct EnvModel {
    bool    hasLoss = false;   // 経路損失を出せるか
    double  lossDb = 0.0;
    QString name;              // 使ったモデル名 (表に出す)
    QString note;              // 出所と適用範囲 / 出せない理由
};

// 選択した周波数帯の代表中心周波数 [GHz] (モックの帯域区分に対応)。
// 帯域を切り替えたときの既定値であって、利用者が直接編集できる。
double bandCenterGHz(int band)
{
    switch (band) {
    case 0:  return 0.9;      // < 1 GHz
    case 1:  return 3.5;      // Sub-6
    case 2:  return 28.0;     // ミリ波
    default: return 140.0;    // サブ THz
    }
}

// 距離の書式 (m / km)
QString fmtDistance(double m)
{
    if (!(m > 0.0) || !std::isfinite(m)) return QStringLiteral("—");
    if (m >= 1000.0) return QStringLiteral("%1 km").arg(m / 1000.0, 0, 'f', 2);
    return QStringLiteral("%1 m").arg(m, 0, 'f', 1);
}

// 波長の書式 (mm / m)
QString fmtWavelength(double m)
{
    if (!(m > 0.0) || !std::isfinite(m)) return QStringLiteral("—");
    if (m < 1.0) return QStringLiteral("%1 mm").arg(m * 1000.0, 0, 'f', 2);
    return QStringLiteral("%1 m").arg(m, 0, 'f', 3);
}
} // namespace

// ── ChannelTab ──────────────────────────────────────────────────────────────
ChannelTab::ChannelTab(Project *project, QWidget *parent)
    : QScrollArea(parent), m_p(project)
{
    auto *body = new QWidget(this);
    auto *v = new QVBoxLayout(body);
    v->setContentsMargins(8, 8, 8, 8);
    v->setSpacing(8);

    // ── 電波伝搬・チャネル解析 (概要 + 環境 + 周波数帯 + 手法) ──────────────
    auto *st = new SectionBox(I18n::tr("chn_title"), body);
    st->vbox()->addWidget(makeHint(I18n::tr("chn_hint"), st));
    st->vbox()->addWidget(segRow(st, &m_env, { I18n::tr("chn_env_indoor"),
                                               I18n::tr("chn_env_urban"),
                                               I18n::tr("chn_env_vehicle"),
                                               I18n::tr("chn_env_tunnel") }, 0));
    st->form()->addRow(I18n::tr("chn_band"),
                       segRow(st, &m_band, { I18n::tr("chn_band_sub1"),
                                             I18n::tr("chn_band_sub6"),
                                             I18n::tr("chn_band_mmw"),
                                             I18n::tr("chn_band_thz") }, 1));
    st->form()->addRow(I18n::tr("chn_method"),
                       segRow(st, &m_method, { I18n::tr("chn_method_rt"),
                                               I18n::tr("chn_method_fdtd"),
                                               I18n::tr("chn_method_hybrid") }, 2));
    v->addWidget(st);

    // ── 環境モデル / Environment ────────────────────────────────────────────
    // モックは Row(間取り) → hint → Row(材料) の順なので、
    // SectionBox::form() を使わずに QFormLayout を 2 枚に分けて順序を保つ。
    auto *se = new SectionBox(I18n::tr("chn_envm_section"), body);
    m_envFile = new QLineEdit(se);
    m_envFile->setReadOnly(true);
    m_envFile->setPlaceholderText(I18n::tr("chn_file_none"));
    auto *fr = new QHBoxLayout();
    fr->addWidget(m_envFile, 1);
    auto *browseBtn = new QPushButton(I18n::tr("chn_browse"), se);
    connect(browseBtn, &QPushButton::clicked, this, [this] {
        QStringList globs{ QStringLiteral("*.dxf") };
        for (const QString &e : MeshImporter::supportedExtensions()) globs << QStringLiteral("*.") + e;
        const QString path = QFileDialog::getOpenFileName(
            this, I18n::tr("chn_layout"), QString(),
            I18n::tr("chn_plan_filter").arg(globs.join(QLatin1Char(' '))));
        if (!path.isEmpty() && m_floorPlan->importFile(path, nullptr)) m_envFile->setText(path);
    });
    fr->addWidget(browseBtn);
    se->vbox()->addLayout(formRow(I18n::tr("chn_layout"), fr));

    se->vbox()->addWidget(makeHint(I18n::tr("chn_envm_hint"), se));

    m_matDb = makeCheck(I18n::tr("chn_mat_db"), true, se);
    m_matDb->setToolTip(I18n::tr("chn_mat_db_tip"));
    auto *scatter = makeCheck(I18n::tr("chn_mat_scatter"), false, se);
    tabhelp::markNotImplemented(scatter, I18n::tr("chn_why_scatter"));
    auto *mr = new QHBoxLayout();
    mr->addWidget(m_matDb);
    mr->addWidget(scatter);
    mr->addStretch(1);
    se->vbox()->addLayout(formRow(I18n::tr("chn_material"), mr));
    m_floorPlan = new FloorPlanPanel(m_p, se);
    se->vbox()->addWidget(m_floorPlan);
    connect(m_matDb, &QCheckBox::toggled, this, [this](bool on) {
        if (m_updating) return;
        m_p->channel().plan.materials = on;
        m_floorPlan->refresh();
        recompute();
    });
    connect(m_floorPlan, &FloorPlanPanel::edited, this, &ChannelTab::recompute);
    connect(m_floorPlan, &FloorPlanPanel::exampleLoaded, this, &ChannelTab::refresh);
    // 経路損失モデル — 上の環境の選択から自動で決まる。屋内の距離損失係数
    // だけは値が場所で大きく変わるので入力にする (既定は P.1238 の office)。
    m_modelName = new QLabel(se);
    m_modelName->setWordWrap(true);
    se->vbox()->addWidget(
        formRowWidget(I18n::tr("chn_model_row"), m_modelName, se));
    m_indoorN = new QDoubleSpinBox(se);
    m_indoorN->setRange(10.0, 50.0);
    m_indoorN->setDecimals(1);
    m_indoorN->setSingleStep(1.0);
    m_indoorN->setValue(30.0);
    m_indoorN->setMaximumWidth(90);
    m_indoorNRow = formRowWidget(I18n::tr("chn_indoor_n"), m_indoorN, se);
    se->vbox()->addWidget(m_indoorNRow);
    m_largeCity = makeCheck(I18n::tr("chn_large_city"), false, se);
    m_largeCityRow = formRowWidget(I18n::tr("chn_city"), m_largeCity, se);
    se->vbox()->addWidget(m_largeCityRow);
    connect(m_indoorN, &QDoubleSpinBox::valueChanged,
            this, &ChannelTab::recompute);
    connect(m_largeCity, &QCheckBox::toggled, this, &ChannelTab::recompute);
    v->addWidget(se);

    // ── 送受信 / TX-RX ──────────────────────────────────────────────────────
    auto *sx = new SectionBox(I18n::tr("chn_txrx_section"), body);
    m_apCount     = numEdit("4", sx);
    m_mimo        = makeCheck(I18n::tr("chn_mimo"), true, sx);
    m_beamforming = makeCheck(I18n::tr("chn_beamforming"), true, sx);
    auto *ar = new QHBoxLayout();
    ar->addWidget(m_apCount);
    ar->addWidget(new QLabel(I18n::tr("chn_ap_unit"), sx));
    ar->addWidget(m_mimo);
    ar->addWidget(m_beamforming);
    ar->addStretch(1);
    sx->form()->addRow(I18n::tr("chn_ap"), ar);

    // 複数局の配置半径・図に出す量・カバー判定の閾値 (カバレッジ図へ効く)
    m_apRadius = numEdit("50", sx);
    m_apLayout = new QComboBox(sx);
    m_apLayout->addItem(I18n::tr("chn_ap_ring"));
    m_apLayout->addItem(I18n::tr("chn_ap_custom"));
    sx->form()->addRow(I18n::tr("chn_ap_layout"), m_apLayout);
    m_apRadiusRow = new QWidget(sx);
    auto *rr = new QHBoxLayout(m_apRadiusRow);
    rr->setContentsMargins(0, 0, 0, 0);
    rr->addWidget(m_apRadius);
    rr->addWidget(new QLabel(QStringLiteral("m"), sx));
    rr->addStretch(1);
    sx->form()->addRow(I18n::tr("chn_ap_radius"), m_apRadiusRow);
    auto coordEdit = [&](const QString &text, const char *tip) {
        auto *e = new QPlainTextEdit(text, sx);
        e->setFixedHeight(76);
        e->setToolTip(I18n::tr(tip));
        connect(e, &QPlainTextEdit::textChanged, this, &ChannelTab::recompute);
        return e;
    };
    m_apCoords = coordEdit(QStringLiteral("-50, 0\n50, 0"), "chn_ap_coords_tip");
    sx->form()->addRow(I18n::tr("chn_ap_coords"), m_apCoords);
    sx->form()->setRowVisible(m_apCoords, false);
    m_covQuantity = new QComboBox(sx);
    m_covQuantity->addItem(I18n::tr("chn_cov_rsrp"));
    m_covQuantity->addItem(I18n::tr("chn_cov_sinr"));
    sx->form()->addRow(I18n::tr("chn_cov_quantity"), m_covQuantity);
    m_covThreshold = numEdit("-90", sx);
    auto *tr2 = new QHBoxLayout();
    tr2->addWidget(m_covThreshold);
    tr2->addWidget(new QLabel(QStringLiteral("dBm"), sx));
    tr2->addStretch(1);
    sx->form()->addRow(I18n::tr("chn_cov_thr"), tr2);
    connect(m_covQuantity, &QComboBox::currentIndexChanged,
            this, &ChannelTab::recompute);
    for (QLineEdit *e : { m_apCount, m_apRadius, m_covThreshold })
        connect(e, &QLineEdit::editingFinished, this, &ChannelTab::recompute);

    sx->form()->addRow(I18n::tr("chn_rx"),
                       segRow(sx, &m_rxKind, { I18n::tr("chn_rx_grid"),
                                               I18n::tr("chn_rx_route"),
                                               I18n::tr("chn_rx_points") }, 0));
    m_rxCoords = coordEdit(QStringLiteral("-80, -40\n0, 20\n80, -40"),
                           "chn_rx_coords_tip");
    sx->form()->addRow(I18n::tr("chn_rx_coords"), m_rxCoords);
    sx->form()->setRowVisible(m_rxCoords, false);
    m_layoutError = new QLabel(sx);
    m_layoutError->setWordWrap(true);
    m_layoutError->setStyleSheet("color:#C50F1F;");
    m_layoutError->hide();
    sx->vbox()->addWidget(m_layoutError);
    // カバレッジ図は受信点の種別に依らず描き、経路と指定点はその上に重ねる
    m_coverage = new FieldHeatmap(sx);
    m_coverage->setMinimumHeight(340);
    m_coverage->setSquare(true);
    m_coverage->setTitle(I18n::tr("chn_cov_title"));
    sx->vbox()->addWidget(m_coverage);
    m_coverageNote = new QLabel(sx);
    m_coverageNote->setWordWrap(true);
    m_coverageNote->setStyleSheet("color:#666; font-size:11px;");
    sx->vbox()->addWidget(m_coverageNote);
    m_routePlot = new MiniPlot(sx);
    m_routePlot->setMinimumHeight(170);
    m_routePlot->hide();
    sx->vbox()->addWidget(m_routePlot);
    m_rxTable = new QTableWidget(0, 5, sx);
    m_rxTable->setHorizontalHeaderLabels(
        { I18n::tr("chn_rxt_no"), I18n::tr("chn_rxt_pos"), I18n::tr("chn_rxt_ap"),
          I18n::tr("chn_rxt_p"), I18n::tr("chn_rxt_s") });
    m_rxTable->verticalHeader()->hide();
    m_rxTable->horizontalHeader()->setStretchLastSection(true);
    m_rxTable->setMinimumHeight(150);
    m_rxTable->hide();
    sx->vbox()->addWidget(m_rxTable);
    connect(m_rxKind, &QButtonGroup::idClicked, this, &ChannelTab::recompute);
    connect(m_apLayout, &QComboBox::currentIndexChanged,
            this, &ChannelTab::recompute);
    m_txrx = sx->form();

    v->addWidget(sx);

    // ── リンク条件 / Link budget inputs (チャネル特性の計算入力) ────────────
    auto *sl = new SectionBox(I18n::tr("chn_link_section"), body);
    sl->vbox()->addWidget(makeHint(I18n::tr("chn_link_hint"), sl));
    m_freqGHz = numEdit(QString::number(bandCenterGHz(1)), sl);
    m_dist    = numEdit(QStringLiteral("100"), sl);
    m_hTx     = numEdit(QStringLiteral("10"), sl);
    m_hRx     = numEdit(QStringLiteral("1.5"), sl);
    m_eirp    = numEdit(QStringLiteral("30"), sl);
    m_gRx     = numEdit(QStringLiteral("0"), sl);
    m_bw      = numEdit(QStringLiteral("100"), sl);
    m_nf      = numEdit(QStringLiteral("7"), sl);
    m_refl    = numEdit(QStringLiteral("1.0"), sl);
    const struct { const char *key; QLineEdit *edit; const char *unit; }
    kLinkRows[] = {
        { "chn_freq", m_freqGHz, "GHz"  },
        { "chn_dist", m_dist,    "m"    },
        { "chn_htx",  m_hTx,     "m"    },
        { "chn_hrx",  m_hRx,     "m"    },
        { "chn_eirp", m_eirp,    "dBm"  },
        { "chn_grx",  m_gRx,     "dBi"  },
        { "chn_bw",   m_bw,      "MHz"  },
        { "chn_nf",   m_nf,      "dB"   },
        { "chn_refl", m_refl,    ""     },
    };
    for (const auto &r : kLinkRows) {
        auto *row = new QHBoxLayout();
        row->addWidget(r.edit);
        if (*r.unit) row->addWidget(new QLabel(QString::fromUtf8(r.unit), sl));
        row->addStretch(1);
        sl->form()->addRow(I18n::tr(r.key), row);
        connect(r.edit, &QLineEdit::textChanged,
                this, &ChannelTab::recompute);
    }
    // MIMO / ビームフォーミングもチャネル特性表に効くので再計算させる
    connect(m_mimo, &QCheckBox::toggled, this, &ChannelTab::recompute);
    connect(m_beamforming, &QCheckBox::toggled, this, &ChannelTab::recompute);
    m_inputError = new QLabel(sl);
    m_inputError->setWordWrap(true);
    m_inputError->setStyleSheet("color:#C0392B; font-size:11px;");
    m_inputError->setVisible(false);
    sl->vbox()->addWidget(m_inputError);
    v->addWidget(sl);

    // ── チャネル特性 / Channel metrics — 上のリンク条件からの実計算 ─────────
    auto *sm = new SectionBox(I18n::tr("chn_metrics_section"), body);
    m_metrics = makeTable({ I18n::tr("chn_col_metric"), I18n::tr("chn_col_value"),
                            I18n::tr("chn_col_note") }, RowCount, sm,
                          26 * RowCount + 30);   // 全行を折り返さず見せる
    sm->vbox()->addWidget(m_metrics);
    sm->vbox()->addWidget(makeHint(I18n::tr("chn_model_note"), sm));

    // 電力遅延プロファイル (間取りを使ったときだけ)
    m_pdp = new MiniPlot(sm);
    m_pdp->setImpulseMode(true);
    m_pdp->setXMargin(0.03);
    m_pdp->setLabels(I18n::tr("chn_pdp_x"), I18n::tr("chn_pdp_y"));
    m_pdp->setMinimumHeight(190);
    m_pdp->hide();
    sm->vbox()->addWidget(m_pdp);
    auto *bb = new QHBoxLayout();
    auto *heatBtn = new QPushButton(I18n::tr("chn_btn_heat"), sm);
    // カバレッジ図は上の「送受信構成」節に常時描いている (押す必要が無い)
    tabhelp::markNotImplemented(heatBtn, I18n::tr("chn_why_heat"));
    m_savePaths = new QPushButton(I18n::tr("chn_btn_paths"), sm);
    m_savePaths->setObjectName("chn_save_paths");
    m_savePaths->setToolTip(I18n::tr("chn_paths_tip"));
    m_savePaths->setEnabled(false);
    connect(m_savePaths, &QPushButton::clicked, this, [this] {
        tabhelp::saveTextFile(this, I18n::tr("chn_btn_paths"), QStringLiteral("paths.csv"),
                              QStringLiteral("CSV (*.csv)"), pathsCsv());
    });
    bb->addWidget(heatBtn);
    bb->addWidget(m_savePaths);
    bb->addStretch(1);
    sm->vbox()->addLayout(bb);
    sm->vbox()->addWidget(makeHint(I18n::tr("chn_metrics_hint"), sm));
    v->addWidget(sm);

    v->addStretch(1);
    setWidget(body);
    setWidgetResizable(true);
    setFrameShape(QFrame::NoFrame);

    connect(m_env, &QButtonGroup::idClicked, this, &ChannelTab::recompute);
    // 周波数帯を切り替えたら中心周波数の既定値を入れ直す (編集は自由)
    connect(m_band, &QButtonGroup::idClicked, this, [this](int id) {
        if (m_updating) return;
        m_freqGHz->setText(QString::number(bandCenterGHz(id)));
        recompute();
    });
    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    m_timer->setInterval(250);
    connect(m_timer, &QTimer::timeout, this, &ChannelTab::startPlan);
    connect(project, &Project::loaded, this, &ChannelTab::refresh);
    refresh();
}

ChannelTab::~ChannelTab()
{
    if (!m_thread) return;
    m_job->cancel = true;
    m_thread->wait();
}

void ChannelTab::refresh()
{
    const ChannelOpts &c = m_p->channel();
    const auto num = [](double v) { return QString::number(v, 'g', QLocale::FloatingPointShortest); };
    m_updating = true;
    if (auto *b = m_env->button(c.env)) b->setChecked(true);
    if (auto *b = m_band->button(c.band)) b->setChecked(true);
    if (auto *b = m_rxKind->button(c.rxKind)) b->setChecked(true);
    m_indoorN->setValue(c.indoorN);
    m_largeCity->setChecked(c.largeCity);
    m_matDb->setChecked(c.plan.materials);
    m_apCount->setText(QString::number(c.apCount));
    m_apLayout->setCurrentIndex(c.apLayout);
    m_apRadius->setText(num(c.apRadius_m));
    m_apCoords->setPlainText(c.apCoords);
    m_rxCoords->setPlainText(c.rxCoords);
    m_mimo->setChecked(c.mimo);
    m_beamforming->setChecked(c.beamforming);
    m_covQuantity->setCurrentIndex(c.quantity);
    m_covThreshold->setText(num(c.threshold_dBm));
    m_freqGHz->setText(num(c.freq_GHz));
    m_dist->setText(num(c.dist_m));
    m_hTx->setText(num(c.hTx_m));
    m_hRx->setText(num(c.hRx_m));
    m_eirp->setText(num(c.eirp_dBm));
    m_gRx->setText(num(c.gRx_dBi));
    m_bw->setText(num(c.bw_MHz));
    m_nf->setText(num(c.nf_dB));
    m_refl->setText(num(c.reflection));
    m_floorPlan->refresh();
    m_updating = false;
    m_plan.reset();
    recompute();
}

// 読めない数値の欄は、モデルには前の値を残す (画面では入力の誤りとして知らせる)
void ChannelTab::apply()
{
    ChannelOpts &c = m_p->channel();
    bool dirty = false;
    auto set = [&dirty](auto &field, const auto &value) {
        if (field == value) return;
        field = value;
        dirty = true;
    };
    auto number = [&](double &field, const QLineEdit *e) {
        bool ok = false;
        const double v = e->text().trimmed().toDouble(&ok);
        if (ok && std::isfinite(v)) set(field, v);
    };
    set(c.env, std::max(0, m_env->checkedId()));
    set(c.band, std::max(0, m_band->checkedId()));
    set(c.rxKind, std::max(0, m_rxKind->checkedId()));
    set(c.indoorN, m_indoorN->value());
    set(c.largeCity, m_largeCity->isChecked());
    set(c.apCount, std::max(1, m_apCount->text().toInt()));
    set(c.apLayout, m_apLayout->currentIndex());
    set(c.apCoords, m_apCoords->toPlainText());
    set(c.rxCoords, m_rxCoords->toPlainText());
    set(c.mimo, m_mimo->isChecked());
    set(c.beamforming, m_beamforming->isChecked());
    set(c.quantity, m_covQuantity->currentIndex());
    number(c.apRadius_m, m_apRadius);
    number(c.threshold_dBm, m_covThreshold);
    number(c.freq_GHz, m_freqGHz);
    number(c.dist_m, m_dist);
    number(c.hTx_m, m_hTx);
    number(c.hRx_m, m_hRx);
    number(c.eirp_dBm, m_eirp);
    number(c.gRx_dBi, m_gRx);
    number(c.bw_MHz, m_bw);
    number(c.nf_dB, m_nf);
    number(c.reflection, m_refl);
    if (dirty) m_p->touch();
}

// 入力 → モデル → チャネル特性とカバレッジ。計算できない指標 (多重波が要るもの・
// 入力不正) は「未計算」+ 理由を出す。
void ChannelTab::recompute()
{
    if (m_updating) return;
    apply();
    const ChannelOpts &c = m_p->channel();
    const bool custom = c.apLayout == 1, plan = c.plan.use;
    m_apCount->setEnabled(!custom);          // 座標の行数が台数になる
    m_txrx->setRowVisible(m_apRadiusRow, !custom);
    m_txrx->setRowVisible(m_apCoords, custom);
    m_txrx->setRowVisible(m_rxCoords, c.rxKind != 0);
    m_dist->setEnabled(!plan);
    m_dist->setToolTip(plan ? I18n::tr("chn_plan_dist") : QString());

    // 物理的に意味のある範囲か (負の距離・負の高さ・|Γ| > 1 は受け付けない)
    bool valid = c.freq_GHz > 0.0 && c.dist_m > 0.0 && c.hTx_m >= 0.0 && c.hRx_m >= 0.0
              && c.bw_MHz > 0.0 && c.reflection >= 0.0 && c.reflection <= 1.0;
    for (const QLineEdit *e : { m_freqGHz, m_dist, m_hTx, m_hRx, m_eirp, m_gRx, m_bw, m_nf, m_refl }) {
        bool ok = false;
        const double v = e->text().trimmed().toDouble(&ok);
        valid = valid && ok && std::isfinite(v);
    }
    m_inputError->setText(I18n::tr("chn_bad_input"));
    m_inputError->setVisible(!valid);
    if (m_job) m_job->cancel = true;         // 古い入力の計算は要らない
    m_timer->stop();

    if (!valid) {
        m_plan.reset();
        for (int r = 0; r < RowCount; ++r) {
            m_metrics->setItem(r, 0, textItem(I18n::tr(kMetricNameKey[r])));
            m_metrics->setItem(r, 1, numItem(I18n::tr("chn_notcalc")));
            m_metrics->setItem(r, 2, textItem(I18n::tr("chn_bad_input")));
        }
        clearCoverage(QString());
        m_coverageNote->setText(I18n::tr("chn_cov_bad"));
        m_pdp->hide();
        m_savePaths->setEnabled(false);
        m_floorPlan->setMessage(QString(), false);
        return;
    }
    if (!plan) {
        m_plan.reset();
        fillMetrics(c.dist_m, c.hTx_m, c.eirp_dBm, nullptr);
    }
    updateCoverage();
}

// d・ht・eirp は 1 本のリンクの条件。plan があれば、経路から求めた値で置き換える
void ChannelTab::fillMetrics(double d, double ht, double eirp, const PlanJob *plan)
{
    namespace prop = ofd::em::propagation;
    const ChannelOpts &c = m_p->channel();
    const QString nc = I18n::tr("chn_notcalc");
    const double hr = c.hRx_m, grx = c.gRx_dBi, refl = c.reflection;
    for (int r = 0; r < RowCount; ++r)
        m_metrics->setItem(r, 0, textItem(I18n::tr(kMetricNameKey[r])));
    auto setRow = [this](int r, const QString &val, const QString &note) {
        m_metrics->setItem(r, 1, numItem(val));
        m_metrics->setItem(r, 2, textItem(note));
    };

    const double f = c.freq_GHz * 1e9;
    const double lam = prop::wavelength(f);
    const double fspl = prop::freeSpacePathLossDb(d, f);
    const double l2ray = prop::twoRayPathLossDb(d, ht, hr, f, refl);
    const double dbp = prop::breakpointDistance(ht, hr, f);

    // ── 環境の選択 → 経路損失の経験式 ──
    // 適用範囲の外では値を出さない (外挿しない)。出せたときは受信電力・
    // SNR・容量もこの損失で計算する。
    EnvModel env;
    if (plan) {
        env.hasLoss = plan->stats.paths > 0;
        env.lossDb = -(plan->coherent ? plan->stats.coherentDb : plan->stats.powerDb);
        env.name = plan->plan.wallLossDb >= 0.0
                       ? I18n::tr("chn_plan_name_loss").arg(plan->plan.wallLossDb)
                       : I18n::tr("chn_plan_name").arg(plan->linkOrder);
        env.note = I18n::tr("chn_plan_link").arg(plan->server + 1).arg(plan->linkX).arg(plan->linkY)
                       .arg(plan->stats.paths).arg(plan->link.empty() ? 0 : plan->link.front().walls);
    } else switch (c.env) {
    case 0: {          // 屋内 — ITU-R P.1238
        const double N = c.indoorN;
        env.hasLoss = true;
        env.lossDb = prop::indoorP1238PathLossDb(d, f, N);
        env.name = I18n::tr("chn_m_env_indoor").arg(N, 0, 'f', 1);
        env.note = I18n::tr("chn_m_env_note_indoor");
        break;
    }
    case 1: {          // 市街地 — 奥村-秦 / COST-231
        const bool big = c.largeCity;
        if (prop::hataApplicable(d, f, ht, hr)) {
            env.hasLoss = true;
            env.lossDb = prop::hataUrbanPathLossDb(d, f, ht, hr, big);
            env.name = I18n::tr(big ? "chn_m_env_hata_big" : "chn_m_env_hata");
            env.note = I18n::tr("chn_m_env_note_hata");
        } else if (prop::cost231Applicable(d, f, ht, hr)) {
            const double city = big ? 3.0 : 0.0;
            env.hasLoss = true;
            env.lossDb = prop::cost231HataPathLossDb(d, f, ht, hr, city, big);
            env.name = I18n::tr("chn_m_env_cost").arg(city, 0, 'f', 0);
            env.note = I18n::tr("chn_m_env_note_cost");
        } else {
            env.name = I18n::tr("chn_m_env_none");
            env.note = I18n::tr("chn_m_env_out")
                           .arg(I18n::tr("chn_m_env_note_hata"));
        }
        break;
    }
    case 2:            // 車内・車車間 — 見通しなので 2 波モデルそのもの
        env.hasLoss = true;
        env.lossDb = l2ray;
        env.name = I18n::tr("chn_m_env_2ray");
        env.note = I18n::tr("chn_m_env_note_2ray");
        break;
    default:           // トンネル・地下 — 公表の経験式を持っていない
        env.name = I18n::tr("chn_m_env_none");
        env.note = I18n::tr("chn_m_env_tunnel");
        break;
    }
    m_modelName->setText(env.name);
    m_indoorNRow->setVisible(!plan && c.env == 0);
    m_largeCityRow->setVisible(!plan && c.env == 1);

    // 受信電力は「使えるモデル」で計算する (環境モデルが出せないときだけ
    // 2 波モデルに戻し、その旨を備考に書く)
    const double lossUsed = env.hasLoss ? env.lossDb : l2ray;
    const double prx = prop::receivedPowerDbm(eirp, lossUsed, grx);
    const double n = prop::pathLossExponent(
        l2ray, d, prop::twoRayPathLossDb(2.0 * d, ht, hr, f, refl), 2.0 * d);
    const double kdb = prop::twoRayKFactorDb(d, ht, hr, refl);
    const double tau = prop::twoRayExcessDelay(d, ht, hr);
    const double bw = c.bw_MHz * 1e6;
    const double noise = prop::thermalNoiseDbm(bw, c.nf_dB);
    const double snr = prx - noise;
    const double cap = prop::shannonCapacity(bw, snr);

    setRow(RowFspl, QStringLiteral("%1 dB").arg(fspl, 0, 'f', 2),
           I18n::tr("chn_m_fspl_note").arg(fmtWavelength(lam)));
    setRow(RowTwoRay, QStringLiteral("%1 dB").arg(l2ray, 0, 'f', 2),
           I18n::tr("chn_m_2ray_note").arg(refl, 0, 'f', 2));
    setRow(RowEnv,
           env.hasLoss ? QStringLiteral("%1 dB").arg(env.lossDb, 0, 'f', 2)
                       : nc,
           env.name + QStringLiteral(" — ") + env.note);
    setRow(RowBreak, fmtDistance(dbp), I18n::tr("chn_m_bp_note"));
    setRow(RowRx, QStringLiteral("%1 dBm").arg(prx, 0, 'f', 2),
           env.hasLoss ? I18n::tr("chn_m_rx_env_note").arg(env.name)
                       : I18n::tr("chn_m_rx_note"));
    setRow(RowN, QString::number(n, 'f', 2), I18n::tr("chn_m_n_note"));
    setRow(RowK, QStringLiteral("%1 dB").arg(kdb, 0, 'f', 2),
           I18n::tr("chn_m_k_note"));
    setRow(RowTau, QStringLiteral("%1 ns").arg(tau * 1e9, 0, 'f', 2),
           I18n::tr("chn_m_tau_note"));
    // 多重波の統計が要る指標は、間取りの経路が無ければ出せない (偽の値を出さない)
    setRow(RowDelaySpread, nc, I18n::tr("chn_m_ds_note"));
    setRow(RowAngleSpread, nc, I18n::tr("chn_m_as_note"));
    if (plan) {
        const em::floorplan::LinkStats &s = plan->stats;
        for (const auto &r : { std::pair<int, const char *>{ RowK, "chn_plan_k" }, { RowDelaySpread, "chn_plan_ds" },
                               { RowAngleSpread, "chn_plan_as" }, { RowMimoCap, "chn_plan_mimo" } })
            m_metrics->setItem(r.first, 0, textItem(I18n::tr(r.second)));
        setRow(RowK, s.kFactorDb < 200.0 ? QStringLiteral("%1 dB").arg(s.kFactorDb, 0, 'f', 2) : QStringLiteral("∞"),
               I18n::tr("chn_plan_k_note"));
        setRow(RowDelaySpread, QStringLiteral("%1 ns").arg(s.rmsDelay_s * 1e9, 0, 'f', 2),
               s.rmsDelay_s > 0.0
                   ? I18n::tr("chn_plan_ds_note").arg(1e-6 / (5.0 * s.rmsDelay_s), 0, 'f', 1) : QString());
        setRow(RowAngleSpread, I18n::tr("chn_plan_as_v").arg(QString::number(s.arriveSpread_deg, 'f', 1),
                                                             QString::number(s.departSpread_deg, 'f', 1)),
               I18n::tr("chn_plan_as_note"));
    }
    setRow(RowNoise, QStringLiteral("%1 dBm / SNR %2 dB")
                         .arg(noise, 0, 'f', 2).arg(snr, 0, 'f', 2),
           I18n::tr("chn_m_noise_note"));
    setRow(RowCapacity, QStringLiteral("%1 Mbps").arg(cap / 1e6, 0, 'f', 1),
           plan ? QStringLiteral("C = B·log2(1+SNR)") : I18n::tr("chn_m_cap_note"));

    // ── 送受信セクションのチェックが効く 2 行 ──────────────────────────────
    // 「MIMO 4×4」はラベルどおり 4 送信 × 4 受信。外せば 1×1 (SISO)。
    // ビームフォーミングのアレイ素子数は MIMO の送信本数に合わせる。
    const int nT = c.mimo ? 4 : 1;
    const int nR = nT;
    const double ag = prop::arrayGainDb(c.beamforming ? nT : 1);
    setRow(RowArrayGain, QStringLiteral("%1 dB").arg(ag, 0, 'f', 2),
           c.beamforming ? I18n::tr("chn_m_array_note")
                         : I18n::tr("chn_m_array_off"));
    const double mcap = prop::mimoCapacity(bw, snr, nT, nR);
    if (plan) {
        // 経路の電力の和に対する SNR で正規化する (位相込みの受信電力は場所ごとに揺れるため)
        const double mean = prop::receivedPowerDbm(eirp, -plan->stats.powerDb, grx) - noise;
        setRow(RowMimoCap, QStringLiteral("%1 Mbps").arg(
                   em::floorplan::mimoCapacity(plan->link, f, bw, std::pow(10.0, mean / 10.0), nT, nR) / 1e6, 0, 'f', 1),
               I18n::tr("chn_plan_mimo_note").arg(nT).arg(nR).arg(prop::mimoCapacity(bw, mean, nT, nR) / 1e6, 0, 'f', 1));
    } else {
        setRow(RowMimoCap, QStringLiteral("%1 Mbps").arg(mcap / 1e6, 0, 'f', 1),
               c.mimo ? I18n::tr("chn_m_mimo_note").arg(nT).arg(nR)
                      : I18n::tr("chn_m_mimo_off"));
    }

    // ── 電力遅延プロファイル ──
    m_pdp->setVisible(plan != nullptr);
    m_savePaths->setEnabled(plan != nullptr);
    if (!plan) return;
    MiniSeries taps;
    double top = -300.0;
    for (const em::floorplan::Path &p : plan->link) {
        const double dbm = eirp + grx + 10.0 * std::log10(std::max(1e-30, std::norm(p.gain)));
        taps.pts.push_back(QPointF(p.delay_s() * 1e9, dbm));
        top = std::max(top, dbm);
    }
    std::sort(taps.pts.begin(), taps.pts.end(), [](const QPointF &a, const QPointF &b) { return a.x() < b.x(); });
    // 最も強い経路から 60 dB より弱いものは描かない (一覧には残る)
    taps.pts.erase(std::remove_if(taps.pts.begin(), taps.pts.end(), [top](const QPointF &q) { return q.y() < top - 60.0; }),
                   taps.pts.end());
    const double hi = 10.0 * std::ceil((top + 3.0) / 10.0);
    m_pdp->setYRange(hi - 70.0, hi);
    m_pdp->setSeries({ taps });
}

ChannelTab::Layout ChannelTab::readLayout() const
{
    namespace prop = ofd::em::propagation;
    const ChannelOpts &c = m_p->channel();
    Layout l;
    std::vector<std::vector<double>> rows;
    int bad = 0;
    if (c.apLayout == 1) {
        if (!prop::parsePointRows(c.apCoords.toStdString(), 2, 4, rows, &bad)) {
            l.error = I18n::tr("chn_bad_ap").arg(bad);
            return l;
        }
        for (const std::vector<double> &q : rows) {
            prop::AccessPoint a;
            a.x_m = q[0];
            a.y_m = q[1];
            a.h_m = q.size() > 2 ? q[2] : c.hTx_m;
            a.eirpDbm = q.size() > 3 ? q[3] : c.eirp_dBm;
            l.aps.push_back(a);
            if (a.h_m < 0.0) { l.error = I18n::tr("chn_bad_ap_h").arg(l.aps.size()); return l; }
        }
        if (l.aps.empty()) { l.error = I18n::tr("chn_no_ap"); return l; }
    } else {
        // 台数 1 なら中心 1 局。2 局以上は円周配置
        l.aps = prop::apRing(c.apCount, c.apRadius_m, c.hTx_m, c.eirp_dBm);
    }
    if (c.rxKind != 0) {
        if (!prop::parsePointRows(c.rxCoords.toStdString(), 2, 2, rows, &bad)) {
            l.error = I18n::tr("chn_bad_rx").arg(bad);
            return l;
        }
        for (const std::vector<double> &q : rows) l.rx.push_back({ q[0], q[1], 0.0 });
        if (c.rxKind == 1) l.rx = prop::sampleRoute(l.rx, 300);
        if (l.rx.empty() || (c.rxKind == 1 && l.rx.size() < 2)) l.error = I18n::tr("chn_no_rx");
    }
    return l;
}

// 古い図を残さず、理由があれば出して消す
void ChannelTab::clearCoverage(const QString &why)
{
    m_layoutError->setText(why);
    m_layoutError->setVisible(!why.isEmpty());
    m_coverage->clearData();
    m_coverageNote->clear();
    m_routePlot->hide();
    m_rxTable->hide();
}

// ── カバレッジ図 ──
// 半幅はリンク条件の距離に合わせる (見たい距離が図に入るように)。
// 近傍は 2 波モデルの前提を外れるので、下限を λ で切る。
void ChannelTab::updateCoverage()
{
    namespace prop = ofd::em::propagation;
    const ChannelOpts &c = m_p->channel();
    const Layout l = readLayout();
    QString planError;
    if (c.plan.use && l.error.isEmpty()) {
        double high = c.hRx_m;
        for (const prop::AccessPoint &a : l.aps) high = std::max(high, a.h_m);
        if (c.plan.walls.isEmpty()) planError = I18n::tr("chn_plan_e_none");
        else if (floorPlanMaterialIndex(c.plan.ceiling) >= 0 && high >= c.plan.ceiling_m)
            planError = I18n::tr("chn_plan_e_ceiling").arg(c.plan.ceiling_m);
    }
    if (!l.error.isEmpty() || !planError.isEmpty()) {
        clearCoverage(l.error);
        m_floorPlan->setMessage(planError, true);
        if (c.plan.use) {
            m_plan.reset();
            fillMetrics(c.dist_m, c.hTx_m, c.eirp_dBm, nullptr);
        }
        return;
    }
    m_layoutError->hide();
    if (c.plan.use) {
        m_floorPlan->setMessage(I18n::tr("chn_plan_busy"), false);
        m_timer->start();                    // 続けて変えている間は待つ
        return;
    }
    m_floorPlan->setMessage(QString(), false);

    const int n = 121;                       // 表示用の解像度 (奇数 = 中心を含む)
    const double f = c.freq_GHz * 1e9, lam = prop::wavelength(f), minD = lam > 0.0 ? lam : 1.0;
    const double noise = prop::thermalNoiseDbm(c.bw_MHz * 1e6, c.nf_dB);
    const prop::MultiCoverage g =
        prop::coverageMapMulti(l.aps, c.dist_m, n, c.hRx_m,
                               f, c.gRx_dBi, noise, c.threshold_dBm, c.reflection, minD);
    if (!g.valid()) {
        clearCoverage(QString());
        m_coverageNote->setText(I18n::tr("chn_cov_bad"));
        return;
    }
    std::vector<prop::PointReception> reception;
    for (const prop::RoutePoint &q : l.rx)
        reception.push_back(prop::receptionAt(l.aps, q.x_m, q.y_m, c.hRx_m, f, c.gRx_dBi, noise,
                                              c.reflection, minD));
    drawCoverage(l, g, reception, nullptr);
}

void ChannelTab::startPlan()
{
    namespace prop = ofd::em::propagation;
    namespace fp = ofd::em::floorplan;
    if (m_thread) return;                    // 前の計算を打ち切っている途中。終わったら始める
    const ChannelOpts &c = m_p->channel();
    const Layout l = readLayout();
    auto job = std::make_shared<PlanJob>();
    job->run = ++m_runs;
    job->plan = floorPlanOf(c.plan);
    job->aps = l.aps;
    job->rx = l.rx;
    job->freq = c.freq_GHz * 1e9;
    job->hRx = c.hRx_m;
    job->gRx = c.gRx_dBi;
    job->noise = prop::thermalNoiseDbm(c.bw_MHz * 1e6, c.nf_dB);
    job->threshold = c.threshold_dBm;
    job->linkX = c.plan.linkX_m;
    job->linkY = c.plan.linkY_m;
    job->order = c.plan.order;
    job->coherent = c.plan.coherent;
    // 図の範囲は、壁・局・受信点がすべて入る大きさ
    double span = 1.0;
    for (const fp::Wall &w : job->plan.walls)
        span = std::max({ span, std::fabs(w.x1), std::fabs(w.y1), std::fabs(w.x2), std::fabs(w.y2) });
    for (const prop::AccessPoint &a : l.aps) span = std::max({ span, std::fabs(a.x_m), std::fabs(a.y_m) });
    for (const prop::RoutePoint &q : l.rx) span = std::max({ span, std::fabs(q.x_m), std::fabs(q.y_m) });
    job->halfSpan = 1.05 * span;
    m_job = job;
    m_thread = QThread::create([job] {
        const int n = 81;
        PlanJob &j = *job;
        j.linkOrder = fp::affordableOrder(j.plan, j.aps, 1, j.order);
        j.mapOrder = fp::affordableOrder(j.plan, j.aps, std::size_t(n * n) + j.rx.size(), j.linkOrder);
        fp::CoverageOptions opt;
        opt.order = j.mapOrder;
        opt.coherent = j.coherent;
        opt.cancel = &j.cancel;
        j.map = fp::coverage(j.plan, j.aps, j.halfSpan, n, j.hRx, j.freq, j.gRx, j.noise, j.threshold, opt);
        std::vector<fp::Tracer> tracers;
        for (const prop::AccessPoint &a : j.aps)
            tracers.emplace_back(j.plan, a.x_m, a.y_m, a.h_m, j.freq, j.mapOrder);
        for (const prop::RoutePoint &q : j.rx) {
            if (j.cancel) return;
            j.reception.push_back(fp::receptionAt(tracers, j.aps, q.x_m, q.y_m, j.hRx, j.gRx, j.noise, j.coherent));
        }
        double best = -1e300;
        for (std::size_t k = 0; k < j.aps.size() && !j.cancel; ++k) {
            const prop::AccessPoint &a = j.aps[k];
            std::vector<fp::Path> paths = fp::Tracer(j.plan, a.x_m, a.y_m, a.h_m, j.freq, j.linkOrder)
                                              .trace(j.linkX, j.linkY, j.hRx, true);
            const fp::LinkStats s = fp::linkStats(paths);
            const double dbm = a.eirpDbm + (j.coherent ? s.coherentDb : s.powerDb);
            if (j.server >= 0 && dbm <= best) continue;
            best = dbm;
            j.server = int(k);
            j.stats = s;
            j.link = std::move(paths);
        }
    });
    connect(m_thread, &QThread::finished, this, &ChannelTab::finishPlan);
    m_thread->start();
}

void ChannelTab::finishPlan()
{
    m_thread->deleteLater();
    m_thread = nullptr;
    const std::shared_ptr<PlanJob> job = std::move(m_job);
    m_job.reset();
    if (job->cancel) {                       // 入力が変わった。待ち時間が残っていればそちらで始まる
        if (m_p->channel().plan.use && !m_timer->isActive()) recompute();
        return;
    }
    m_plan = job;
    const ChannelOpts &c = m_p->channel();
    const em::propagation::AccessPoint &a = job->aps[std::size_t(job->server)];
    fillMetrics(std::max(1e-3, std::hypot(job->linkX - a.x_m, job->linkY - a.y_m)), a.h_m, a.eirpDbm, job.get());
    Layout l;
    l.aps = job->aps;
    l.rx = job->rx;
    drawCoverage(l, job->map, job->reception, job.get());
    m_floorPlan->setPicture(job->aps, job->link);

    // 手間や適用範囲の断り
    QStringList warn;
    if (c.plan.materials && job->mapOrder < job->order)
        warn << I18n::tr("chn_plan_w_order").arg(job->mapOrder).arg(job->linkOrder);
    if (c.plan.materials) {
        std::vector<int> used;
        for (const em::floorplan::Wall &w : job->plan.walls) used.push_back(w.material);
        used.push_back(job->plan.floor);
        used.push_back(job->plan.ceiling);
        std::sort(used.begin(), used.end());
        used.erase(std::unique(used.begin(), used.end()), used.end());
        for (int m : used) {
            if (m < 0) continue;
            const em::floorplan::Material &t = em::floorplan::materials()[std::size_t(m)];
            if (c.freq_GHz < t.fMin_GHz || c.freq_GHz > t.fMax_GHz)
                warn << I18n::tr("chn_plan_w_range").arg(floorPlanMaterialName(m)).arg(t.fMin_GHz).arg(t.fMax_GHz);
        }
    }
    m_floorPlan->setMessage(warn.join(QLatin1Char('\n')), !warn.isEmpty());
}

QString ChannelTab::pathsCsv() const
{
    if (!m_plan) return QString();
    const PlanJob &j = *m_plan;
    const em::propagation::AccessPoint &a = j.aps[std::size_t(j.server)];
    const double deg = 180.0 / 3.14159265358979323846;
    auto n = [](double v) { return QString::number(v, 'g', 9); };
    QStringList out;
    out << QStringLiteral("# frequency_hz,%1").arg(n(j.freq))
        << QStringLiteral("# tx_m,%1,%2,%3").arg(n(a.x_m), n(a.y_m), n(a.h_m))
        << QStringLiteral("# rx_m,%1,%2,%3").arg(n(j.linkX), n(j.linkY), n(j.hRx))
        << QStringLiteral("delay_ns,gain_db,phase_deg,depart_azimuth_deg,depart_elevation_deg,"
                          "arrive_azimuth_deg,arrive_elevation_deg,reflections,walls_crossed,length_m");
    std::vector<em::floorplan::Path> sorted = j.link;
    std::stable_sort(sorted.begin(), sorted.end(), [](const em::floorplan::Path &p, const em::floorplan::Path &q) {
        return p.length_m < q.length_m;
    });
    for (const em::floorplan::Path &p : sorted)
        out << QStringList{ n(p.delay_s() * 1e9), n(10.0 * std::log10(std::max(1e-30, std::norm(p.gain)))),
                            n(std::arg(p.gain) * deg), n(p.departAz * deg), n(p.departEl * deg), n(p.arriveAz * deg),
                            n(p.arriveEl * deg), QString::number(p.reflections), QString::number(p.walls),
                            n(p.length_m) }.join(QLatin1Char(','));
    return out.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

void ChannelTab::drawCoverage(const Layout &l, const em::propagation::MultiCoverage &g,
                              const std::vector<em::propagation::PointReception> &reception,
                              const PlanJob *plan)
{
    namespace prop = ofd::em::propagation;
    const ChannelOpts &c = m_p->channel();
    const bool showSinr = c.quantity == 1;
    const double thr = c.threshold_dBm;
    const int rxKind = c.rxKind;
    const std::vector<double> &src = showSinr ? g.sinrDb : g.bestDbm;
    double lo = src.empty() ? 0.0 : src[0], hi = lo;
    for (double v : src) { lo = std::min(lo, v); hi = std::max(hi, v); }
    if (plan) lo = std::max(lo, hi - 120.0);          // 金属の陰などの極端に小さい値に色を取られない
    // 値域を 0..1 へ正規化 (最小 = 0, 最大 = 1)。実スケールは注記に数値で出す
    QVector<double> cells;
    cells.reserve(int(src.size()));
    const double span = (hi > lo) ? (hi - lo) : 1.0;
    // 図は y の正が上 (格子の行は y の小さい方から並んでいる)
    for (int iy = g.n - 1; iy >= 0; --iy)
        for (int ix = 0; ix < g.n; ++ix)
            cells.push_back((src[std::size_t(iy) * g.n + ix] - lo) / span);
    m_coverage->setTitle(I18n::tr(showSinr ? "chn_cov_title_sinr"
                                           : "chn_cov_title"));
    m_coverage->setLegend(showSinr ? QStringLiteral("SINR") : QStringLiteral("Prx"),
                          showSinr ? QStringLiteral("dB") : QStringLiteral("dBm"),
                          QString::number(hi, 'f', 0), QString::number(lo, 'f', 0));
    m_coverage->setData(cells, g.n, g.n);
    auto onMap = [&g](double x, double y) {
        return QPointF(0.5 + 0.5 * x / g.halfSpan_m, 0.5 - 0.5 * y / g.halfSpan_m);
    };
    QVector<QLineF> walls;
    if (plan)
        for (const em::floorplan::Wall &w : plan->plan.walls)
            walls.push_back(QLineF(onMap(w.x1, w.y1), onMap(w.x2, w.y2)));
    m_coverage->setLines(walls);
    QVector<FieldHeatmap::Mark> marks;
    for (std::size_t k = 0; k < l.aps.size(); ++k)
        marks.push_back({ onMap(l.aps[k].x_m, l.aps[k].y_m),
                          QStringLiteral("AP%1").arg(k + 1), true });
    QVector<QPointF> path;
    for (std::size_t k = 0; k < l.rx.size(); ++k) {
        if (rxKind == 1) path.push_back(onMap(l.rx[k].x_m, l.rx[k].y_m));
        else marks.push_back({ onMap(l.rx[k].x_m, l.rx[k].y_m),
                               QString::number(k + 1), false });
    }
    m_coverage->setOverlay(marks, path);
    const QString unit = showSinr ? QStringLiteral("dB") : QStringLiteral("dBm");
    m_coverageNote->setText(plan
        ? I18n::tr("chn_cov_note_plan").arg(fmtDistance(g.halfSpan_m)).arg(walls.size())
              .arg(lo, 0, 'f', 1).arg(hi, 0, 'f', 1).arg(unit)
              .arg(thr, 0, 'f', 1).arg(100.0 * g.coveredFraction, 0, 'f', 1)
        : I18n::tr("chn_cov_note_multi")
        .arg(fmtDistance(g.halfSpan_m))
        .arg(l.aps.size())
        .arg(c.apLayout == 1 ? I18n::tr("chn_place_custom")
             : l.aps.size() > 1 ? I18n::tr("chn_place_ring").arg(fmtDistance(c.apRadius_m))
                                : I18n::tr("chn_place_centre"))
        .arg(lo, 0, 'f', 1)
        .arg(hi, 0, 'f', 1)
        .arg(unit)
        .arg(thr, 0, 'f', 1)
        .arg(100.0 * g.coveredFraction, 0, 'f', 1));

    // 経路に沿ったグラフ / 指定点の表
    m_routePlot->setVisible(rxKind == 1);
    m_rxTable->setVisible(rxKind == 2);
    m_rxTable->setRowCount(0);
    if (rxKind == 0) return;
    MiniSeries line;
    int handovers = 0, last = -1;
    double above = 0.0;
    bool prevOk = false;
    for (std::size_t k = 0; k < l.rx.size(); ++k) {
        const prop::PointReception &q = reception[k];
        const bool okHere = q.bestDbm >= thr;
        if (rxKind == 1) {
            line.pts.push_back(QPointF(l.rx[k].s_m, showSinr ? q.sinrDb : q.bestDbm));
            if (k > 0) {
                handovers += q.server != last;
                above += 0.5 * (int(okHere) + int(prevOk)) * (l.rx[k].s_m - l.rx[k - 1].s_m);
            }
            last = q.server;
            prevOk = okHere;
            continue;
        }
        const int row = m_rxTable->rowCount();
        m_rxTable->insertRow(row);
        m_rxTable->setItem(row, 0, tabhelp::roItem(QString::number(k + 1)));
        m_rxTable->setItem(row, 1, tabhelp::roItem(
            QStringLiteral("%1, %2").arg(l.rx[k].x_m).arg(l.rx[k].y_m)));
        m_rxTable->setItem(row, 2, tabhelp::roItem(
            QStringLiteral("AP%1").arg(q.server + 1)));
        auto *power = tabhelp::roItem(QString::number(q.bestDbm, 'f', 1));
        if (!okHere) power->setForeground(QColor("#C50F1F"));
        m_rxTable->setItem(row, 3, power);
        m_rxTable->setItem(row, 4, tabhelp::roItem(QString::number(q.sinrDb, 'f', 1)));
    }
    if (rxKind == 1) {
        m_routePlot->setLabels(I18n::tr("chn_route_x"),
                               I18n::tr(showSinr ? "chn_rxt_s" : "chn_rxt_p"));
        m_routePlot->setSeries({ line });
        const double total = l.rx.back().s_m;
        m_coverageNote->setText(I18n::tr("chn_route_res")
            .arg(fmtDistance(total)).arg(handovers)
            .arg(QString::number(thr, 'f', 1),
                 QString::number(100.0 * above / total, 'f', 1))
            + QLatin1Char('\n') + m_coverageNote->text());
    }
}
