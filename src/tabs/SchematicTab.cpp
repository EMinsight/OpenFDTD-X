// SchematicTab.cpp
#include "SchematicTab.h"
#include "../io/PhotonicNetlistIO.h"
#include "../core/Project.h"
#include "../core/PhotonicElements.h"
#include "../core/ReceiverNoise.h"
#include "../optics/PhotonicCircuit.h"
#include "../optics/OptoLink.h"
#include "../optics/CircuitImpulse.h"
#include "../optics/PhaseNoise.h"
#include "../widgets/MiniPlot.h"
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QFormLayout>
#include "../widgets/SectionBox.h"
#include "../I18n.h"
#include "TabHelpers.h"

#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QStandardItemModel>
#include <QFont>
#include <QFontDatabase>
#include <QFrame>
#include <QGuiApplication>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <limits>

using namespace ofd;

// ── タブ専用の翻訳キー (接頭辞 sch_) ────────────────────────────────────────
namespace {
const bool s_i18n = [] {
    using ofd::I18n;
    I18n::reg("sch_sim_section", "フォトニック回路シミュレーション",
              "Photonic circuit simulation");
    I18n::reg("sch_sim_hint",
              "Ansys INTERCONNECT / Synopsys PhotonicCAD 風の回路エディタ。\n"
              "回路図キャンバスからの自動生成は未実装ですが、下の「素子応答」で"
              "リング共振器・MZI の波長応答を S 行列で計算できます。",
              "Circuit editor in the style of Ansys INTERCONNECT / Synopsys "
              "PhotonicCAD.\nBuilding the netlist from a canvas is not "
              "implemented, but the element-response panel below computes the "
              "wavelength response of a ring resonator / MZI from its S-matrix.");
    // ── 素子応答 (optics/PhotonicCircuit) ──
    I18n::reg("sch_pc_section", "素子応答 (S 行列)", "Element response (S-matrix)");
    I18n::reg("sch_pc_hint",
              "素子レベルの S パラメータ (FDTD / FDE / RCWA で求める) を"
              "接続して回路応答にする層です。ここでは代表的な 2 素子を"
              "解析形の S 行列で計算します。導波路パラメータ (neff / ng / 損失) は"
              "モードソルバの結果を入れてください。",
              "This is the circuit level: element S-parameters (from FDTD / FDE "
              "/ RCWA) combined into a circuit response. Two canonical elements "
              "are computed here from their closed-form S-matrices. Feed the "
              "waveguide parameters (neff / ng / loss) from the mode solver.");
    I18n::reg("sch_pc_device", "素子", "Element");
    I18n::reg("sch_pc_ring_ap", "リング共振器 (全域通過)",
              "Ring resonator (all-pass)");
    I18n::reg("sch_pc_ring_ad", "リング共振器 (アド・ドロップ)",
              "Ring resonator (add-drop)");
    I18n::reg("sch_pc_mzi", "マッハツェンダ干渉計", "Mach-Zehnder interferometer");
    I18n::reg("sch_pc_neff", "実効屈折率 neff", "Effective index neff");
    I18n::reg("sch_pc_ng", "群屈折率 ng", "Group index ng");
    I18n::reg("sch_pc_loss", "伝搬損失 [dB/cm]", "Propagation loss [dB/cm]");
    I18n::reg("sch_pc_radius", "リング半径 [μm]", "Ring radius [um]");
    I18n::reg("sch_pc_k1", "結合率 κ1", "Coupling kappa1");
    I18n::reg("sch_pc_k2", "結合率 κ2 (ドロップ)", "Coupling kappa2 (drop)");
    I18n::reg("sch_pc_dl", "アーム長差 ΔL [μm]", "Arm length difference dL [um]");
    I18n::reg("sch_pc_shift", "位相シフト [rad]", "Phase shift [rad]");
    I18n::reg("sch_pc_range", "波長範囲 [nm]", "Wavelength range [nm]");
    I18n::reg("sch_pc_points", "点数", "Points");
    I18n::reg("sch_pc_run", "▶ 波長応答を計算", "\u25b6 Compute the response");
    I18n::reg("sch_pc_x", "波長 [nm]", "Wavelength [nm]");
    I18n::reg("sch_pc_y", "透過率 [dB]", "Transmission [dB]");
    I18n::reg("sch_pc_res",
              "FSR %1 nm (解析値 λ²/(ng·L) = %2 nm)、FWHM %3 nm、Q = %4、"
              "フィネス %5、消光比 %6 dB、共振 %7 nm",
              "FSR %1 nm (analytic lambda^2/(ng L) = %2 nm), FWHM %3 nm, "
              "Q = %4, finesse %5, extinction %6 dB, resonance %7 nm");
    I18n::reg("sch_pc_partial",
              "消光比 %1 dB。指標を出せませんでした: %2",
              "Extinction %1 dB. Metrics unavailable: %2");
    I18n::reg("sch_pc_note",
              "▸ 素子は解析形の S 行列です。実素子の κ・neff は FDTD / FDE で"
              "求めた値を入れてください。熱光学シフトは「ノイズ・温度効果」の"
              "温度から自動で効きます。上の応答は選択した 1 素子ぶんです。"
              "ネットリストの回路全体は「回路全体の応答」で計算します。",
              "\u25b8 The elements use closed-form S-matrices. Take the real "
              "kappa / neff from an FDTD / FDE run. The thermo-optic shift is "
              "applied automatically from the temperature under \"Noise and "
              "temperature\". The response above is for the single selected "
              "element; the whole netlist is computed under \"Response of the "
              "whole circuit\".");
    I18n::reg("sch_to_applied",
              "熱光学シフト適用: %1 ℃ → 共振 %2 nm ずれ (dn/dT = 1.86e-4 /K, Si)",
              "Thermo-optic shift applied: %1 degC -> resonance moved %2 nm "
              "(dn/dT = 1.86e-4 /K, Si)");
    I18n::reg("sch_net_empty",
              "有効な接続がありません — 表に行を足すと経路を解きます",
              "No enabled connections — add rows and the path is resolved");
    I18n::reg("sch_net_nosrc",
              "入力を持たない素子がありません (全体が閉路になっています) — "
              "始点が決まらないので経路を解けません",
              "No node without an input (the netlist is a closed loop), so "
              "there is no start point to trace from");
    I18n::reg("sch_net_path_ok", "経路: %1", "Path: %1");
    I18n::reg("sch_net_path_cut", "経路: %1 — ここで打ち切り (%2)",
              "Path: %1 — stopped here (%2)");
    I18n::reg("sch_mode",       "シミュレーションモード", "Simulation mode");
    I18n::reg("sch_mode_freq",  "周波数領域",             "Frequency domain");
    I18n::reg("sch_mode_time",  "時間領域",               "Time domain");
    I18n::reg("sch_td_x", "時間 [ps]", "Time [ps]");
    I18n::reg("sch_td_y", "|h(t)| (複素包絡線)", "|h(t)| (complex envelope)");
    I18n::reg("sch_td_res",
              "主到達 %1 ps / タップ間隔 %2 ps (解析値 ng·L/c = %3 ps) / "
              "1 周あたりの振幅比 %4。見えている時間長は %5 ps です。"
              "搬送波 (193 THz) は標本化できないので、λ0 まわりの帯域だけを"
              "見た複素包絡線を描いています (搬送波の位相は含みません)。",
              "Main arrival %1 ps / tap spacing %2 ps (analytic ng*L/c = %3 ps) "
              "/ amplitude ratio per round trip %4. The window spans %5 ps. "
              "The carrier (193 THz) cannot be sampled, so this is the complex "
              "envelope over a band around lambda0 (no carrier phase).");
    I18n::reg("sch_td_tail",
              " ⚠ 窓の後ろ 1/4 に電力の %1 % が残っています — 応答が窓より"
              "長いので、その分は先頭へ巡回して混ざります。",
              " [!] %1 % of the power sits in the last quarter of the window -- "
              "the response outlasts the window, so that part wraps around.");
    I18n::reg("sch_td_nolen",
              "時間領域はリングの周長 / MZI のアーム長差から時間軸を決めます。"
              "長さが 0 なので描けません。",
              "The time axis comes from the ring circumference or the MZI arm "
              "length difference. It is zero, so nothing can be drawn.");
    I18n::reg("sch_td_fail", "時間領域の計算に失敗しました",
              "The time-domain calculation failed");
    I18n::reg("sch_mode_mixed", "混合 (光電子共存)",
              "Mixed (co-simulated opto-electronic)");

    I18n::reg("sch_lib_section", "要素ライブラリ", "Element library");
    I18n::reg("sch_lib_hint",
              "各要素は S パラメータ / コンパクトモデル "
              "(回路図キャンバス・ドラッグ配置は未実装)。",
              "Each element is an S-parameter / compact model "
              "(schematic canvas and drag placement are not implemented).");
    I18n::reg("sch_el_wg_s",   "Si リブ 450×220nm", "Si rib 450×220nm");
    I18n::reg("sch_el_eom_s",  "GHz級",             "GHz class");

    I18n::reg("sch_net_section", "ネットリスト", "Connections (netlist)");
    I18n::reg("sch_col_from",    "接続元",       "From");
    I18n::reg("sch_col_to",      "接続先",         "To");
    I18n::reg("sch_col_wl",      "波長依存",   "Wavelength dep.");
    I18n::reg("sch_net_hint",
              "接続は編集でき、プロジェクト (.ofdx) に保存されます。"
              "チェックを外した行は無効な接続として保存されます。"
              "下の「回路全体の応答」はこの接続で計算します (波長依存の列は"
              "メモで、計算には使いません)。回路図キャンバスからの自動生成は"
              "未実装です。",
              "The connections are editable and saved with the project (.ofdx); "
              "unchecked rows are stored as disabled. \"Response of the whole "
              "circuit\" below uses these connections (the wavelength column is a "
              "note and is not used). Generating the list from a schematic canvas "
              "is not implemented.");
    I18n::reg("sch_nw_section", "回路全体の応答", "Response of the whole circuit");
    I18n::reg("sch_nw_hint",
              "上の接続どおりに全部の素子をつなぎ、1 つの端子から光を入れたときに"
              "ほかの端子へ出るパワーを求めます。分岐・合流・リング・反射を含みます。"
              "種類は素子の名前からの推測です。違うときは選び直し、「未入力」の値を"
              "入れてください。",
              "Connects every element as listed above and computes the power that "
              "reaches each terminal when light enters one of them, including "
              "branches, loops and reflections. Element types are guessed from the "
              "names: correct them where needed and fill in the missing values.");
    I18n::reg("sch_nw_name", "素子", "Element");
    I18n::reg("sch_nw_type", "種類", "Type");
    I18n::reg("sch_nw_len", "長さ [μm]", "Length [um]");
    I18n::reg("sch_nw_ratio", "割合", "Ratio");
    I18n::reg("sch_nw_loss", "損失 [dB]", "Loss [dB]");
    I18n::reg("sch_nw_phase", "位相 [rad]", "Phase [rad]");
    I18n::reg("sch_nw_ports", "端子の割り当て", "Ports");
    I18n::reg("sch_nw_len_tip",
              "導波路の長さ / リングの周長 / MZI のアーム長差",
              "Waveguide length / ring circumference / MZI arm difference");
    I18n::reg("sch_nw_ratio_tip",
              "パワーの割合 0〜1。分岐: out1 へ行く分、結合器: 反対側へ移る分、"
              "リング: 結合器 1 個で移る分、部分反射: 反射する分",
              "Power fraction, 0 to 1. Splitter: share of out1. Coupler: share "
              "crossing over. Ring: share coupled at one coupler. Reflector: "
              "reflectance");
    I18n::reg("sch_nw_loss_tip",
              "過剰損失。導波路の伝搬損失は「素子応答」の dB/cm から別に入ります",
              "Excess loss. Propagation loss is added separately from the dB/cm "
              "value under element response");
    I18n::reg("sch_nw_ports_tip",
              "例: in1=o1, in2=o2, out1=o4, out2=o3。消すと自動に戻ります",
              "Example: in1=o1, in2=o2, out1=o4, out2=o3. Clear it to go back to "
              "automatic");
    I18n::reg("sch_nw_k_unknown", "(選んでください)", "(choose)");
    I18n::reg("sch_nw_k_terminal", "光源・受光器・外部端子", "Source / detector / port");
    I18n::reg("sch_nw_k_waveguide", "導波路", "Waveguide");
    I18n::reg("sch_nw_k_phase", "移相器", "Phase shifter");
    I18n::reg("sch_nw_k_loss", "損失 (入出力結合など)", "Loss (fibre coupling etc.)");
    I18n::reg("sch_nw_k_reflector", "部分反射", "Partial reflector");
    I18n::reg("sch_nw_k_splitter", "1×2 分岐", "1x2 splitter");
    I18n::reg("sch_nw_k_coupler", "2×2 結合器", "2x2 coupler");
    I18n::reg("sch_nw_k_mzi", "MZI (等分の結合器)", "MZI (50:50 couplers)");
    I18n::reg("sch_nw_k_ring_allpass", "リング (結合器 1 個)", "Ring, all-pass");
    I18n::reg("sch_nw_k_ring_adddrop", "リング (アド・ドロップ)", "Ring, add-drop");
    I18n::reg("sch_nw_k_sparam", "S パラメータ (ファイル)", "S-parameters (file)");
    I18n::reg("sch_nw_file", "ファイル", "File");
    I18n::reg("sch_nw_pick", "選んだ素子に S パラメータを割り当てる…",
              "Assign S-parameters to the selected element…");
    I18n::reg("sch_nw_pick_tip",
              "測定や FDTD で求めた Touchstone (.sNp) を、表で選んだ素子に使います。"
              "全部の端子から励振した結果と、計算する波長の範囲が要ります",
              "Uses a measured or simulated Touchstone file (.sNp) for the element "
              "selected in the table. It must cover every excitation and the whole "
              "wavelength range");
    I18n::reg("sch_nw_range",
              "%1 のファイルは %2〜%3 nm の値しかありません。範囲の外は推測しないので、"
              "波長範囲をこの中にしてください",
              "The file of %1 covers %2 to %3 nm only. Values outside are not "
              "guessed: keep the wavelength range within it");
    I18n::reg("sch_nw_conj",
              "⚠ %1: 位相が周波数とともに進んでいて、遅延が負です。位相の符号の"
              "約束が逆のファイルだと、干渉する回路の結果が誤ります。",
              "⚠ %1: the phase advances with frequency (negative delay). If the file "
              "uses the opposite sign convention, interfering circuits come out "
              "wrong.");
    I18n::reg("sch_nw_coarse",
              "⚠ %1: 隣り合う周波数で位相が最大 %2° 変わります。標本が粗く、間の値は"
              "確かではありません。",
              "⚠ %1: the phase changes by up to %2 deg between samples, so the "
              "values in between are uncertain.");
    I18n::reg("sch_nw_unset", "未入力", "not set");
    I18n::reg("sch_nw_input", "光を入れる端子", "Launch into");
    I18n::reg("sch_nw_run", "回路全体を計算", "Compute the circuit");
    I18n::reg("sch_nw_todo", "計算する前に:", "Before computing:");
    I18n::reg("sch_nw_more", "ほか %1 件", "and %1 more");
    I18n::reg("sch_nw_res", "%1 nm での出力: %2。合計 %3 %",
              "Output at %1 nm: %2. Total %3 %");
    I18n::reg("sch_nw_res_peak", "%1: 最大 %2 dB (%3 nm)、最小 %4 dB (%5 nm)",
              "%1: max %2 dB (%3 nm), min %4 dB (%5 nm)");
    I18n::reg("sch_nw_refl", "%1 (反射)", "%1 (reflection)");
    I18n::reg("sch_nw_open",
              "どこにもつながっていない端子が %1 個あり、そこへ出た光は失われます。",
              "%1 ports are not connected; light leaving through them is lost.");
    I18n::reg("sch_nw_fail",
              "解けませんでした (損失の無い共振にちょうど乗っています。損失を"
              "入れるか、波長範囲を少しずらしてください)",
              "No solution (exactly on a lossless resonance; add some loss or shift "
              "the wavelength range)");
    I18n::reg("sch_nw_big", "素子の端子が %1 個あり、多すぎて計算できません (上限 %2)",
              "The circuit has %1 ports, more than the limit of %2");
    I18n::reg("sch_nw_note",
              "▸ neff・ng・伝搬損失・波長範囲・点数・熱光学シフトは「素子応答」の値を"
              "全部の導波路に使います。割合と損失は波長に依らず一定です。S パラメータの"
              "ファイルを当てた素子は、ファイルの値をそのまま使います。1 つの偏波・"
              "1 つのモードの計算です。",
              "▸ neff, ng, propagation loss, wavelength range, points and the "
              "thermo-optic shift come from the element response section and apply to "
              "every waveguide. Ratios and losses do not depend on wavelength. Elements "
              "with an S-parameter file use the values of the file. One "
              "polarisation and one mode are modelled.");
    I18n::reg("sch_net_add",   "＋ 接続を追加", "+ Add connection");
    I18n::reg("sch_net_load", "ファイルから読み込む…", "Load from file…");
    I18n::reg("sch_net_load_tip",
              "gdsfactory のネットリスト (.yml / .json) と SiEPIC-Tools・"
              "INTERCONNECT の .spi を読みます。いまの表は置き換わります",
              "Reads gdsfactory netlists (.yml / .json) and SiEPIC-Tools / "
              "INTERCONNECT .spi files. The current table is replaced");
    I18n::reg("sch_net_filter",
              "光回路ネットリスト (*.yml *.yaml *.json *.spi *.cir *.sp);;すべて (*)",
              "Photonic netlist (*.yml *.yaml *.json *.spi *.cir *.sp);;All (*)");
    I18n::reg("sch_net_replace",
              "いまの接続 %1 行を、ファイルの内容で置き換えます。よろしいですか?",
              "Replace the current %1 connections with the file?");
    I18n::reg("sch_net_loaded",
              "%1 を読み込みました: 素子 %2 個、接続 %3 本。",
              "Loaded %1: %2 elements, %3 connections.");
    I18n::reg("sch_net_dir",
              " ファイルに向きの情報は無いので、%1 を入力とみなして並べました。",
              " The file has no directions; the rows are ordered with %1 taken as "
              "the input.");
    I18n::reg("sch_net_loadfail", "%1 を読めませんでした: %2 (表は変えていません)",
              "Could not read %1: %2 (the table is unchanged)");
    I18n::reg("sch_net_del",   "− 選択行を削除", "− Delete selected row");

    I18n::reg("sch_noise_section", "ノイズ・温度効果", "Noise & temperature effects");
    I18n::reg("sch_shot",    "ショットノイズ",       "Shot noise");
    I18n::reg("sch_thermal", "熱雑音",               "Thermal noise");
    I18n::reg("sch_rin",     "RIN (相対強度雑音)",   "RIN (relative intensity noise)");
    I18n::reg("sch_phase",   "位相雑音",             "Phase noise");
    I18n::reg("sch_temp",    "温度",                 "Temperature");
    // 熱光学シフトは以前から runCircuitSim() が実際に適用していた。
    // ラベルの「(未実装)」は逆向きの誤記だったので外す (棚卸しの
    // 「動くものを未実装と書けば利用者はその機能に到達できない」)。
    I18n::reg("sch_to_shift", "熱光学シフトを自動適用",
              "Apply the thermo-optic shift automatically");
    I18n::reg("sch_mode_hint",
              "計算はどのモードも下の「素子応答」に出ます。混合は、PRBS の電圧で変調した"
              "レーザ光を素子に通し、受光回路の出力をアイダイアグラムにします。",
              "Every mode shows its result under the element response below. Mixed mode "
              "sends laser light modulated by a PRBS voltage through the element and draws "
              "the receiver output as an eye diagram.");
    I18n::reg("sch_mx_title", "変調と駆動 (混合モード)", "Modulation and drive (mixed mode)");
    I18n::reg("sch_mx_power", "素子へ入る光 [mW]", "Light into the element [mW]");
    I18n::reg("sch_mx_lam", "レーザ波長 [nm]", "Laser wavelength [nm]");
    I18n::reg("sch_mx_auto", "振幅が最大の波長を選ぶ", "Pick the wavelength with the largest swing");
    I18n::reg("sch_mx_auto_tip",
              "両端の電圧で止めたときの光量の差が最大になる波長を、掃引範囲の中央から"
              "前後 1 周期の半分で探します",
              "Searches half a period either side of the centre of the sweep range for the "
              "wavelength where the light differs most between the two voltages");
    I18n::reg("sch_mx_vpi", "位相シフタの VπL [V·cm]", "Phase shifter VπL [V·cm]");
    I18n::reg("sch_mx_len", "位相シフタの長さ [mm] (リングは 1 周)",
              "Phase shifter length [mm] (rings use the full round trip)");
    I18n::reg("sch_mx_bias", "駆動の中心 [V]", "Drive centre [V]");
    I18n::reg("sch_mx_vpp", "駆動振幅 [Vpp]", "Drive swing [Vpp]");
    I18n::reg("sch_mx_rate", "ビットレート [Gbit/s]", "Bit rate [Gbit/s]");
    I18n::reg("sch_mx_bw", "電極の帯域 [GHz] (0 = 制限なし)",
              "Electrode bandwidth [GHz] (0 = no limit)");
    I18n::reg("sch_mx_note",
              "受光感度・負荷抵抗・帯域・RIN・温度と雑音のチェックは、下の節の値を使います。"
              "位相は電圧に比例し、変調で損失は変わらないとしています。",
              "Responsivity, load, bandwidth, RIN, temperature and the noise checks come "
              "from the sections below. The phase is taken as proportional to voltage, with "
              "no change in loss.");
    I18n::reg("sch_mx_x", "時間 [UI]", "Time [UI]");
    I18n::reg("sch_mx_y", "光電流 [µA]", "Photocurrent [µA]");
    I18n::reg("sch_mx_res",
              "波長 %1 nm、平均の受光パワー %2 mW。開口 %3 µA、消光比 %4 dB "
              "(止めた電圧では %5 dB)。",
              "At %1 nm, average received power %2 mW. Eye opening %3 µA, extinction ratio "
              "%4 dB (%5 dB at constant voltage).");
    I18n::reg("sch_mx_closed", "アイは閉じています。", "The eye is closed.");
    I18n::reg("sch_mx_slow",
              "受光回路の帯域 %1 GHz は、このビットレートには狭すぎます (目安は %2 GHz 以上)。",
              "The receiver bandwidth of %1 GHz is too narrow for this bit rate (aim for "
              "%2 GHz or more).");
    I18n::reg("sch_mx_ber", "誤り率 %1 (しきい値 %2 µA)。", "Bit error rate %1 (threshold %2 µA).");
    I18n::reg("sch_mx_nober",
              "雑音の項が 1 つも選ばれていないので、誤り率は出しません。",
              "No noise term is selected, so no error rate is given.");
    I18n::reg("sch_mx_life", "リングの光子寿命 %1 ps (1 ビット %2 ps)。",
              "Ring photon lifetime %1 ps (one bit is %2 ps).");
    I18n::reg("sch_mx_inv", "電圧が高いと暗くなる動作点です。",
              "At this operating point a higher voltage gives less light.");
    I18n::reg("sch_mx_bad", "計算できません。駆動振幅・ビットレート・受光器の値は 0 より"
              "大きくしてください。",
              "Cannot calculate. Drive swing, bit rate and receiver values must be greater "
              "than 0.");
    I18n::reg("sch_pn_fc", "1/f 雑音のコーナー周波数 [kHz]",
              "1/f noise corner frequency [kHz]");
    I18n::reg("sch_pn_fc_tip",
              "周波数雑音の 1/f の成分が、線幅で決まる白色の床と同じ大きさになる"
              "周波数です。0 なら白色だけです",
              "Frequency at which the 1/f part of the frequency noise equals the "
              "white floor set by the linewidth. 0 means white noise only");
    I18n::reg("sch_pn_band", "周波数の範囲 [kHz]", "Frequency range [kHz]");
    I18n::reg("sch_pn_band_res",
              "%1〜%2 kHz の位相差のゆらぎ σ = %3 rad、直交バイアスでの相対強度雑音 "
              "%4 dB (上の値は 1/f を含まない全周波数の合計)。",
              "Phase-difference fluctuation over %1 to %2 kHz: sigma = %3 rad, "
              "relative intensity noise at quadrature %4 dB (the values above "
              "are the total over all frequencies without 1/f noise).");
    I18n::reg("sch_pn_band_big",
              " ゆらぎが大きく、図の RIN(f) と帯域の値 (位相に比例するとした近似) は"
              "目安です。",
              " The fluctuation is large, so RIN(f) in the plot and the in-band "
              "value (which assume proportionality to the phase) are indicative "
              "only.");
    I18n::reg("sch_pn_band_bad",
              " 1/f のコーナー周波数は 0 以上、周波数の範囲は 0 より大きく昇順で"
              "入れてください。",
              " Enter a corner frequency of 0 or more and an ascending positive "
              "frequency range.");
    I18n::reg("sch_pn_x", "周波数 [Hz]", "Frequency [Hz]");
    I18n::reg("sch_pn_lw", "レーザ線幅 Δν [MHz]", "Laser linewidth [MHz]");
    I18n::reg("sch_pn_res",
              "位相差の標準偏差 σ = %1 rad (σ² = 2π·Δν·τ、τ = %2 ps は"
              "この素子の遅延) / 干渉の可視度 V = %3 / コヒーレンス時間 "
              "τ_c = %4 ns。直交バイアスでの相対強度ゆらぎは %5 "
              "(%6 dB)。",
              "Phase-difference standard deviation sigma = %1 rad "
              "(sigma^2 = 2*pi*dnu*tau, with tau = %2 ps the delay of this "
              "element) / fringe visibility V = %3 / coherence time "
              "tau_c = %4 ns. The relative intensity fluctuation at quadrature "
              "is %5 (%6 dB).");
    I18n::reg("sch_pn_long",
              " 遅延がコヒーレンス時間を超えているので干渉が消えかけています "
              "(V < 0.1) — この動作点の数値は目安です。",
              " The delay exceeds the coherence time, so the fringes are "
              "nearly gone (V < 0.1); the numbers here are indicative only.");
    I18n::reg("sch_pn_nolen",
              "位相雑音は素子の遅延から換算します。リングの周長 / MZI の"
              "アーム長差が 0 なので出せません。",
              "Phase noise is converted from the element delay. The ring "
              "circumference or MZI arm difference is zero, so it cannot be "
              "computed.");
    // 受光器の雑音収支
    I18n::reg("sch_rx_sec", "受光器の雑音収支", "Receiver noise budget");
    I18n::reg("sch_rx_power", "受光パワー [mW]", "Received power [mW]");
    I18n::reg("sch_rx_resp", "受光感度 [A/W]", "Responsivity [A/W]");
    I18n::reg("sch_rx_load", "負荷抵抗 [Ω]", "Load resistance [ohm]");
    I18n::reg("sch_rx_bw", "帯域 [GHz]", "Bandwidth [GHz]");
    I18n::reg("sch_rx_rin", "相対強度雑音 RIN [dB/Hz]", "RIN [dB/Hz]");
    I18n::reg("sch_rx_fmt",
              "光電流 %1 mA / 雑音電流 %2 nA(rms) / SNR %3 dB / NEP %4 pW/√Hz\n"
              "内訳: ショット %5 / 熱 %6 / RIN %7 (電力比)",
              "Photocurrent %1 mA / noise current %2 nA(rms) / SNR %3 dB / "
              "NEP %4 pW/rtHz\nBreakdown: shot %5 / thermal %6 / RIN %7 "
              "(power ratio)");
    I18n::reg("sch_rx_nosnr",
              "雑音項がすべて外れているので SNR は出せません "
              "(ショット / 熱 / RIN のどれかを選んでください)",
              "Every noise term is switched off, so there is no SNR to report "
              "(select shot, thermal or RIN)");
    I18n::reg("sch_rx_bad",
              "受光器の設定が不正です (感度・負荷抵抗・帯域は正の値、"
              "温度は絶対零度より上)",
              "The receiver settings are not valid (responsivity, load and "
              "bandwidth must be positive and the temperature above absolute "
              "zero)");
    I18n::reg("sch_rx_note",
              "▸ ショット 2qIB・熱 4kTB/R_L・RIN rin(RP)²B の定義式そのもの。"
              "温度は上の欄 (熱雑音は絶対温度に比例します)。アバランシェ増倍と"
              "増幅器雑音は含みません。",
              "▸ Shot 2qIB, thermal 4kTB/R_L and RIN rin(RP)^2B, straight from "
              "the definitions. The temperature comes from the field above "
              "(thermal noise scales with the absolute temperature). Avalanche "
              "gain and amplifier noise are not included.");
    I18n::reg("sch_el_0", "導波路", "Waveguide");
    I18n::reg("sch_el_1", "リング共振器", "Ring resonator");
    I18n::reg("sch_el_2", "分布ブラッグ反射鏡 (DBR)", "DBR Mirror");
    I18n::reg("sch_el_2_s", "25 周期", "25 periods");
    I18n::reg("sch_el_3", "マッハツェンダー干渉計 (MZI)", "MZI");
    I18n::reg("sch_el_4", "MMI 1×2", "MMI 1×2");
    I18n::reg("sch_el_4_s", "50:50 の分岐", "50:50 splitter");
    I18n::reg("sch_el_5", "MMI 2×2", "MMI 2×2");
    I18n::reg("sch_el_5_s", "3 dB 結合器", "3dB coupler");
    I18n::reg("sch_el_6", "回折格子結合器", "Grating coupler");
    I18n::reg("sch_el_7", "端面結合器", "Edge coupler");
    I18n::reg("sch_el_7_s", "スポットサイズ変換、−1.5 dB", "SSC, -1.5dB");
    I18n::reg("sch_el_8", "位相器 (熱光学)", "Phase shifter (TO)");
    I18n::reg("sch_el_9", "受光素子 (PD)", "PD detector");
    I18n::reg("sch_el_10", "レーザー光源", "Laser source");
    I18n::reg("sch_el_10_s", "DFB、1550 nm", "DFB 1550nm");
    I18n::reg("sch_el_11", "変調器 (EOM)", "Modulator (EOM)");
    return true;
}();

// 表の中の種類の選択。スクロールのつもりのホイールで種類が変わると、入れた
// 寸法が消えるので、ホイールは表へ渡す
class KindCombo : public QComboBox {
public:
    using QComboBox::QComboBox;
protected:
    void wheelEvent(QWheelEvent *e) override { e->ignore(); }
};

// muted text-sm 相当
QLabel *mutedLabel(const QString &text, QWidget *parent)
{
    auto *l = new QLabel(text, parent);
    l->setWordWrap(true);
    l->setStyleSheet("color:#7A7A7A; font-size:11px;");
    return l;
}

// mock の要素ライブラリ (12 種) をそのまま転記。sub が翻訳キーのものは keyed=true。
struct ElemDef {
    const char *ic;
    const char *name;     // I18n キー
    const char *sub;      // keyed のときは I18n キー
    bool        keyed;
};
const ElemDef kElements[12] = {
    { "⫴",  "sch_el_0",          "sch_el_wg_s",     true  },
    { "⌑",  "sch_el_1",     "R=5μm, Q=15k",    false },
    { "≡",  "sch_el_2",         "sch_el_2_s",      true  },
    { "▷◁", "sch_el_3",                "ΔL=50μm",         false },
    { "⊞",  "sch_el_4",            "sch_el_4_s",  true  },
    { "⊟",  "sch_el_5",            "sch_el_5_s",     true  },
    { "◈",  "sch_el_6",    "-2.8dB @1550",    false },
    { "⊰",  "sch_el_7",       "sch_el_7_s",     true  },
    { "⌬",  "sch_el_8", "Vπ=3.5V",         false },
    { "⚡", "sch_el_9",        "R=0.9 A/W",       false },
    { "☼",  "sch_el_10",       "sch_el_10_s",      true  },
    { "◐",  "sch_el_11",    "sch_el_eom_s",    true  },
};

// 熱光学の定数 (Si @ 1550 nm、室温)。ModeSolverTab / MultiphysicsTab と同値。
const double kToDnDt_Si   = 1.86e-4;   // dn/dT [1/K]
const double kToRefTemp_C = 25.0;      // 基準温度

} // namespace

SchematicTab::SchematicTab(Project *project, QWidget *parent)
    : QScrollArea(parent), m_p(project)
{
    auto *body = new QWidget(this);
    auto *v = new QVBoxLayout(body);
    v->setContentsMargins(8, 8, 8, 8);
    v->setSpacing(8);

    const QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);

    // ── フォトニック回路シミュレーション ───────────────────────────────────
    auto *sSim = new SectionBox(I18n::tr("sch_sim_section"), body);
    sSim->vbox()->addWidget(mutedLabel(I18n::tr("sch_sim_hint"), sSim));
    m_mode = new QComboBox(sSim);
    m_mode->addItem(I18n::tr("sch_mode_freq"));
    m_mode->addItem(I18n::tr("sch_mode_time"));
    m_mode->addItem(I18n::tr("sch_mode_mixed"));
    m_mode->setCurrentIndex(0);              // mock: value="freq"
    m_mode->setObjectName("sch_mode");
    connect(m_mode, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { runCircuitSim(); });
    sSim->form()->addRow(I18n::tr("sch_mode"), m_mode);
    sSim->form()->addRow(mutedLabel(I18n::tr("sch_mode_hint"), sSim));
    v->addWidget(sSim);

    // ── 要素ライブラリ / Element library (3列グリッドのカード) ─────────────
    auto *sLib = new SectionBox(I18n::tr("sch_lib_section"), body);
    sLib->vbox()->addWidget(mutedLabel(I18n::tr("sch_lib_hint"), sLib));
    auto *grid = new QGridLayout();
    grid->setSpacing(6);
    for (int i = 0; i < 12; ++i) {
        const ElemDef &e = kElements[i];
        auto *card = new QFrame(sLib);
        card->setObjectName("elemCard");
        // キャンバスが無くドラッグできないため、掴めるカーソルにしない
        // (mock は cursor:"grab" だが未実装機能を動作済みに見せない — 絶対規則 5)
        card->setCursor(Qt::ArrowCursor);
        card->setStyleSheet(
            "#elemCard { border:1px solid palette(mid); border-radius:3px;"
            " background:palette(alternate-base); }");
        auto *cv = new QVBoxLayout(card);
        cv->setContentsMargins(7, 5, 7, 5);
        cv->setSpacing(1);

        auto *head = new QHBoxLayout();
        head->setSpacing(4);
        auto *ic = new QLabel(QString::fromUtf8(e.ic), card);
        ic->setStyleSheet("font-size:11px; font-weight:600; color:#0078D4;");
        head->addWidget(ic);
        auto *nameL = new QLabel(I18n::tr(e.name), card);
        nameL->setStyleSheet("font-size:11px; font-weight:600;");
        head->addWidget(nameL);
        head->addStretch(1);
        cv->addLayout(head);

        auto *subL = new QLabel(e.keyed ? I18n::tr(e.sub)
                                        : QString::fromUtf8(e.sub), card);
        subL->setStyleSheet("font-size:10px; color:#7A7A7A;");
        subL->setWordWrap(true);
        cv->addWidget(subL);

        grid->addWidget(card, i / 3, i % 3);
    }
    for (int c = 0; c < 3; ++c) grid->setColumnStretch(c, 1);
    sLib->vbox()->addLayout(grid);
    v->addWidget(sLib);

    // ── ネットリスト / Connections ─────────────────────────────────────────
    // 表は Project::photonicNetlist() のビュー。編集は即座にモデルへ書き戻し、
    // .ofdx ("schematic.netlist") へ保存される (固定サンプルではない)。
    auto *sNet = new SectionBox(I18n::tr("sch_net_section"), body);
    m_netFont = mono;
    m_net = new QTableWidget(0, 4, sNet);
    m_net->setHorizontalHeaderLabels({ "#", I18n::tr("sch_col_from"),
                                       I18n::tr("sch_col_to"),
                                       I18n::tr("sch_col_wl") });
    m_net->verticalHeader()->setVisible(false);
    m_net->setColumnWidth(0, 40);
    m_net->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_net->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_net->setMinimumHeight(170);
    sNet->vbox()->addWidget(m_net);
    sNet->vbox()->addWidget(mutedLabel(I18n::tr("sch_net_hint"), sNet));

    auto *netBtns = new QHBoxLayout();
    auto *addBtn = new QPushButton(I18n::tr("sch_net_add"), sNet);
    auto *delBtn = new QPushButton(I18n::tr("sch_net_del"), sNet);
    netBtns->addWidget(addBtn);
    netBtns->addWidget(delBtn);
    auto *loadBtn = new QPushButton(I18n::tr("sch_net_load"), sNet);
    loadBtn->setToolTip(I18n::tr("sch_net_load_tip"));
    netBtns->addWidget(loadBtn);
    netBtns->addStretch(1);
    sNet->vbox()->addLayout(netBtns);
    m_netStatus = mutedLabel(QString(), sNet);
    m_netStatus->setVisible(false);
    sNet->vbox()->addWidget(m_netStatus);
    connect(loadBtn, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(
            this, I18n::tr("sch_net_load"), QString(), I18n::tr("sch_net_filter"));
        if (path.isEmpty()) return;
        const int n = m_p->photonicNetlist().size();
        if (n > 0 && QMessageBox::question(this, I18n::tr("sch_net_load"),
                                           I18n::tr("sch_net_replace").arg(n))
                         != QMessageBox::Yes)
            return;
        loadNetlistFile(path);
    });
    // 表から素子のつながりを辿った結果 (optics/PhotonicCircuit::tracePath)。
    // 分岐や閉路は 1 本の経路にできないので、その理由をそのまま出す。
    m_netPath = new QLabel(sNet);
    m_netPath->setWordWrap(true);
    m_netPath->setStyleSheet("font-size:11px;");
    sNet->vbox()->addWidget(m_netPath);
    v->addWidget(sNet);

    connect(addBtn, &QPushButton::clicked, this, [this] {
        PhotonicNetRow r;
        r.wavelength = QString::fromUtf8("—");
        m_p->photonicNetlist().push_back(r);
        m_p->touch();
        refreshNetlist();
        m_net->setCurrentCell(m_net->rowCount() - 1, 1);
    });
    connect(delBtn, &QPushButton::clicked, this, [this] {
        const int row = m_net->currentRow();
        QVector<PhotonicNetRow> &net = m_p->photonicNetlist();
        if (row < 0 || row >= net.size()) return;
        net.remove(row);
        m_p->touch();
        refreshNetlist();
    });
    connect(m_net, &QTableWidget::itemChanged, this, &SchematicTab::onNetItemChanged);

    // ── 回路全体の応答 (optics/PhotonicNetwork) ────────────────────────────
    {
        auto *sNw = new SectionBox(I18n::tr("sch_nw_section"), body);
        sNw->vbox()->addWidget(mutedLabel(I18n::tr("sch_nw_hint"), sNw));
        m_elems = new QTableWidget(0, 8, sNw);
        m_elems->setObjectName(QStringLiteral("sch_nw_elems"));
        const char *const head[] = { "sch_nw_name", "sch_nw_type", "sch_nw_len",
                                     "sch_nw_ratio", "sch_nw_loss", "sch_nw_phase",
                                     "sch_nw_ports", "sch_nw_file" };
        for (int c = 0; c < 8; ++c)
            m_elems->setHorizontalHeaderItem(c, new QTableWidgetItem(I18n::tr(head[c])));
        m_elems->horizontalHeaderItem(2)->setToolTip(I18n::tr("sch_nw_len_tip"));
        m_elems->horizontalHeaderItem(3)->setToolTip(I18n::tr("sch_nw_ratio_tip"));
        m_elems->horizontalHeaderItem(4)->setToolTip(I18n::tr("sch_nw_loss_tip"));
        m_elems->horizontalHeaderItem(6)->setToolTip(I18n::tr("sch_nw_ports_tip"));
        m_elems->verticalHeader()->setVisible(false);
        m_elems->setColumnWidth(1, 170);
        for (int c = 2; c < 6; ++c) m_elems->setColumnWidth(c, 80);
        m_elems->setColumnWidth(6, 220);
        m_elems->horizontalHeader()->setStretchLastSection(true);
        m_elems->setMinimumHeight(230);
        sNw->vbox()->addWidget(m_elems);
        connect(m_elems, &QTableWidget::itemChanged, this,
                [this](QTableWidgetItem *it) { onElementChanged(it->row()); });
        m_netProblems = new QLabel(sNw);
        m_netProblems->setObjectName(QStringLiteral("sch_nw_problems"));
        m_netProblems->setWordWrap(true);
        m_netProblems->setStyleSheet("color:#D13438; font-size:11px;");
        sNw->vbox()->addWidget(m_netProblems);
        auto *run = new QHBoxLayout();
        run->addWidget(new QLabel(I18n::tr("sch_nw_input"), sNw));
        m_netInput = new QComboBox(sNw);
        m_netInput->setObjectName(QStringLiteral("sch_nw_input"));
        m_netInput->setMinimumWidth(120);
        run->addWidget(m_netInput);
        m_netRun = new QPushButton(I18n::tr("sch_nw_run"), sNw);
        m_netRun->setObjectName(QStringLiteral("sch_nw_run"));
        run->addWidget(m_netRun);
        auto *pick = new QPushButton(I18n::tr("sch_nw_pick"), sNw);
        pick->setToolTip(I18n::tr("sch_nw_pick_tip"));
        pick->setEnabled(false);
        run->addWidget(pick);
        connect(m_elems, &QTableWidget::currentCellChanged, this,
                [pick](int row, int, int, int) { pick->setEnabled(row >= 0); });
        connect(pick, &QPushButton::clicked, this, [this] {
            const int row = m_elems->currentRow();
            if (row < 0) return;
            const QString path = QFileDialog::getOpenFileName(
                this, I18n::tr("sch_nw_pick"), QString(),
                QStringLiteral("Touchstone (*.s1p *.s2p *.s3p *.s4p *.s5p *.s6p *.s7p "
                               "*.s8p *.snp);;") + I18n::tr("flt_all"));
            if (!path.isEmpty()) assignSParameters(m_elems->item(row, 0)->text(), path);
        });
        run->addStretch(1);
        sNw->vbox()->addLayout(run);
        connect(m_netRun, &QPushButton::clicked, this, &SchematicTab::runNetwork);
        connect(m_netInput, QOverload<int>::of(&QComboBox::activated), this,
                [this](int) { clearNetwork(); });
        m_netPlot = new MiniPlot(sNw);
        m_netPlot->setObjectName(QStringLiteral("sch_nw_plot"));
        m_netPlot->setMinimumHeight(200);
        m_netPlot->setLabels(I18n::tr("sch_pc_x"), I18n::tr("sch_pc_y"));
        m_netPlot->setVisible(false);
        sNw->vbox()->addWidget(m_netPlot);
        m_netResult = new QLabel(sNw);
        m_netResult->setObjectName(QStringLiteral("sch_nw_result"));
        m_netResult->setWordWrap(true);
        m_netResult->setTextInteractionFlags(Qt::TextSelectableByMouse);
        sNw->vbox()->addWidget(m_netResult);
        sNw->vbox()->addWidget(mutedLabel(I18n::tr("sch_nw_note"), sNw));
        v->addWidget(sNw);
    }

    // ── 素子応答 (S 行列) ──────────────────────────────────────────────────
    {
        auto *sec = new SectionBox(I18n::tr("sch_pc_section"), body);
        auto *hint = new QLabel(I18n::tr("sch_pc_hint"), sec);
        hint->setWordWrap(true);
        hint->setStyleSheet("color:palette(mid);");
        sec->vbox()->addWidget(hint);
        auto *form = new QFormLayout();
        form->setContentsMargins(0, 0, 0, 0);
        form->setHorizontalSpacing(8);
        form->setVerticalSpacing(4);
        auto spin = [&](double lo, double hi, double v, int dec, double step) {
            auto *w = new QDoubleSpinBox(sec);
            w->setRange(lo, hi);
            w->setDecimals(dec);
            w->setSingleStep(step);
            w->setValue(v);
            w->setMaximumWidth(130);
            return w;
        };
        m_device = new QComboBox(sec);
        m_device->addItem(I18n::tr("sch_pc_ring_ap"));
        m_device->addItem(I18n::tr("sch_pc_ring_ad"));
        m_device->addItem(I18n::tr("sch_pc_mzi"));
        form->addRow(I18n::tr("sch_pc_device"), m_device);
        m_neff = spin(1.0, 5.0, 2.44, 4, 0.01);
        m_ng   = spin(1.0, 8.0, 4.2, 4, 0.01);
        m_loss = spin(0.0, 100.0, 2.0, 3, 0.1);
        form->addRow(I18n::tr("sch_pc_neff"), m_neff);
        form->addRow(I18n::tr("sch_pc_ng"), m_ng);
        form->addRow(I18n::tr("sch_pc_loss"), m_loss);
        m_radius = spin(0.5, 1000.0, 10.0, 3, 0.5);
        m_k1 = spin(0.0, 1.0, 0.25, 4, 0.01);
        m_k2 = spin(0.0, 1.0, 0.25, 4, 0.01);
        form->addRow(I18n::tr("sch_pc_radius"), m_radius);
        form->addRow(I18n::tr("sch_pc_k1"), m_k1);
        form->addRow(I18n::tr("sch_pc_k2"), m_k2);
        m_dL = spin(0.1, 100000.0, 100.0, 3, 1.0);
        m_shift = spin(-100.0, 100.0, 0.0, 4, 0.1);
        form->addRow(I18n::tr("sch_pc_dl"), m_dL);
        form->addRow(I18n::tr("sch_pc_shift"), m_shift);
        auto *range = new QHBoxLayout();
        m_lam1 = spin(200.0, 20000.0, 1540.0, 3, 1.0);
        m_lam2 = spin(200.0, 20000.0, 1560.0, 3, 1.0);
        m_points = new QSpinBox(sec);
        m_points->setRange(11, 200001);
        m_points->setValue(4001);
        m_points->setMaximumWidth(110);
        range->addWidget(m_lam1);
        range->addWidget(new QLabel(QStringLiteral("〜"), sec));
        range->addWidget(m_lam2);
        range->addSpacing(8);
        range->addWidget(new QLabel(I18n::tr("sch_pc_points"), sec));
        range->addWidget(m_points);
        range->addStretch(1);
        form->addRow(I18n::tr("sch_pc_range"), range);
        sec->vbox()->addLayout(form);
        // 混合モードの駆動 (そのモードのときだけ出す)
        m_mxBox = new QWidget(sec);
        m_mxBox->setObjectName("sch_mx_box");
        auto *mx = new QFormLayout(m_mxBox);
        mx->setContentsMargins(0, 6, 0, 0);
        mx->setHorizontalSpacing(8);
        mx->setVerticalSpacing(4);
        mx->addRow(new QLabel(I18n::tr("sch_mx_title"), m_mxBox));
        m_mxPower = spin(0.0001, 1000.0, 1.0, 4, 0.1);
        m_mxLam = spin(200.0, 20000.0, 1550.0, 4, 0.01);
        m_mxLam->setObjectName("sch_mx_lam");
        m_mxLam->setEnabled(false);
        m_mxAuto = new QCheckBox(I18n::tr("sch_mx_auto"), m_mxBox);
        m_mxAuto->setObjectName("sch_mx_auto");
        m_mxAuto->setToolTip(I18n::tr("sch_mx_auto_tip"));
        m_mxAuto->setChecked(true);
        auto *lamRow = new QHBoxLayout();
        lamRow->addWidget(m_mxLam);
        lamRow->addWidget(m_mxAuto);
        lamRow->addStretch(1);
        m_mxVpi = spin(0.001, 1000.0, 2.0, 3, 0.1);
        m_mxLen = spin(0.001, 1000.0, 2.0, 3, 0.1);
        m_mxBias = spin(-1000.0, 1000.0, 0.0, 3, 0.5);
        m_mxVpp = spin(0.001, 1000.0, 4.0, 3, 0.5);
        m_mxRate = spin(0.001, 1000.0, 1.0, 3, 1.0);   // 受光回路の既定 1 GHz に合う速さ
        m_mxBw = spin(0.0, 10000.0, 20.0, 3, 1.0);
        mx->addRow(I18n::tr("sch_mx_power"), m_mxPower);
        mx->addRow(I18n::tr("sch_mx_lam"), lamRow);
        mx->addRow(I18n::tr("sch_mx_vpi"), m_mxVpi);
        mx->addRow(I18n::tr("sch_mx_len"), m_mxLen);
        mx->addRow(I18n::tr("sch_mx_bias"), m_mxBias);
        mx->addRow(I18n::tr("sch_mx_vpp"), m_mxVpp);
        mx->addRow(I18n::tr("sch_mx_rate"), m_mxRate);
        mx->addRow(I18n::tr("sch_mx_bw"), m_mxBw);
        mx->addRow(mutedLabel(I18n::tr("sch_mx_note"), m_mxBox));
        for (QDoubleSpinBox *w : { m_mxPower, m_mxLam, m_mxVpi, m_mxLen, m_mxBias,
                                   m_mxVpp, m_mxRate, m_mxBw }) {
            w->setKeyboardTracking(false);
            connect(w, &QDoubleSpinBox::valueChanged, this, [this](double) { runCircuitSim(); });
        }
        connect(m_mxAuto, &QCheckBox::toggled, this, [this](bool on) {
            m_mxLam->setEnabled(!on);
            runCircuitSim();
        });
        sec->vbox()->addWidget(m_mxBox);
        auto *run = new QPushButton(I18n::tr("sch_pc_run"), sec);
        connect(run, &QPushButton::clicked, this, &SchematicTab::runCircuitSim);
        sec->vbox()->addWidget(run);
        m_spectrum = new MiniPlot(sec);
        m_spectrum->setLabels(I18n::tr("sch_pc_x"), I18n::tr("sch_pc_y"));
        m_spectrum->setMinimumHeight(180);
        sec->vbox()->addWidget(m_spectrum);
        m_simResult = new QLabel(sec);
        m_simResult->setObjectName("sch_sim_result");
        m_simResult->setWordWrap(true);
        sec->vbox()->addWidget(m_simResult);
        auto *note = new QLabel(I18n::tr("sch_pc_note"), sec);
        note->setWordWrap(true);
        note->setStyleSheet("font-size:11px; color:palette(mid);");
        sec->vbox()->addWidget(note);
        v->addWidget(sec);
        // runCircuitSim() はここでは呼ばない。熱光学シフトが「ノイズ・温度
        // 効果」セクション (この下で組み立てる) の温度を読むため、ここで
        // 呼ぶとまだ存在しないウィジェットを触ることになる。
        // コンストラクタの最後にまとめて呼ぶ。
    }

    // ── ノイズ・温度効果 ───────────────────────────────────────────────────
    auto *sNo = new SectionBox(I18n::tr("sch_noise_section"), body);
    m_shot = new QCheckBox(I18n::tr("sch_shot"), sNo);
    m_shot->setChecked(true);
    m_thermal = new QCheckBox(I18n::tr("sch_thermal"), sNo);
    m_thermal->setChecked(true);
    auto *n1 = new QHBoxLayout();
    n1->addWidget(m_shot);
    n1->addWidget(m_thermal);
    n1->addStretch(1);
    sNo->vbox()->addLayout(n1);

    m_rin   = new QCheckBox(I18n::tr("sch_rin"), sNo);
    m_phase = new QCheckBox(I18n::tr("sch_phase"), sNo);
    m_phase->setObjectName(QStringLiteral("sch_phase"));
    auto *n2 = new QHBoxLayout();
    n2->addWidget(m_rin);
    n2->addWidget(m_phase);
    n2->addStretch(1);
    sNo->vbox()->addLayout(n2);

    m_temp = new QLineEdit("25", sNo);
    m_temp->setMaximumWidth(60);
    auto *tRow = new QHBoxLayout();
    tRow->addWidget(m_temp);
    tRow->addWidget(new QLabel(QString::fromUtf8("°C"), sNo));
    tRow->addStretch(1);
    sNo->form()->addRow(I18n::tr("sch_temp"), tRow);

    m_toShift = new QCheckBox(I18n::tr("sch_to_shift"), sNo);
    m_toShift->setChecked(true);
    sNo->form()->addRow(m_toShift);
    // 位相雑音は素子の遅延とレーザ線幅から換算する (optics/PhaseNoise)。
    // 遅延は素子応答と同じ値を使うので、2 つの節が食い違うことはない。
    m_lineWidth = new QLineEdit(QStringLiteral("1.0"), sNo);
    m_lineWidth->setMaximumWidth(90);
    sNo->form()->addRow(I18n::tr("sch_pn_lw"), m_lineWidth);
    m_phaseResult = mutedLabel(QString(), sNo);
    m_phaseResult->setWordWrap(true);
    m_phaseResult->setObjectName(QStringLiteral("sch_pn_res"));
    sNo->form()->addRow(m_phaseResult);
    connect(m_phase, &QCheckBox::toggled,
            this, &SchematicTab::updatePhaseNoise);
    connect(m_lineWidth, &QLineEdit::textChanged,
            this, [this](const QString &) { updatePhaseNoise(); });
    // 周波数ごとの分布 (1/f 雑音を含む)
    auto pnEdit = [this, sNo](const char *initial, const char *name) {
        auto *e = new QLineEdit(QString::fromLatin1(initial), sNo);
        e->setObjectName(QString::fromLatin1(name));
        e->setMaximumWidth(90);
        connect(e, &QLineEdit::textChanged,
                this, [this](const QString &) { updatePhaseNoise(); });
        return e;
    };
    m_pnCorner = pnEdit("0", "sch_pn_fc");
    m_pnCorner->setToolTip(I18n::tr("sch_pn_fc_tip"));
    m_pnF1 = pnEdit("1", "sch_pn_f1");
    m_pnF2 = pnEdit("1e7", "sch_pn_f2");
    sNo->form()->addRow(I18n::tr("sch_pn_fc"), m_pnCorner);
    auto *pnBand = new QHBoxLayout();
    pnBand->addWidget(m_pnF1);
    pnBand->addWidget(new QLabel(QString::fromUtf8("〜"), sNo));
    pnBand->addWidget(m_pnF2);
    pnBand->addStretch(1);
    sNo->form()->addRow(I18n::tr("sch_pn_band"), pnBand);
    m_pnPlot = new MiniPlot(sNo);
    m_pnPlot->setObjectName(QStringLiteral("sch_pn_plot"));
    m_pnPlot->setMinimumHeight(180);
    m_pnPlot->setXTickPow10(true);
    m_pnPlot->setLabels(I18n::tr("sch_pn_x"), QStringLiteral("RIN [dB/Hz]"));
    sNo->vbox()->addWidget(m_pnPlot);
    v->addWidget(sNo);

    // ── 受光器の雑音収支 (core/ReceiverNoise) ──────────────────────────────
    auto *sRx = new SectionBox(I18n::tr("sch_rx_sec"), body);
    auto mkEdit = [sRx](const char *initial) {
        auto *e = new QLineEdit(QString::fromLatin1(initial), sRx);
        e->setMaximumWidth(90);
        return e;
    };
    m_rxPower = mkEdit("1.0");
    m_rxResp  = mkEdit("0.9");
    m_rxLoad  = mkEdit("50");
    m_rxBw    = mkEdit("1.0");
    m_rxRin   = mkEdit("-155");
    sRx->form()->addRow(I18n::tr("sch_rx_power"), m_rxPower);
    sRx->form()->addRow(I18n::tr("sch_rx_resp"), m_rxResp);
    sRx->form()->addRow(I18n::tr("sch_rx_load"), m_rxLoad);
    sRx->form()->addRow(I18n::tr("sch_rx_bw"), m_rxBw);
    sRx->form()->addRow(I18n::tr("sch_rx_rin"), m_rxRin);
    m_rxResult = new QLabel(sRx);
    m_rxResult->setWordWrap(true);
    sRx->vbox()->addWidget(m_rxResult);
    sRx->vbox()->addWidget(mutedLabel(I18n::tr("sch_rx_note"), sRx));
    v->addWidget(sRx);

    // 雑音項のチェック・温度・受光器の設定はすべて雑音収支へ入る。
    // 温度は熱光学シフト (素子応答) にも効くので両方を更新する。
    for (QCheckBox *c : { m_shot, m_thermal, m_rin })
        connect(c, &QCheckBox::toggled, this,
                [this](bool) { updateNoiseBudget(); });
    for (QLineEdit *e : { m_rxPower, m_rxResp, m_rxLoad, m_rxBw, m_rxRin })
        connect(e, &QLineEdit::editingFinished, this,
                [this] { updateNoiseBudget(); });
    connect(m_temp, &QLineEdit::editingFinished, this, [this] {
        runCircuitSim();        // 熱光学シフト
        updateNoiseBudget();    // 熱雑音
    });
    connect(m_toShift, &QCheckBox::toggled, this,
            [this](bool) { runCircuitSim(); });

    v->addStretch(1);
    // 全セクションを組み立ててから初回の応答を出す (熱光学シフト込み)
    runCircuitSim();
    updateNoiseBudget();

    setWidget(body);
    setWidgetResizable(true);
    setFrameShape(QFrame::NoFrame);

    connect(project, &Project::loaded, this, &SchematicTab::refreshNetlist);
    refreshNetlist();
}

bool SchematicTab::loadNetlistFile(const QString &path)
{
    PhotonicNetlist n;
    QString err;
    const QString name = QFileInfo(path).fileName();
    m_netStatus->setVisible(true);
    if (!PhotonicNetlistIO::load(path, n, &err)) {
        m_netStatus->setText(I18n::tr("sch_net_loadfail").arg(name, err));
        return false;
    }
    m_p->photonicNetlist() = n.rows;
    m_p->photonicElements() = n.elements;
    m_p->touch();
    refreshNetlist();
    QString msg = I18n::tr("sch_net_loaded").arg(name).arg(n.instances)
                      .arg(n.rows.size());
    if (!n.input.isEmpty()) msg += I18n::tr("sch_net_dir").arg(n.input);
    for (const QString &w : n.warnings) msg += QStringLiteral("\n⚠ ") + w;
    m_netStatus->setText(msg);
    return true;
}

// モデル → 表 (m_updating ガード付き。行数が変わるので毎回作り直す)
void SchematicTab::refreshNetlist()
{
    // 表を作り直したら経路表示も更新する (呼び忘れを作らない)
    struct PathSync {
        SchematicTab *t;
        ~PathSync() { t->refreshNetPath(); t->refreshElements(); }
    } sync{ this };
    m_updating = true;
    const QVector<PhotonicNetRow> &net = m_p->photonicNetlist();
    m_net->setRowCount(net.size());
    for (int i = 0; i < net.size(); ++i) {
        const PhotonicNetRow &r = net[i];
        auto *no = new QTableWidgetItem(QString::number(i + 1));
        no->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        no->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable |
                     Qt::ItemIsUserCheckable);
        no->setCheckState(r.enabled ? Qt::Checked : Qt::Unchecked);
        m_net->setItem(i, 0, no);
        m_net->setItem(i, 1, new QTableWidgetItem(r.from));
        m_net->setItem(i, 2, new QTableWidgetItem(r.to));
        auto *wl = new QTableWidgetItem(r.wavelength);
        wl->setFont(m_netFont);
        m_net->setItem(i, 3, wl);
    }
    m_updating = false;
}

// 表 → モデル (1 セル分)
void SchematicTab::onNetItemChanged(QTableWidgetItem *item)
{
    if (m_updating || !item) return;
    const int row = item->row();
    QVector<PhotonicNetRow> &net = m_p->photonicNetlist();
    if (row < 0 || row >= net.size()) return;
    switch (item->column()) {
    case 0: net[row].enabled = (item->checkState() == Qt::Checked); break;
    case 1: net[row].from = item->text(); break;
    case 2: net[row].to = item->text(); break;
    case 3: net[row].wavelength = item->text(); break;
    default: return;
    }
    m_p->touch();
    refreshNetPath();
    refreshElements();
}

optics::Waveguide SchematicTab::currentWaveguide(double *shift_nm) const
{
    using namespace ofd::optics;
    Waveguide wg;
    wg.neff = m_neff->value();
    wg.ng = m_ng->value();
    wg.lambda0_nm = 0.5 * (m_lam1->value() + m_lam2->value());
    wg.loss_dBcm = m_loss->value();
    if (shift_nm) *shift_nm = 0.0;

    // 熱光学シフト — 「ノイズ・温度効果」の温度と有効化チェックを実際に読む。
    // neff(T) = neff + (dn/dT)(T − 25 ℃)。Si の dn/dT = 1.86e-4 /K。
    // 共振は Δλ = λ·Δn/ng だけ長波長側へ動く (掃引結果に現れる)。
    if (m_toShift && m_toShift->isChecked() && m_temp) {
        bool tok = false;
        const double tC = m_temp->text().trimmed().toDouble(&tok);
        if (tok) {
            const double dT = tC - kToRefTemp_C;
            wg.neff = thermoOpticNeff(wg.neff, kToDnDt_Si, tC, kToRefTemp_C);
            if (shift_nm)
                *shift_nm = thermoOpticShift_nm(wg.lambda0_nm, kToDnDt_Si, dT, wg.ng);
        }
    }
    return wg;
}

// ── 回路全体の応答 ─────────────────────────────────────────────────────────
void SchematicTab::clearNetwork()
{
    if (!m_netPlot) return;
    m_netPlot->setVisible(false);
    m_netResult->clear();
}

void SchematicTab::refreshElements()
{
    if (!m_elems) return;
    clearNetwork();
    const bool was = m_updating;
    m_updating = true;
    const QVector<PhotonicElementRow> rows = pelem::elements(*m_p);
    m_elems->setRowCount(0);
    m_elems->setRowCount(rows.size());
    for (int i = 0; i < rows.size(); ++i) {
        const PhotonicElementRow &r = rows[i];
        const optics::PartKind kind = pelem::kindOf(r.type);
        m_elems->setItem(i, 0, tabhelp::roItem(r.name));
        auto *type = new KindCombo(m_elems);
        for (int k = 0; k <= int(optics::PartKind::Data); ++k) {
            const QString key = pelem::kindKey(optics::PartKind(k));
            type->addItem(I18n::tr(("sch_nw_k_" + (key.isEmpty() ? QStringLiteral("unknown")
                                                                 : key)).toUtf8()), key);
        }
        type->setCurrentIndex(type->findData(r.type) < 0 ? 0 : type->findData(r.type));
        connect(type, QOverload<int>::of(&QComboBox::activated), this,
                [this, i](int) { onElementChanged(i); });
        m_elems->setCellWidget(i, 1, type);
        const bool body = kind != optics::PartKind::Unknown
                          && kind != optics::PartKind::Terminal;
        const auto cell = [&](int col, bool used, double v) {
            const QString text = !used ? QStringLiteral("—")
                                 : std::isfinite(v) ? QString::number(v, 'g', 8)
                                                    : I18n::tr("sch_nw_unset");
            auto *it = used ? new QTableWidgetItem(text) : tabhelp::roItem(text);
            if (used && !std::isfinite(v)) it->setForeground(QColor("#D13438"));
            m_elems->setItem(i, col, it);
        };
        cell(2, optics::partUsesLength(kind), r.length_um);
        cell(3, optics::partUsesRatio(kind), r.ratio);
        cell(4, body, r.loss_dB);
        cell(5, optics::partUsesPhase(kind), r.phase_rad);
        const QString ports = pelem::portText(*m_p, r);
        const bool file = kind == optics::PartKind::Data;
        m_elems->setItem(i, 6, optics::partPortCount(kind) > 2 || !ports.isEmpty()
                                   ? new QTableWidgetItem(ports)
                                   : tabhelp::roItem(QStringLiteral("—")));
        auto *path = tabhelp::roItem(!file ? QStringLiteral("—")
                                     : r.file.isEmpty() ? I18n::tr("sch_nw_unset")
                                                        : QFileInfo(r.file).fileName());
        path->setToolTip(r.file);
        if (file && r.file.isEmpty()) path->setForeground(QColor("#D13438"));
        m_elems->setItem(i, 7, path);
    }

    const pelem::Circuit c = pelem::circuit(*m_p);
    const QString keep = m_netInput->currentText();
    m_netInput->clear();
    m_netInput->addItems(c.terminals);
    if (c.terminals.contains(keep)) m_netInput->setCurrentText(keep);
    m_netRun->setEnabled(c.problems.isEmpty());
    QStringList todo = c.problems.mid(0, 6);
    if (c.problems.size() > todo.size())
        todo << I18n::tr("sch_nw_more").arg(c.problems.size() - todo.size());
    m_netProblems->setVisible(!todo.isEmpty());
    m_netProblems->setText(I18n::tr("sch_nw_todo") + '\n' + todo.join('\n'));
    m_updating = was;
}

void SchematicTab::assignSParameters(const QString &name, const QString &path)
{
    PhotonicElementRow r;
    r.name = name;
    r.type = pelem::kindKey(optics::PartKind::Data);
    r.file = path;
    storeElement(r);
    refreshElements();
}

void SchematicTab::storeElement(const PhotonicElementRow &r)
{
    QVector<PhotonicElementRow> &all = m_p->photonicElements();
    const auto at = std::find_if(all.begin(), all.end(),
                                 [&](const PhotonicElementRow &e) { return e.name == r.name; });
    if (at != all.end()) *at = r; else all.push_back(r);
    m_p->touch();
}

void SchematicTab::onElementChanged(int row)
{
    if (m_updating || row < 0 || row >= m_elems->rowCount()) return;
    const QVector<PhotonicElementRow> shown = pelem::elements(*m_p);
    if (row >= shown.size()) return;
    PhotonicElementRow r = shown[row];
    const QString type = qobject_cast<QComboBox *>(m_elems->cellWidget(row, 1))
                             ->currentData().toString();
    if (type != r.type) {
        // 種類を替えたら、その種類で意味の変わる値は持ち越さない
        const QString name = r.name;
        r = PhotonicElementRow();
        r.name = name;
        r.type = type;
    } else {
        const auto read = [&](int col, double &to) {
            bool ok = false;
            const QTableWidgetItem *it = m_elems->item(row, col);
            const double v = it ? it->text().trimmed().toDouble(&ok) : 0.0;
            if (it && (it->flags() & Qt::ItemIsEditable))
                to = ok ? v : std::numeric_limits<double>::quiet_NaN();
        };
        read(2, r.length_um);
        read(3, r.ratio);
        read(4, r.loss_dB);
        read(5, r.phase_rad);
        const QString ports = m_elems->item(row, 6)->text().trimmed();
        if ((m_elems->item(row, 6)->flags() & Qt::ItemIsEditable)
            && ports != pelem::portText(*m_p, shown[row]))
            r.ports = ports;
    }
    storeElement(r);
    // 編集中のセルを作り直さないよう、イベントの処理が終わってから更新する
    QMetaObject::invokeMethod(this, [this] { refreshElements(); }, Qt::QueuedConnection);
}

void SchematicTab::runNetwork()
{
    using namespace ofd::optics;
    clearNetwork();
    const pelem::Circuit c = pelem::circuit(*m_p);
    if (!c.problems.isEmpty()) { refreshElements(); return; }
    PhotonicNetwork net;
    net.build(c.parts, c.joints);
    const int kMaxPorts = 600;
    if (net.ports() > kMaxPorts) {
        m_netResult->setText(I18n::tr("sch_nw_big").arg(net.ports()).arg(kMaxPorts));
        return;
    }
    const double l1 = m_lam1->value(), l2 = m_lam2->value();
    if (!(l2 > l1)) { m_netResult->setText(QStringLiteral("λ1 < λ2")); return; }
    QStringList warn;
    for (const NetPart &part : c.parts) {
        if (part.kind != PartKind::Data) continue;
        const QString name = QString::fromStdString(part.name);
        if (part.data->at(l1).empty() || part.data->at(l2).empty()) {
            m_netResult->setText(I18n::tr("sch_nw_range")
                .arg(name).arg(part.data->lambdaMin_nm(), 0, 'f', 3)
                .arg(part.data->lambdaMax_nm(), 0, 'f', 3));
            return;
        }
        double mean = 0.0, largest = 0.0;
        part.data->phaseStep(&mean, &largest);
        if (largest > 0.5 * M_PI)
            warn << I18n::tr("sch_nw_coarse").arg(name)
                        .arg(largest * 180.0 / M_PI, 0, 'f', 0);
        else if (mean > 1e-9) warn << I18n::tr("sch_nw_conj").arg(name);
    }
    int input = -1;
    bool mirror = false;
    QVector<int> outs;
    for (size_t i = 0; i < c.parts.size(); ++i) {
        mirror = mirror || c.parts[i].kind == PartKind::Reflector
                 || c.parts[i].kind == PartKind::Data;
        if (c.parts[i].kind != PartKind::Terminal) continue;
        if (QString::fromStdString(c.parts[i].name) == m_netInput->currentText())
            input = int(i);
        else outs << int(i);
    }
    if (input < 0) return;
    if (mirror) outs << input;              // 反射が起こり得る回路だけ
    const Waveguide wg = currentWaveguide();
    const int n = m_points->value();

    struct Out { double max = -1e300, min = 1e300, atMax = 0, atMin = 0; };
    QVector<Out> stat(outs.size());
    QVector<MiniSeries> lines(outs.size());
    static const char *const colors[] = { "#0078D4", "#D13438", "#107C10", "#8764B8",
                                          "#CA5010", "#038387" };
    QStringList names;
    for (int k = 0; k < outs.size(); ++k) {
        const QString name = QString::fromStdString(c.parts[size_t(outs[k])].name);
        names << (outs[k] == input ? I18n::tr("sch_nw_refl").arg(name) : name);
        lines[k].label = names[k];
        lines[k].color = QColor(colors[k % 6]);
        lines[k].dashed = k >= 6;
    }
    QGuiApplication::setOverrideCursor(Qt::WaitCursor);
    bool ok = true;
    for (int i = 0; ok && i < n; ++i) {
        const double lam = l1 + (l2 - l1) * i / (n - 1);
        const std::vector<cplx> b = net.solve(wg, lam, input);
        ok = !b.empty();
        for (int k = 0; ok && k < outs.size(); ++k) {
            const double p = std::norm(b[size_t(outs[k])]);
            const double db = std::max(-100.0, p > 0 ? 10.0 * std::log10(p) : -100.0);
            lines[k].pts.append(QPointF(lam, db));
            if (db > stat[k].max) { stat[k].max = db; stat[k].atMax = lam; }
            if (db < stat[k].min) { stat[k].min = db; stat[k].atMin = lam; }
        }
    }
    const double mid = 0.5 * (l1 + l2);
    const std::vector<cplx> centre = ok ? net.solve(wg, mid, input) : std::vector<cplx>();
    QGuiApplication::restoreOverrideCursor();
    if (centre.empty()) { m_netResult->setText(I18n::tr("sch_nw_fail")); return; }

    double total = 0.0;
    QStringList at, text;
    for (int k = 0; k < outs.size(); ++k) {
        const double p = std::norm(centre[size_t(outs[k])]);
        total += p;
        at << QStringLiteral("%1 %2 dB").arg(names[k],
              p > 1e-10 ? QString::number(10.0 * std::log10(p), 'f', 2)
                        : QStringLiteral("< -100"));
    }
    text << I18n::tr("sch_nw_res").arg(mid, 0, 'f', 3).arg(at.join(QStringLiteral(", ")))
                .arg(total * 100.0, 0, 'f', 1);
    const auto db = [](double v) {
        return v <= -100.0 ? QStringLiteral("< -100") : QString::number(v, 'f', 2);
    };
    // 光が来ない端子は図と内訳から外す (−100 dB の線は縦軸を潰すだけ)
    QVector<MiniSeries> visible;
    for (int k = 0; k < outs.size(); ++k) {
        if (stat[k].max <= -100.0) continue;
        visible << lines[k];
        text << I18n::tr("sch_nw_res_peak")
                    .arg(names[k], db(stat[k].max), QString::number(stat[k].atMax, 'f', 3),
                         db(stat[k].min), QString::number(stat[k].atMin, 'f', 3));
    }
    if (net.openPorts() > 0) text << I18n::tr("sch_nw_open").arg(net.openPorts());
    m_netResult->setText((text + warn).join('\n'));
    m_netPlot->setSeries(visible);
    m_netPlot->setVisible(!visible.isEmpty());
}

// 素子の S 行列 → 波長掃引 → 指標。数字が読めないときは理由を出す。
void SchematicTab::runCircuitSim()
{
    using namespace ofd::optics;
    if (!m_spectrum || !m_simResult) return;
    const double l1 = m_lam1->value(), l2 = m_lam2->value();
    const int n = m_points->value();
    if (!(l2 > l1)) { m_simResult->setText(QStringLiteral("λ1 < λ2")); return; }

    double shift_nm = 0.0;
    const Waveguide wg = currentWaveguide(&shift_nm);
    clearNetwork();          // 回路全体の結果も同じ設定から作っている

    m_mxBox->setVisible(m_mode->currentIndex() == 2);
    if (m_mode->currentIndex() == 2) {
        showMixed(wg);
        return;
    }

    std::vector<SweepPoint> sweep;
    double length_um = 0.0;
    const int dev = m_device->currentIndex();
    if (dev <= 1) {
        RingResonator ring;
        ring.wg = wg;
        ring.radius_um = m_radius->value();
        ring.kappa1 = m_k1->value();
        ring.kappa2 = (dev == 1) ? m_k2->value() : 0.0;
        length_um = ring.circumference_um();
        sweep = sweepRing(ring, l1, l2, n);
    } else {
        MachZehnder mzi;
        mzi.wg = wg;
        mzi.length1_um = 100.0;
        mzi.length2_um = 100.0 + m_dL->value();
        mzi.phaseShift_rad = m_shift->value();
        length_um = m_dL->value();
        sweep = sweepMzi(mzi, l1, l2, n);
    }

    // 位相雑音は同じ素子の遅延を使うので、素子が変わったら作り直す
    m_pnDelay_s = wg.ng * (length_um * 1e-6) / 299792458.0;
    updatePhaseNoise();

    // ── 時間領域モード — 同じ素子の H(λ) からインパルス応答を作る ────────
    // 周波数掃引と**同じ素子・同じ設定**から作るので、2 つのモードが
    // 食い違うことはない。
    if (m_mode && m_mode->currentIndex() == 1) {
        showTimeDomain(wg, length_um, dev);
        return;
    }

    QVector<QPointF> thr, drp;
    thr.reserve(int(sweep.size()));
    for (const SweepPoint &p : sweep) {
        thr.push_back(QPointF(p.lambda_nm, p.through_dB));
        if (p.drop_dB > -299.0) drp.push_back(QPointF(p.lambda_nm, p.drop_dB));
    }
    QVector<MiniSeries> series;
    MiniSeries a; a.pts = thr; a.color = QColor("#0078D4"); a.label = "through";
    series.push_back(a);
    if (!drp.isEmpty()) {
        MiniSeries b; b.pts = drp; b.color = QColor("#E8A33D"); b.label = "drop";
        series.push_back(b);
    }
    m_spectrum->setLabels(I18n::tr("sch_pc_x"), I18n::tr("sch_pc_y"));
    m_spectrum->setSeries(series);

    const ResonatorMetrics m = analyseSweep(sweep);
    const double fsrTheory = analyticFsr_nm(0.5 * (l1 + l2), wg.ng, length_um);
    if (m.valid && m.fsr_nm > 0.0) {
        m_simResult->setText(I18n::tr("sch_pc_res")
            .arg(m.fsr_nm, 0, 'g', 5).arg(fsrTheory, 0, 'g', 5)
            .arg(m.fwhm_nm, 0, 'g', 4)
            .arg(m.qFactor, 0, 'f', 0)
            .arg(m.finesse, 0, 'f', 1)
            .arg(m.extinction_dB, 0, 'f', 2)
            .arg(m.resonance_nm, 0, 'g', 7));
    } else {
        m_simResult->setText(I18n::tr("sch_pc_partial")
            .arg(m.extinction_dB, 0, 'f', 2)
            .arg(QString::fromStdString(m.note)));
    }
    // 熱光学シフトを効かせたときは、その量を結果へ添える (効いたことが
    // 数字で分かるように — 内部で静かに変えて終わりにしない)
    if (shift_nm != 0.0)
        m_simResult->setText(m_simResult->text() + QLatin1Char('\n')
                             + I18n::tr("sch_to_applied")
                                   .arg(m_temp->text().trimmed())
                                   .arg(shift_nm, 0, 'f', 3));
}

// ── 位相雑音 → 強度雑音 ────────────────────────────────────────────────────
// 干渉計は位相雑音を強度雑音に変える。遅延 τ は素子応答と**同じ値**を使う
// (リングの 1 周 / MZI のアーム長差)。σ² = 2π·Δν·τ は Wiener 過程の厳密解。
void SchematicTab::updatePhaseNoise()
{
    if (!m_phaseResult) return;
    const bool on = m_phase && m_phase->isChecked();
    for (QLineEdit *e : { m_lineWidth, m_pnCorner, m_pnF1, m_pnF2 })
        if (e) e->setEnabled(on);
    if (m_pnPlot) m_pnPlot->setVisible(false);
    m_phaseResult->setVisible(on);
    if (!on) { m_phaseResult->clear(); return; }
    if (!(m_pnDelay_s > 0.0)) {
        m_phaseResult->setText(I18n::tr("sch_pn_nolen"));
        return;
    }
    bool ok = false;
    const double lw_MHz = m_lineWidth->text().trimmed().toDouble(&ok);
    if (!ok || lw_MHz < 0.0) { m_phaseResult->clear(); return; }

    ofd::optics::PhaseNoiseInput in;
    in.linewidth_Hz = lw_MHz * 1.0e6;
    in.delay_s = m_pnDelay_s;
    in.bias_rad = M_PI / 2.0;           // 直交バイアス (変換利得が最大)
    in.power_W = 1.0e-3;
    const ofd::optics::PhaseNoiseResult r = ofd::optics::analyse(in);
    if (!r.valid) { m_phaseResult->clear(); return; }

    QString note = I18n::tr("sch_pn_res")
                       .arg(r.phaseRms_rad, 0, 'g', 4)
                       .arg(m_pnDelay_s * 1e12, 0, 'f', 3)
                       .arg(r.visibility, 0, 'f', 4)
                       .arg(r.coherenceTime_s * 1e9, 0, 'g', 4)
                       .arg(r.relativeIntensityNoise, 0, 'g', 4)
                       .arg(r.rin_dB, 0, 'f', 2);
    // 干渉が消えかけているときは断る (数値だけ出して信用させない)
    if (r.visibility < 0.1) note += I18n::tr("sch_pn_long");

    // 周波数ごとの分布と、その範囲での合計
    if (m_pnPlot) {
        bool okC = false, ok1 = false, ok2 = false;
        const double fc = m_pnCorner->text().trimmed().toDouble(&okC) * 1e3;
        const double f1 = m_pnF1->text().trimmed().toDouble(&ok1) * 1e3;
        const double f2 = m_pnF2->text().trimmed().toDouble(&ok2) * 1e3;
        const double var = okC && ok1 && ok2
            ? ofd::optics::phaseVarianceInBand(f1, f2, in.linewidth_Hz, fc,
                                               in.delay_s)
            : -1.0;
        note += QLatin1Char('\n');
        if (var < 0.0) {
            note += I18n::tr("sch_pn_band_bad");
        } else {
            note += I18n::tr("sch_pn_band_res")
                        .arg(f1 * 1e-3, 0, 'g', 6)
                        .arg(f2 * 1e-3, 0, 'g', 6)
                        .arg(std::sqrt(var), 0, 'g', 4)
                        .arg(var > 0.0
                                 ? QString::number(10.0 * std::log10(var), 'f', 2)
                                 : QStringLiteral("-∞"));
            // sin Δφ ≈ Δφ の 1 次の近似が 5 % ほど外れるところで断る
            if (var > 0.1) note += I18n::tr("sch_pn_band_big");
            MiniSeries line;
            const int n = 600;
            const double l1 = std::log10(f1), l2 = std::log10(f2);
            double top = -1e300;
            for (int i = 0; i <= n; ++i) {
                const double x = l1 + (l2 - l1) * i / n;
                const double p = ofd::optics::phaseDifferencePsd(
                    std::pow(10.0, x), in.linewidth_Hz, fc, in.delay_s);
                if (!(p > 0.0)) continue;
                line.pts.append(QPointF(x, 10.0 * std::log10(p)));
                top = std::max(top, line.pts.last().y());
            }
            // f = n/τ の零点は図では底を付ける (dB では −∞)
            for (QPointF &q : line.pts) q.setY(std::max(q.y(), top - 120.0));
            m_pnPlot->setSeries({ line });
            m_pnPlot->setVisible(!line.pts.isEmpty());
        }
    }
    m_phaseResult->setText(note);
}

// ── 時間領域 (複素包絡線のインパルス応答) ─────────────────────────────────
// リングなら 1 周ごとの遅延パルス列、MZI なら 2 本のアーム。搬送波
// (193 THz) は標本化できないので、**λ0 まわりの帯域だけを見た包絡線**を
// 出す — その約束と、窓から溢れた分 (尾) を必ず画面に書く。
void SchematicTab::showTimeDomain(const ofd::optics::Waveguide &wg,
                                  double length_um, int dev)
{
    using namespace ofd::optics;
    if (!m_spectrum || !m_simResult) return;

    const double lam0 = 0.5 * (m_lam1->value() + m_lam2->value());
    const double C0 = 299792458.0;
    // 素子の周期 (リングは 1 周、MZI はアーム長差) から帯域を決める
    const double tau = wg.ng * (length_um * 1e-6) / C0;
    if (!(tau > 0.0)) {
        m_simResult->setText(I18n::tr("sch_td_nolen"));
        return;
    }

    pic::SpectrumFn H;
    RingResonator ring;
    MachZehnder mzi;
    if (dev <= 1) {
        ring.wg = wg;
        ring.radius_um = m_radius->value();
        ring.kappa1 = m_k1->value();
        ring.kappa2 = (dev == 1) ? m_k2->value() : 0.0;
        H = [ring](double lam) { return ring.through(lam); };
    } else {
        mzi.wg = wg;
        mzi.length1_um = 100.0;
        mzi.length2_um = 100.0 + m_dL->value();
        mzi.phaseShift_rad = m_shift->value();
        H = [mzi](double lam) { return mzi.bar(lam); };
    }

    pic::ImpulseConfig cfg;
    cfg.lambda0_nm = lam0;
    cfg.fsrHint_Hz = 1.0 / tau;      // 素子の周期
    cfg.fsrMultiple = 32;            // 1 周を 32 点で刻む
    cfg.points = 1024;               // 32 周ぶん見える
    const pic::ImpulseResult r = pic::impulse(H, cfg);
    if (!r.ok()) { m_simResult->setText(I18n::tr("sch_td_fail")); return; }

    MiniSeries a;
    a.color = QColor("#0078D4");
    a.label = "|h(t)|";
    for (std::size_t i = 0; i < r.h.size(); ++i)
        a.pts.push_back(QPointF(i * r.dt_s * 1e12, std::abs(r.h[i])));
    m_spectrum->setLabels(I18n::tr("sch_td_x"), I18n::tr("sch_td_y"));
    m_spectrum->setSeries({ a });

    QString note = I18n::tr("sch_td_res")
                       .arg(r.mainDelay_s * 1e12, 0, 'f', 3)
                       .arg(r.tapSpacing_s * 1e12, 0, 'f', 3)
                       .arg(tau * 1e12, 0, 'f', 3)
                       .arg(r.decayRatio, 0, 'f', 4)
                       .arg(r.span_s * 1e12, 0, 'f', 1);
    // 窓から溢れた分は必ず書く (リングの応答は無限に続くので必ず溢れる)
    if (r.tailFraction > 0.01)
        note += I18n::tr("sch_td_tail").arg(r.tailFraction * 100.0, 0, 'f', 1);
    m_simResult->setText(note);
}

// ── 混合モード (optics/OptoLink) ───────────────────────────────────────────
// 素子の値は「素子応答」、受光回路と雑音は下の節と同じものを使う。
void SchematicTab::showMixed(const ofd::optics::Waveguide &wg)
{
    using namespace ofd::optics;
    if (!m_rxRin) return;                       // 下の節がまだ無い (構築の途中)
    OptoLinkConfig c;
    const int dev = m_device->currentIndex();
    c.useRing = dev <= 1;
    c.ring.wg = c.mzi.wg = wg;
    c.ring.radius_um = m_radius->value();
    c.ring.kappa1 = m_k1->value();
    c.ring.kappa2 = dev == 1 ? m_k2->value() : 0.0;
    c.mzi.length1_um = 100.0;
    c.mzi.length2_um = 100.0 + m_dL->value();
    c.mzi.phaseShift_rad = m_shift->value();
    c.shifterLength_um = m_mxLen->value() * 1e3;
    c.vpiL_Vcm = m_mxVpi->value();
    c.laser_W = m_mxPower->value() * 1e-3;
    c.bias_V = m_mxBias->value();
    c.swing_Vpp = m_mxVpp->value();
    c.bitRate_bps = m_mxRate->value() * 1e9;
    c.driveBandwidth_Hz = m_mxBw->value() * 1e9;
    c.rx = receiver();
    c.lambda_nm = m_mxLam->value();
    m_mxLen->setEnabled(!c.useRing);
    if (m_mxAuto->isChecked() && c.valid()) {
        const double centre = 0.5 * (m_lam1->value() + m_lam2->value());
        const double len = c.useRing ? c.ring.circumference_um() : m_dL->value();
        c.lambda_nm = bestWavelength_nm(c, centre, analyticFsr_nm(centre, wg.ng, len));
        const QSignalBlocker block(m_mxLam);
        m_mxLam->setValue(c.lambda_nm);
        c.lambda_nm = m_mxLam->value();         // 画面に出した桁で計算する
    }
    const OptoLinkResult r = simulateLink(c);
    m_spectrum->setLabels(I18n::tr("sch_mx_x"), I18n::tr("sch_mx_y"));
    if (!r.valid) {
        m_spectrum->setSeries({});
        m_simResult->setText(I18n::tr("sch_mx_bad"));
        return;
    }
    QVector<MiniSeries> lines;
    for (const std::vector<double> &tr : r.traces) {
        MiniSeries s;
        s.color = QColor(0, 120, 212, 90);
        for (std::size_t k = 0; k < tr.size(); ++k)
            s.pts.append(QPointF(double(k) / c.samplesPerBit - 1.0, tr[k] * 1e6));
        lines.push_back(s);
    }
    m_spectrum->setSeries(lines);
    QStringList text;
    text << I18n::tr("sch_mx_res").arg(c.lambda_nm, 0, 'f', 4).arg(r.average_W * 1e3, 0, 'g', 4)
                .arg(r.opening_A * 1e6, 0, 'g', 4).arg(r.extinction_dB, 0, 'f', 2)
                .arg(r.staticExtinction_dB, 0, 'f', 2);
    if (r.opening_A <= 0.0) text << I18n::tr("sch_mx_closed");
    if (c.rx.bandwidth_Hz < 0.5 * c.bitRate_bps)
        text << I18n::tr("sch_mx_slow").arg(c.rx.bandwidth_Hz * 1e-9, 0, 'g', 4)
                    .arg(0.7e-9 * c.bitRate_bps, 0, 'g', 3);
    text << (r.berValid ? I18n::tr("sch_mx_ber")
                              .arg(r.ber < 1e-30 ? QStringLiteral("< 1e-30")
                                                 : QString::number(r.ber, 'g', 3))
                              .arg(r.threshold_A * 1e6, 0, 'g', 4)
                        : I18n::tr("sch_mx_nober"));
    if (c.useRing)
        text << I18n::tr("sch_mx_life").arg(r.photonLifetime_s * 1e12, 0, 'g', 4)
                    .arg(1e12 / c.bitRate_bps, 0, 'g', 4);
    if (r.inverted) text << I18n::tr("sch_mx_inv");
    m_simResult->setText(text.join('\n'));
}

// ── ネットリストから素子のつながりを辿る ───────────────────────────────────
// 始点から順に辿った経路を示す。分岐や閉路を含む計算は runNetwork()。
void SchematicTab::refreshNetPath()
{
    using namespace ofd::optics;
    if (!m_netPath) return;
    std::vector<NetLink> links;
    for (const PhotonicNetRow &r : m_p->photonicNetlist()) {
        if (!r.enabled) continue;
        if (r.from.trimmed().isEmpty() || r.to.trimmed().isEmpty()) continue;
        links.push_back(parseLink(r.from.trimmed().toStdString(),
                                  r.to.trimmed().toStdString()));
    }
    if (links.empty()) {
        m_netPath->setText(I18n::tr("sch_net_empty"));
        return;
    }
    const std::vector<std::string> src = sourceNodes(links);
    if (src.empty()) {
        m_netPath->setText(I18n::tr("sch_net_nosrc"));
        return;
    }
    QStringList lines;
    for (const std::string &s0 : src) {
        const NetPath p = tracePath(links, s0);
        QStringList nodes;
        for (const std::string &n : p.nodes)
            nodes << QString::fromStdString(n);
        const QString chain = nodes.join(QStringLiteral(" → "));
        lines << (p.complete
                      ? I18n::tr("sch_net_path_ok").arg(chain)
                      : I18n::tr("sch_net_path_cut")
                            .arg(chain, QString::fromStdString(p.note)));
    }
    m_netPath->setText(lines.join(QLatin1Char('\n')));
}

// ── 受光器の雑音収支 ───────────────────────────────────────────────────────
// 「ノイズ・温度効果」のチェックと温度、下の受光器の設定から
// core/ReceiverNoise で計算する。位相雑音だけはモデルが無いので数えない。
rxnoise::Receiver SchematicTab::receiver() const
{
    rxnoise::Receiver rx;
    auto num = [](QLineEdit *e, double fallback) {
        bool ok = false;
        const double v = e->text().trimmed().toDouble(&ok);
        return ok ? v : fallback;
    };
    rx.opticalPower_W = num(m_rxPower, 1.0) * 1.0e-3;   // mW → W
    rx.responsivity_A_W = num(m_rxResp, 0.9);
    rx.loadResistance_ohm = num(m_rxLoad, 50.0);
    rx.bandwidth_Hz = num(m_rxBw, 1.0) * 1.0e9;         // GHz → Hz
    rx.rin_dBHz = num(m_rxRin, -155.0);
    rx.temperature_C = num(m_temp, kToRefTemp_C);
    rx.shot = m_shot->isChecked();
    rx.thermal = m_thermal->isChecked();
    rx.rin = m_rin->isChecked();
    return rx;
}

void SchematicTab::updateNoiseBudget()
{
    if (!m_rxResult) return;
    if (m_mode->currentIndex() == 2) runCircuitSim();     // 受光回路と雑音を共有する
    const rxnoise::Receiver rx = receiver();
    const rxnoise::Noise n = rxnoise::analyze(rx);
    if (!n.valid) {
        m_rxResult->setText(I18n::tr("sch_rx_bad"));
        return;
    }
    if (!n.snrValid) {
        m_rxResult->setText(I18n::tr("sch_rx_nosnr"));
        return;
    }
    auto frac = [&n](double part) {
        return QString::number(n.total_A2 > 0.0 ? part / n.total_A2 : 0.0,
                               'f', 3);
    };
    m_rxResult->setText(I18n::tr("sch_rx_fmt")
        .arg(QString::number(n.photocurrent_A * 1.0e3, 'g', 4),
             QString::number(n.rms_A * 1.0e9, 'g', 4),
             QString::number(n.snr_dB, 'f', 1),
             QString::number(n.nep_W_rtHz * 1.0e12, 'g', 3),
             frac(n.shot_A2), frac(n.thermal_A2), frac(n.rin_A2)));
}
