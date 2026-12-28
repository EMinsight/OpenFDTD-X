// ScatteringTab.cpp
#include "ScatteringTab.h"
#include "../core/Project.h"
#include "../widgets/SectionBox.h"
#include "../I18n.h"
#include "TabHelpers.h"
#include "../io/KernelResultReader.h"
#include "../em/MieSphere.h"
#include "../em/RadarCrossSection.h"
#include "../kernel/PolarimetricRcs.h"

#include <QCheckBox>
#include <QComboBox>
#include <algorithm>
#include <cmath>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSet>
#include <QStandardItemModel>
#include <QTableWidget>
#include <QVBoxLayout>

using namespace ofd;

// ── タブ専用語彙 (file-local 登録, 接頭辞 sct_) ─────────────────────────────
namespace {
const bool s_i18n = [] {
    using ofd::I18n;
    I18n::reg("sct_title", "散乱特性 (OpenFDTD §2.15)", "Scattering (OpenFDTD §2.15)");
    I18n::reg("sct_hint",
              "平面波入射に対する散乱体の解析。RCS、シールド効果、透過率など。",
              "Analysis of a scatterer under plane-wave incidence: RCS, shielding "
              "effectiveness, transmittance and more.");

    // 入射波 / Incident wave
    I18n::reg("sct_inc", "入射波", "Incident wave");
    I18n::reg("sct_inc_dir", "入射方向 (θ, φ)", "Incidence direction (θ, φ)");
    I18n::reg("sct_pol", "偏波", "Polarization");
    I18n::reg("sct_pol_v", "V (TE)", "V (TE)");
    I18n::reg("sct_pol_h", "H (TM)", "H (TM)");
    I18n::reg("sct_pol_cp", "円偏波", "Circular");
    I18n::reg("sct_sweep", "入射角スイープ (バイスタティック)",
              "Incidence-angle sweep (bistatic)");
    I18n::reg("sct_sweep_range", "スイープ範囲", "Sweep range");
    I18n::reg("sct_points", "点", "points");
    I18n::reg("sct_inc_note",
              "θ/φ/偏波は波源タブの平面波 (planewave) と同じ設定を共有します。"
              "平面波の有効/無効は波源タブで切り替えます。",
              "θ/φ/polarization share the plane-wave (planewave) settings on "
              "the Source tab; enable or disable the plane wave there.");
    I18n::reg("sct_cp_notimpl",
              "円偏波はカーネル未対応 (未実装)",
              "Circular polarization is not supported by the kernel "
              "(not implemented)");
    I18n::reg("sct_sweep_notimpl",
              "▸ 円偏波はカーネル未対応 (未実装)",
              "▸ Circular polarization is not supported by the kernel "
              "(not implemented)");
    // ── 入射角スイープ (kernel/SweepRunner) ──
    I18n::reg("sct_sweep_axis", "振る角度", "Swept angle");
    I18n::reg("sct_sweep_how",
              "カーネルは 1 回の実行につき planewave を 1 組しか受け取らない"
              "ため、スイープは同じ入力の角度違いを「N 回実行」して行います"
              "(作業ディレクトリの sweep/sweep_000, 001, … に 1 点ずつ)。"
              "点数ぶん計算時間がかかります。",
              "The kernel takes only one planewave per run, so the sweep runs "
              "the same input N times, one angle per run (into "
              "sweep/sweep_000, 001, … under the working directory). "
              "It costs one full solve per point.");
    I18n::reg("sct_sweep_run", "スイープ実行", "Run sweep");
    I18n::reg("sct_sweep_stop", "中止", "Stop");
    I18n::reg("sct_sweep_csv", "CSV 保存", "Save CSV");
    I18n::reg("sct_sweep_idle", "未実行", "Not run yet");
    I18n::reg("sct_sweep_running", "実行中 %1 / %2 — %3",
              "Running %1 / %2 — %3");
    I18n::reg("sct_sweep_done", "完了 — %1 点", "Done — %1 points");
    I18n::reg("sct_sweep_failed", "失敗した点があります (%1 / %2 成功)",
              "Some points failed (%1 of %2 succeeded)");
    I18n::reg("sct_sweep_need",
              "スイープには 2 点以上と、始点 ≠ 終点 が要ります。",
              "A sweep needs at least 2 points, and from must differ from to.");
    I18n::reg("sct_sweep_col_angle", "角度 [°]", "Angle [deg]");
    I18n::reg("sct_sweep_col_status", "状態", "Status");
    I18n::reg("sct_sweep_col_peak", "E-abs ピーク [dB]", "Peak E-abs [dB]");
    I18n::reg("sct_sweep_col_dir", "出力先", "Output dir");
    I18n::reg("sct_sweep_ok", "成功", "ok");
    I18n::reg("sct_sweep_ng", "失敗", "failed");
    I18n::reg("sct_sweep_nofar",
              "far1d.log 無し (ポスト(2) で遠方界を有効に)",
              "no far1d.log (enable the far field on Post-Proc (2))");
    I18n::reg("sct_sweep_saveto", "スイープ結果を CSV で保存",
              "Save the sweep results as CSV");

    // RCS
    I18n::reg("sct_rcs", "RCS / レーダ断面積", "RCS / Radar cross-section");
    I18n::reg("sct_rcs_mono", "モノスタティックRCS σ(θ_inc=θ_obs)",
              "Monostatic RCS σ(θ_inc = θ_obs)");
    I18n::reg("sct_rcs_bi", "バイスタティックRCS σ(θ_inc, θ_obs)",
              "Bistatic RCS σ(θ_inc, θ_obs)");
    I18n::reg("sct_unit", "単位", "Unit");
    I18n::reg("sct_rcs_matrix", "偏波散乱行列 [HH, HV, VH, VV]",
              "Polarimetric scattering matrix [HH, HV, VH, VV]");

    // NTFF
    I18n::reg("sct_ntff", "近傍/遠方界変換 (NTFF)", "Near-to-far-field transform (NTFF)");
    I18n::reg("sct_ntff_extract", "散乱波抽出 (入射波除去)",
              "Scattered-field extraction (incident field removed)");
    I18n::reg("sct_ntff_surface", "変換面", "Transform surface");
    I18n::reg("sct_ntff_box", "直方体閉曲面", "Closed box surface");
    I18n::reg("sct_ntff_sphere", "球面", "Spherical surface");
    I18n::reg("sct_ntff_wide", "広帯域RCS (FFT)", "Wideband RCS (FFT)");

    // その他散乱量
    I18n::reg("sct_misc", "その他散乱量", "Other scattering quantities");
    I18n::reg("sct_m_se", "シールド効果 SE [dB]", "Shielding effectiveness SE [dB]");
    I18n::reg("sct_m_fss", "透過率 / 反射率 (FSS用)",
              "Transmittance / reflectance (for FSS)");
    I18n::reg("sct_m_abs", "吸収断面積 σ_abs", "Absorption cross-section σ_abs");
    I18n::reg("sct_m_ext", "消散断面積 σ_ext (光散乱)",
              "Extinction cross-section σ_ext (optical scattering)");
    I18n::reg("sct_m_mie", "効率係数 Q_sca, Q_abs (Mie)",
              "Efficiency factors Q_sca, Q_abs (Mie)");
    I18n::reg("sct_res_freq", "周波数", "Frequency");
    I18n::reg("sct_res_back", "後方散乱 (モノスタティック)",
              "Backscatter (monostatic)");
    I18n::reg("sct_res_fwd",  "前方散乱", "Forward scatter");
    I18n::reg("sct_res_ka",   "電気サイズ ka", "Electrical size ka");
    I18n::reg("sct_res_mie_b", "後方 (Mie 厳密解)", "Backscatter (exact Mie)");
    I18n::reg("sct_res_mie_f", "前方 (Mie 厳密解)", "Forward (exact Mie)");
    I18n::reg("sct_mie_note",
              "「その他散乱量」の Mie にチェックが入っているので、完全導体球の"
              "厳密解を並べて表示しています。球を直交格子で階段近似するので"
              "一致はしません — 桁と傾向が合っているかの目安です。"
              "形状が球 (shape 2) のときだけ計算します。",
              "The Mie box under \"other scattering quantities\" is checked, so "
              "the exact perfectly-conducting-sphere solution is shown "
              "alongside. The sphere is staircased on the Cartesian grid so the "
              "two will not agree - this is a sanity check on the order of "
              "magnitude and the trend. It is computed only when the shape is a "
              "sphere (shape 2).");
    I18n::reg("sct_mie_notsphere",
              "Mie 厳密解は球にだけ当てはまるので、この形状では出しません",
              "The exact Mie solution applies to a sphere only, so it is not "
              "shown for this shape");
    I18n::reg("sct_res_none",
              "▸ 実行結果の RCS はまだありません。平面波入射 (planewave) と "
              "frequency2 のあるプロジェクトを計算すると、カーネルが "
              "<kernel>.log へ後方 / 前方散乱断面積を書き、ここに出ます。",
              "▸ No computed RCS yet. Run a project that has a plane wave and "
              "frequency2 — the kernel writes the backward / forward cross "
              "sections to <kernel>.log and they appear here.");
    I18n::reg("sct_res_ok",
              "▸ %1 の「=== cross section ===」から %2 周波数。値はカーネルが"
              "出した m² の実値で、ここでは単位を換算しているだけです。"
              "ka は形状の最大半寸法 %3 m から求めています "
              "(球ならこれが半径そのもの。球以外では代表寸法の目安)。",
              "▸ %2 frequency point(s) from the “=== cross section ===” block "
              "of %1. The values are the kernel's own m² results; only the "
              "unit is converted here. ka uses the largest half-extent "
              "%3 m of the geometry (the radius itself for a sphere; only "
              "indicative for other shapes).");
    I18n::reg("sct_bi_norm",
              "▸ 遠方界の正規化 (far1dnorm) が有効なので、far1d.log の値は最大を "
              "0 dB とした相対値で、RCS ではありません。ポスト(2) で外して実行して"
              "ください。",
              "▸ Far-field normalisation (far1dnorm) is on, so far1d.log holds "
              "values relative to the 0 dB maximum, not RCS. Turn it off on "
              "Post-Proc (2) and run again.");
    I18n::reg("sct_bi_noback",
              "後方が「—」の面は、入射方向 (θ = %1°, φ = %2°) から 1° 以内に点が"
              "ありません。",
              "Planes showing “—” for backward have no point within 1° of the "
              "incidence direction (θ = %1°, φ = %2°).");
    I18n::reg("sct_mx_noback",
              "▸ far1d.log の面に、入射方向 (θ = %1°, φ = %2°) の点がありません。"
              "下の「両偏波を計算」は、必要な面を自動で設定します。",
              "▸ No plane in far1d.log has a point at the incidence direction "
              "(θ = %1°, φ = %2°). “Compute both polarisations” below sets up the "
              "plane it needs.");
    I18n::reg("sct_mx_run", "▶ 両偏波を計算 (2 回実行)",
              "▶ Compute both polarisations (2 runs)");
    I18n::reg("sct_mx_stop", "■ 中止", "■ Stop");
    I18n::reg("sct_mx_how",
              "同じ問題を V 偏波と H 偏波の入射で 1 回ずつ計算し、4 要素を揃えます。"
              "この設定は変わりません (実行用の複製で計算します)。σ_HV は V を送って "
              "H で受けた後方散乱断面積です。相反な材料では σ_HV と σ_VH は等しくなる"
              "ので、差は計算の誤差の目安になります。∠ は散乱振幅の位相で、"
              "解析領域の中心が基準です (時間因子 e^{jωt}、V と H の向きは"
              "送信と受信で同じ)。",
              "Runs the same problem once with V and once with H incidence to fill "
              "all four elements. Your settings are not changed (a copy is "
              "computed). σ_HV is the backscatter cross-section for V transmitted, "
              "H received. For reciprocal materials σ_HV equals σ_VH, so their "
              "difference indicates the numerical error. ∠ is the phase of the "
              "scattering amplitude, referred to the centre of the domain (time "
              "factor e^{jωt}; V and H point the same way for transmit and "
              "receive).");
    I18n::reg("sct_mx_running", "計算中 — %1 偏波 (%2 / 2)",
              "Running — %1 polarisation (%2 / 2)");
    I18n::reg("sct_mx_done",
              "入射方向 θ = %1°, φ = %2° の後方散乱",
              "Backscatter for incidence θ = %1°, φ = %2°");
    I18n::reg("sct_mx_stale",
              "計算したあとで設定が変わっています。計算し直してください。",
              "The settings have changed since; run it again.");
    I18n::reg("sct_mx_failed",
              "計算できませんでした。計算コンソールのログを確認してください。",
              "The runs failed. See the log in the console.");
    I18n::reg("sct_mx_b_kernel", "OpenFDTD (FDTD) で解く問題でだけ使えます",
              "Available only for problems solved with OpenFDTD (FDTD)");
    I18n::reg("sct_mx_b_pw", "平面波入射が無効です (波源タブで有効にしてください)",
              "Plane-wave incidence is off (enable it on the Source tab)");
    I18n::reg("sct_mx_b_feed", "給電点があると RCS になりません",
              "With feed points the result is not an RCS");
    I18n::reg("sct_mx_b_pbc",
              "周期境界では物体が無限に並ぶので、1 個ぶんの断面積になりません",
              "With periodic boundaries the object repeats for ever, so there is "
              "no cross-section of a single one");
    I18n::reg("sct_fs_run", "▶ 透過率・反射率を計算 (1 回実行)",
              "▶ Compute transmittance and reflectance (1 run)");
    I18n::reg("sct_fs_how",
              "いまの偏波で 1 回計算し、周期構造の手前と奥の面で電界を平均して、"
              "入射と同じ軸に沿って進む波 (0 次) の透過率と反射率を出します (設定は"
              "変わりません)。軸に沿った垂直入射と、面内 2 方向の周期境界が必要です。"
              "1 − T − R は、損失・高次の回折波・計算の誤差の合計です。",
              "Runs once with the current polarisation and averages the electric "
              "field over a plane in front of and behind the periodic structure to "
              "get the transmittance and reflectance of the zero-order wave (your "
              "settings are not changed). Needs normal incidence along an axis and "
              "periodic boundaries in both in-plane directions. 1 − T − R is the "
              "sum of loss, higher diffraction orders and numerical error.");
    I18n::reg("sct_fs_b_feed", "給電点があると平面波の透過・反射になりません",
              "With feed points this is not plane-wave transmission");
    I18n::reg("sct_fs_b_dir",
              "入射方向が座標軸に沿っていません (斜め入射は周期境界では解けません)",
              "The incidence is not along an axis (oblique incidence cannot be "
              "solved with these periodic boundaries)");
    I18n::reg("sct_fs_b_pbc",
              "入射と直交する 2 方向だけを周期境界にしてください (全般タブ)",
              "Make exactly the two directions across the incidence periodic "
              "(General tab)");
    I18n::reg("sct_fs_b_cell",
              "面内の格子が 1 セルしかありません。2 セル以上にしてください",
              "The in-plane mesh has only one cell; use two or more");
    I18n::reg("sct_fs_b_room",
              "入射方向の両端に、物体の無い空間が 1 セルより広く要ります",
              "Leave more than one empty cell at both ends along the incidence");
    I18n::reg("sct_fs_t", "透過率 T", "Transmittance T");
    I18n::reg("sct_fs_r", "反射率 R", "Reflectance R");
    I18n::reg("sct_fs_rest", "1 − T − R", "1 − T − R");
    I18n::reg("sct_fs_x", "うち直交偏波 (T / R)", "Cross-polarised part (T / R)");
    I18n::reg("sct_fs_over",
              "T + R が 1 を超える周波数があります。計算の誤差なので、格子を"
              "細かくしてください (誘電体では特に影響が大きくなります)。",
              "T + R exceeds 1 at some frequencies. That is numerical error; "
              "refine the mesh (dielectrics are affected most).");
    I18n::reg("sct_fs_high",
              "* の周波数は波長が周期 %1 mm 以下で、高次の回折波も電力を運びます。"
              "T と R はどちらも 0 次だけの値です。",
              "At the frequencies marked * the wavelength is no longer than the "
              "%1 mm period, so higher diffraction orders carry power too; T and R "
              "are the zero order only.");
    I18n::reg("sct_se_run", "▶ シールド効果を計算 (1 回実行)",
              "▶ Compute the shielding effectiveness (1 run)");
    I18n::reg("sct_se_how",
              "いまの偏波で 1 回計算し、観測点での電界と磁界が入射波より何 dB "
              "小さいかを出します (設定は変わりません)。値は観測点に最も近い"
              "格子点のものです。負の値は、入射波より強くなっていることを示します。",
              "Runs once with the current polarisation and shows how many dB the "
              "electric and magnetic fields at the observation points are below "
              "the incident wave (your settings are not changed). Values are taken "
              "at the nearest mesh node. Negative means stronger than the incident "
              "wave.");
    I18n::reg("sct_se_noprobe",
              "観測点がありません (波源タブで追加してください)",
              "There is no observation point (add one on the Source tab)");
    I18n::reg("sct_se_probe", "観測点", "Observation point");
    I18n::reg("sct_se_e", "SE (電界)", "SE (electric)");
    I18n::reg("sct_se_h", "SE (磁界)", "SE (magnetic)");
    I18n::reg("sct_cs_run", "▶ 断面積を計算 (1 回実行)",
              "▶ Compute the cross-sections (1 run)");
    I18n::reg("sct_cs_how",
              "いまの偏波で 1 回計算します (設定は変わりません)。散乱は全方向の積分、"
              "消散は前方散乱の振幅 (光学定理) から求め、差が吸収です。誘電体や"
              "損失のある物体の値は、メッシュを細かくするほど正確になります。",
              "Runs once with the current polarisation (your settings are not "
              "changed). Scattering is integrated over all directions, extinction "
              "comes from the forward amplitude (optical theorem), and absorption "
              "is the difference. A finer mesh gives more accurate values.");
    I18n::reg("sct_cs_running", "計算中", "Running");
    I18n::reg("sct_cs_done", "入射方向 θ = %1°, φ = %2°、%3 偏波",
              "Incidence θ = %1°, φ = %2°, %3 polarisation");
    I18n::reg("sct_cs_ext", "消散 σ_ext", "Extinction σ_ext");
    I18n::reg("sct_cs_sca", "散乱 σ_sca", "Scattering σ_sca");
    I18n::reg("sct_cs_abs", "吸収 σ_abs", "Absorption σ_abs");
    I18n::reg("sct_cs_zero", "0 と区別できない", "not distinguishable from 0");
    I18n::reg("sct_cs_diff", "差 %1 m² は計算の誤差の範囲です (%2 m² 以下)",
              "The difference, %1 m², is within the numerical error (up to %2 m²)");
    I18n::reg("sct_mx_b_f2", "周波数 2 (frequency2) が設定されていません",
              "Frequency 2 (frequency2) is not set");
    I18n::reg("sct_bi_sec", "バイスタティック RCS (far1d.log)",
              "Bistatic RCS (far1d.log)");
    I18n::reg("sct_bi_col_plane", "面 / 周波数", "Plane / frequency");
    I18n::reg("sct_bi_col_back", "後方 (θ_inc)", "Backward (theta_inc)");
    I18n::reg("sct_bi_col_max", "最大", "Maximum");
    I18n::reg("sct_bi_col_maxat", "最大の角度", "Angle of maximum");
    I18n::reg("sct_bi_col_min", "最小", "Minimum");
    I18n::reg("sct_bi_none",
              "▸ far1d.log がまだありません (ポスト処理の「遠方界 1 次元」を"
              "有効にして実行すると出ます)。",
              "▸ There is no far1d.log yet (enable the 1-D far field in the "
              "post-processing options and run).");
    I18n::reg("sct_bi_notrcs",
              "▸ この問題には給電点があるため、far1d.log の値は入力電力で"
              "正規化された相対利得 [dB] であって RCS ではありません "
              "(カーネルの単位ラベルも [dBsm] ではなく [dB] になります)。"
              "バイスタティック RCS は平面波入射のみの問題で出ます。",
              "▸ This problem has feed points, so the values in far1d.log are "
              "relative gain [dB] normalised by the input power, not RCS (the "
              "kernel labels them [dB] rather than [dBsm]). Bistatic RCS is "
              "available for plane-wave-only problems.");
    I18n::reg("sct_bi_ok",
              "▸ %1 面 %2 本ぶん。平面波入射のみの問題なので far1d.log の "
              "E-abs 列はそのまま dBsm です (sol/farfield.c の遠方界係数が "
              "RCS 正規化を含むため)。",
              "▸ %2 pattern(s) over %1 plane(s). For a plane-wave-only problem "
              "the E-abs column of far1d.log is already dBsm (the far-field "
              "factor in sol/farfield.c carries the RCS normalisation).");
    I18n::reg("sct_mx_sec", "偏波散乱行列", "Polarimetric scattering matrix");
    I18n::reg("sct_mx_fmt",
              "いまの実行結果 (入射 %1 偏波) の後方散乱: 同じ偏波 σ_%1%1 = %2 / "
              "直交偏波 σ_%3%1 = %4",
              "Backscatter in the current result (%1 incidence): co-polar "
              "σ_%1%1 = %2 / cross-polar σ_%3%1 = %4");
    I18n::reg("sct_mx_nocols",
              "▸ far1d.log に偏波成分の列がありません (E-theta / E-phi)。",
              "▸ far1d.log carries no polarisation columns (E-theta / E-phi).");
    I18n::reg("sct_uw_ntff", "近傍界→遠方界変換の設定 (抽出面・広角オプション)",
              "the near-to-far-field settings (extraction surface, wide-angle option)");
    return true;
}();

const char *const kMiscKeys[] = { "sct_m_se", "sct_m_fss", "sct_m_abs",
                                  "sct_m_ext", "sct_m_mie" };
const bool kMiscOn[] = { false, false, false, false, false };

QLineEdit *numEdit(const char *value, int width, QWidget *parent)
{
    auto *e = new QLineEdit(QString::fromUtf8(value), parent);
    if (width > 0) e->setMaximumWidth(width);
    return e;
}
} // namespace

ScatteringTab::ScatteringTab(Project *project, QWidget *parent)
    : QScrollArea(parent), m_p(project)
{
    auto *body = new QWidget(this);
    auto *v = new QVBoxLayout(body);
    v->setContentsMargins(8, 8, 8, 8);
    v->setSpacing(8);

    // ── 散乱特性 (説明) ────────────────────────────────────────────────────
    auto *sTop = new SectionBox(I18n::tr("sct_title"), body);
    auto *hint = new QLabel(I18n::tr("sct_hint"), sTop);
    hint->setWordWrap(true);
    sTop->vbox()->addWidget(hint);
    v->addWidget(sTop);

    // ── 入射波 / Incident wave ─────────────────────────────────────────────
    auto *sInc = new SectionBox(I18n::tr("sct_inc"), body);
    auto *dirRow = new QHBoxLayout();
    m_theta = numEdit("90", 70, sInc);
    m_phi   = numEdit("0", 70, sInc);
    dirRow->addWidget(m_theta);
    dirRow->addWidget(m_phi);
    dirRow->addWidget(new QLabel("°", sInc));
    dirRow->addStretch(1);
    sInc->form()->addRow(I18n::tr("sct_inc_dir"), dirRow);

    m_pol = new QComboBox(sInc);
    m_pol->addItem(I18n::tr("sct_pol_v"));       // index 0 → pol=1 (SourceTab と同一対応)
    m_pol->addItem(I18n::tr("sct_pol_h"));       // index 1 → pol=2
    m_pol->addItem(I18n::tr("sct_pol_cp"));      // index 2: カーネル未対応 → 選択不可
    if (auto *polModel = qobject_cast<QStandardItemModel *>(m_pol->model())) {
        QStandardItem *cp = polModel->item(2);
        cp->setFlags(cp->flags() & ~Qt::ItemIsEnabled);
        cp->setToolTip(I18n::tr("sct_cp_notimpl"));
    }
    sInc->form()->addRow(I18n::tr("sct_pol"), m_pol);

    // θ/φ/偏波は SourceTab の平面波と同じ Project::planewave() を編集する
    auto *incNote = new QLabel(I18n::tr("sct_inc_note"), sInc);
    incNote->setWordWrap(true);
    incNote->setStyleSheet("font-size:11px; color:palette(mid);");
    sInc->form()->addRow(incNote);

    m_sweep = new QCheckBox(I18n::tr("sct_sweep"), sInc);
    sInc->form()->addRow(m_sweep);

    m_sweepAxis = new QComboBox(sInc);
    m_sweepAxis->addItem(QStringLiteral("θ"));   // index 0
    m_sweepAxis->addItem(QStringLiteral("φ"));   // index 1
    m_sweepAxis->setMaximumWidth(70);
    sInc->form()->addRow(I18n::tr("sct_sweep_axis"), m_sweepAxis);

    auto *swRow = new QHBoxLayout();
    m_sweepFrom = numEdit("0", 70, sInc);
    m_sweepTo   = numEdit("180", 70, sInc);
    m_sweepPts  = numEdit("37", 70, sInc);
    swRow->addWidget(m_sweepFrom);
    swRow->addWidget(new QLabel("〜", sInc));
    swRow->addWidget(m_sweepTo);
    swRow->addWidget(new QLabel("°  (", sInc));
    swRow->addWidget(m_sweepPts);
    swRow->addWidget(new QLabel(I18n::tr("sct_points") + QStringLiteral(")"), sInc));
    swRow->addStretch(1);
    sInc->form()->addRow(I18n::tr("sct_sweep_range"), swRow);

    // スイープが「N 回実行」であることを明示する (点数ぶん時間がかかる)
    auto *howNote = new QLabel(I18n::tr("sct_sweep_how"), sInc);
    howNote->setWordWrap(true);
    howNote->setStyleSheet("font-size:11px; color:palette(mid);");
    sInc->form()->addRow(howNote);

    // 実行 / 進捗 / CSV
    auto *runRow = new QHBoxLayout();
    m_sweepRun = new QPushButton(I18n::tr("sct_sweep_run"), sInc);
    m_sweepCsv = new QPushButton(I18n::tr("sct_sweep_csv"), sInc);
    m_sweepCsv->setEnabled(false);
    m_sweepProgress = new QProgressBar(sInc);
    m_sweepProgress->setVisible(false);
    runRow->addWidget(m_sweepRun);
    runRow->addWidget(m_sweepCsv);
    runRow->addWidget(m_sweepProgress, 1);
    sInc->form()->addRow(runRow);
    m_sweepStatus = new QLabel(I18n::tr("sct_sweep_idle"), sInc);
    m_sweepStatus->setWordWrap(true);
    sInc->form()->addRow(m_sweepStatus);

    m_sweepTable = new QTableWidget(0, 4, sInc);
    m_sweepTable->setHorizontalHeaderLabels({
        I18n::tr("sct_sweep_col_angle"), I18n::tr("sct_sweep_col_status"),
        I18n::tr("sct_sweep_col_peak"), I18n::tr("sct_sweep_col_dir") });
    m_sweepTable->horizontalHeader()->setStretchLastSection(true);
    m_sweepTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_sweepTable->setMinimumHeight(140);
    sInc->form()->addRow(m_sweepTable);

    // 円偏波のみ未実装 (θ/φ/偏波とスイープは配線済み — 絶対規則 5)
    auto *sweepNote = new QLabel(I18n::tr("sct_sweep_notimpl"), sInc);
    sweepNote->setWordWrap(true);
    sweepNote->setStyleSheet("font-size:11px; color:palette(mid);");
    sInc->form()->addRow(sweepNote);
    v->addWidget(sInc);

    // ── RCS ────────────────────────────────────────────────────────────────
    auto *sRcs = new SectionBox(I18n::tr("sct_rcs"), body);
    m_rcsMono = new QCheckBox(I18n::tr("sct_rcs_mono"), sRcs);
    m_rcsMono->setChecked(true);
    sRcs->form()->addRow(m_rcsMono);
    m_rcsBi = new QCheckBox(I18n::tr("sct_rcs_bi"), sRcs);
    sRcs->form()->addRow(m_rcsBi);
    m_rcsUnit = new QComboBox(sRcs);
    m_rcsUnit->addItems({ "m²", "dBsm", "σ/λ²" });
    m_rcsUnit->setCurrentIndex(1);                // 既定 "dbsm"
    sRcs->form()->addRow(I18n::tr("sct_unit"), m_rcsUnit);
    m_rcsMatrix = new QCheckBox(I18n::tr("sct_rcs_matrix"), sRcs);
    sRcs->form()->addRow(m_rcsMatrix);
    // モノ / バイ / 散乱行列は下の結果表の内容を決める (refreshRcsResult)
    for (QCheckBox *c : { m_rcsMono, m_rcsBi, m_rcsMatrix })
        connect(c, &QCheckBox::toggled, this,
                [this](bool) { refreshRcsResult(); });

    // ── 実行結果の RCS (<kernel>.log の "=== cross section ===") ─────────
    // カーネルは平面波入射の問題について後方 / 前方散乱断面積を **m² の実値**
    // で書く (sol/outputChars.c:37 — IPlanewave && NFreq2 のときだけ)。
    // ここはそれを読んで単位を換算するだけで、値そのものはカーネルの出力。
    m_rcsResultNote = new QLabel(sRcs);
    m_rcsResultNote->setWordWrap(true);
    m_rcsResultNote->setStyleSheet("font-size:11px; color:palette(mid);");
    sRcs->vbox()->addWidget(m_rcsResultNote);
    m_rcsTable = new QTableWidget(0, 6, sRcs);
    m_rcsTable->setHorizontalHeaderLabels(
        { I18n::tr("sct_res_freq"), I18n::tr("sct_res_back"),
          I18n::tr("sct_res_mie_b"), I18n::tr("sct_res_fwd"),
          I18n::tr("sct_res_mie_f"), I18n::tr("sct_res_ka") });
    m_rcsTable->horizontalHeader()->setStretchLastSection(true);
    m_rcsTable->verticalHeader()->setVisible(false);
    m_rcsTable->setMinimumHeight(110);
    m_rcsTable->setVisible(false);
    sRcs->vbox()->addWidget(m_rcsTable);
    connect(m_rcsUnit, &QComboBox::currentIndexChanged,
            this, &ScatteringTab::refreshRcsResult);

    // ── バイスタティック RCS / 偏波散乱行列 (far1d.log) ────────────────────
    auto *sBi = new SectionBox(I18n::tr("sct_bi_sec"), sRcs);
    m_biTable = new QTableWidget(0, 5, sBi);
    m_biTable->setHorizontalHeaderLabels(
        { I18n::tr("sct_bi_col_plane"), I18n::tr("sct_bi_col_back"),
          I18n::tr("sct_bi_col_max"), I18n::tr("sct_bi_col_maxat"),
          I18n::tr("sct_bi_col_min") });
    m_biTable->horizontalHeader()->setStretchLastSection(true);
    m_biTable->verticalHeader()->setVisible(false);
    m_biTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_biTable->setMinimumHeight(110);
    m_biTable->setVisible(false);
    sBi->vbox()->addWidget(m_biTable);
    m_biNote = new QLabel(sBi);
    m_biNote->setWordWrap(true);
    m_biNote->setStyleSheet("font-size:11px; color:palette(mid);");
    sBi->vbox()->addWidget(m_biNote);
    m_mxNote = new QLabel(sBi);
    m_mxNote->setWordWrap(true);
    m_mxNote->setVisible(false);
    sBi->vbox()->addWidget(m_mxNote);
    // 両偏波 (2 回実行) の行列
    m_mxBox = new QWidget(sBi);
    auto *mxV = new QVBoxLayout(m_mxBox);
    mxV->setContentsMargins(0, 0, 0, 0);
    auto *mxHow = new QLabel(I18n::tr("sct_mx_how"), m_mxBox);
    mxHow->setWordWrap(true);
    mxHow->setStyleSheet("font-size:11px; color:palette(mid);");
    mxV->addWidget(mxHow);
    auto *mxRow = new QHBoxLayout();
    m_mxRun = new QPushButton(I18n::tr("sct_mx_run"), m_mxBox);
    m_mxRun->setObjectName(QStringLiteral("sct_mx_run"));
    m_mxStatus = new QLabel(m_mxBox);
    m_mxStatus->setObjectName(QStringLiteral("sct_mx_status"));
    m_mxStatus->setWordWrap(true);
    mxRow->addWidget(m_mxRun);
    mxRow->addWidget(m_mxStatus, 1);
    mxV->addLayout(mxRow);
    m_mxTable = new QTableWidget(0, 5, m_mxBox);
    m_mxTable->setObjectName(QStringLiteral("sct_mx_table"));
    m_mxTable->setHorizontalHeaderLabels(
        { I18n::tr("sct_res_freq"), QStringLiteral("σ_HH"),
          QStringLiteral("σ_HV"), QStringLiteral("σ_VH"),
          QStringLiteral("σ_VV") });
    m_mxTable->horizontalHeader()->setStretchLastSection(true);
    m_mxTable->verticalHeader()->setVisible(false);
    m_mxTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_mxTable->setMinimumHeight(110);
    m_mxTable->setVisible(false);
    mxV->addWidget(m_mxTable);
    m_mxBox->setVisible(false);
    sBi->vbox()->addWidget(m_mxBox);
    sRcs->vbox()->addWidget(sBi);
    v->addWidget(sRcs);

    // ── 近傍/遠方界変換 / NTFF ─────────────────────────────────────────────
    auto *sNtff = new SectionBox(I18n::tr("sct_ntff"), body);
    m_ntffExtract = new QCheckBox(I18n::tr("sct_ntff_extract"), sNtff);
    m_ntffExtract->setChecked(true);
    sNtff->form()->addRow(m_ntffExtract);
    m_ntffSurface = new QComboBox(sNtff);
    m_ntffSurface->addItem(I18n::tr("sct_ntff_box"));
    m_ntffSurface->addItem(I18n::tr("sct_ntff_sphere"));
    m_ntffSurface->setCurrentIndex(0);            // 既定 "box"
    sNtff->form()->addRow(I18n::tr("sct_ntff_surface"), m_ntffSurface);
    m_ntffWide = new QCheckBox(I18n::tr("sct_ntff_wide"), sNtff);
    sNtff->form()->addRow(m_ntffWide);
    sNtff->form()->addRow(
        tabhelp::unwiredNote(sNtff, I18n::tr("sct_uw_ntff")));
    v->addWidget(sNtff);

    // ── その他散乱量 ──────────────────────────────────────────────────────
    auto *sMisc = checkSection(body, "sct_misc", kMiscKeys, kMiscOn,
                               int(sizeof(kMiscKeys) / sizeof(kMiscKeys[0])),
                               &m_misc);
    // Mie のチェックは上の結果表に理論値の列を足す
    if (m_misc.size() > 4 && m_misc[4])
        connect(m_misc[4], &QCheckBox::toggled,
                this, &ScatteringTab::refreshRcsResult);
    // 消散・散乱・吸収 (1 回実行)
    m_csBox = new QWidget(sMisc);
    auto *csV = new QVBoxLayout(m_csBox);
    csV->setContentsMargins(0, 0, 0, 0);
    auto *csHow = new QLabel(I18n::tr("sct_cs_how"), m_csBox);
    csHow->setWordWrap(true);
    csHow->setStyleSheet("font-size:11px; color:palette(mid);");
    csV->addWidget(csHow);
    auto *csRow = new QHBoxLayout();
    m_csRun = new QPushButton(I18n::tr("sct_cs_run"), m_csBox);
    m_csRun->setObjectName(QStringLiteral("sct_cs_run"));
    m_csStatus = new QLabel(m_csBox);
    m_csStatus->setObjectName(QStringLiteral("sct_cs_status"));
    m_csStatus->setWordWrap(true);
    csRow->addWidget(m_csRun);
    csRow->addWidget(m_csStatus, 1);
    csV->addLayout(csRow);
    m_csTable = new QTableWidget(0, 4, m_csBox);
    m_csTable->setObjectName(QStringLiteral("sct_cs_table"));
    m_csTable->setHorizontalHeaderLabels(
        { I18n::tr("sct_res_freq"), I18n::tr("sct_cs_ext"),
          I18n::tr("sct_cs_sca"), I18n::tr("sct_cs_abs") });
    m_csTable->horizontalHeader()->setStretchLastSection(true);
    m_csTable->verticalHeader()->setVisible(false);
    m_csTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_csTable->setMinimumHeight(110);
    csV->addWidget(m_csTable);
    m_csBox->setVisible(false);
    sMisc->vbox()->addWidget(m_csBox);
    for (int i : { 2, 3 })                 // σ_abs / σ_ext
        connect(m_misc[i], &QCheckBox::toggled,
                this, &ScatteringTab::refreshPolMatrix);
    // 周期構造の透過率・反射率 (1 回実行)
    m_fsBox = new QWidget(sMisc);
    auto *fsV = new QVBoxLayout(m_fsBox);
    fsV->setContentsMargins(0, 0, 0, 0);
    auto *fsHow = new QLabel(I18n::tr("sct_fs_how"), m_fsBox);
    fsHow->setWordWrap(true);
    fsHow->setStyleSheet("font-size:11px; color:palette(mid);");
    fsV->addWidget(fsHow);
    auto *fsRow = new QHBoxLayout();
    m_fsRun = new QPushButton(I18n::tr("sct_fs_run"), m_fsBox);
    m_fsRun->setObjectName(QStringLiteral("sct_fs_run"));
    m_fsStatus = new QLabel(m_fsBox);
    m_fsStatus->setObjectName(QStringLiteral("sct_fs_status"));
    m_fsStatus->setWordWrap(true);
    fsRow->addWidget(m_fsRun);
    fsRow->addWidget(m_fsStatus, 1);
    fsV->addLayout(fsRow);
    m_fsPlot = new MiniPlot(m_fsBox);
    m_fsPlot->setMinimumHeight(150);
    m_fsPlot->setYRange(0.0, 1.05);
    m_fsPlot->setLabels(QStringLiteral("GHz"), QStringLiteral("T / R"));
    fsV->addWidget(m_fsPlot);
    m_fsTable = new QTableWidget(0, 5, m_fsBox);
    m_fsTable->setObjectName(QStringLiteral("sct_fs_table"));
    m_fsTable->setHorizontalHeaderLabels(
        { I18n::tr("sct_res_freq"), I18n::tr("sct_fs_t"), I18n::tr("sct_fs_r"),
          I18n::tr("sct_fs_rest"), I18n::tr("sct_fs_x") });
    m_fsTable->horizontalHeader()->setStretchLastSection(true);
    m_fsTable->verticalHeader()->setVisible(false);
    m_fsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_fsTable->setMinimumHeight(150);
    fsV->addWidget(m_fsTable);
    m_fsBox->setVisible(false);
    sMisc->vbox()->addWidget(m_fsBox);
    connect(m_misc[1], &QCheckBox::toggled,
            this, &ScatteringTab::refreshPolMatrix);
    // シールド効果 (1 回実行)
    m_seBox = new QWidget(sMisc);
    auto *seV = new QVBoxLayout(m_seBox);
    seV->setContentsMargins(0, 0, 0, 0);
    auto *seHow = new QLabel(I18n::tr("sct_se_how"), m_seBox);
    seHow->setWordWrap(true);
    seHow->setStyleSheet("font-size:11px; color:palette(mid);");
    seV->addWidget(seHow);
    auto *seRow = new QHBoxLayout();
    m_seRun = new QPushButton(I18n::tr("sct_se_run"), m_seBox);
    m_seRun->setObjectName(QStringLiteral("sct_se_run"));
    m_seStatus = new QLabel(m_seBox);
    m_seStatus->setObjectName(QStringLiteral("sct_se_status"));
    m_seStatus->setWordWrap(true);
    seRow->addWidget(m_seRun);
    seRow->addWidget(m_seStatus, 1);
    seV->addLayout(seRow);
    m_seTable = new QTableWidget(0, 4, m_seBox);
    m_seTable->setObjectName(QStringLiteral("sct_se_table"));
    m_seTable->setHorizontalHeaderLabels(
        { I18n::tr("sct_res_freq"), I18n::tr("sct_se_probe"),
          I18n::tr("sct_se_e"), I18n::tr("sct_se_h") });
    m_seTable->horizontalHeader()->setStretchLastSection(true);
    m_seTable->verticalHeader()->setVisible(false);
    m_seTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_seTable->setMinimumHeight(110);
    seV->addWidget(m_seTable);
    m_seBox->setVisible(false);
    sMisc->vbox()->addWidget(m_seBox);
    connect(m_misc[0], &QCheckBox::toggled,
            this, &ScatteringTab::refreshPolMatrix);
    v->addWidget(sMisc);

    v->addStretch(1);
    setWidget(body);
    setWidgetResizable(true);
    setFrameShape(QFrame::NoFrame);

    // ── スイープ実行 ─────────────────────────────────────────────────────
    m_sweeper = new SweepRunner(this);
    connect(m_sweeper, &SweepRunner::logLine, this, &ScatteringTab::sweepLog);
    connect(m_sweeper, &SweepRunner::pointStarted, this,
            [this](int i, int n, const QString &label) {
        m_sweepProgress->setRange(0, n);
        m_sweepProgress->setValue(i);
        m_sweepStatus->setText(
            I18n::tr("sct_sweep_running").arg(i + 1).arg(n).arg(label));
    });
    connect(m_sweeper, &SweepRunner::pointFinished, this,
            [this](int, const SweepResult &r) {
        const int row = m_sweepTable->rowCount();
        m_sweepTable->insertRow(row);
        m_sweepTable->setItem(row, 0, tabhelp::roItem(
            QString::number(r.value, 'g', 6)));
        m_sweepTable->setItem(row, 1, tabhelp::roItem(
            r.ok ? I18n::tr("sct_sweep_ok") : I18n::tr("sct_sweep_ng")));
        // ピークが無いのは「遠方界を出していない」ケース — 空欄にせず理由を出す
        m_sweepTable->setItem(row, 2, tabhelp::roItem(
            r.hasPeak ? QString::number(r.peakEAbs_dB, 'f', 3)
                      : I18n::tr("sct_sweep_nofar")));
        m_sweepTable->setItem(row, 3, tabhelp::roItem(
            QFileInfo(r.dir).fileName()));
        m_sweepProgress->setValue(m_sweepTable->rowCount());
    });
    connect(m_sweeper, &SweepRunner::finished, this, [this](bool ok) {
        const QVector<SweepResult> &rs = m_sweeper->results();
        int good = 0;
        for (const SweepResult &r : rs) if (r.ok) ++good;
        m_sweepStatus->setText(
            ok ? I18n::tr("sct_sweep_done").arg(rs.size())
               : I18n::tr("sct_sweep_failed").arg(good).arg(rs.size()));
        m_sweepProgress->setVisible(false);
        m_sweepRun->setText(I18n::tr("sct_sweep_run"));
        m_sweepCsv->setEnabled(!rs.isEmpty());
        updateSweepUi();
    });
    connect(m_sweepRun, &QPushButton::clicked, this, &ScatteringTab::startSweep);
    connect(m_sweepCsv, &QPushButton::clicked, this, &ScatteringTab::exportCsv);

    // ── 偏波散乱行列 (V / H の 2 回実行) ───────────────────────────────
    m_mxRunner = new SweepRunner(this);
    connect(m_mxRunner, &SweepRunner::logLine, this, &ScatteringTab::sweepLog);
    connect(m_mxRunner, &SweepRunner::pointStarted, this,
            [this](int i, int, const QString &) {
        m_mxStatus->setText(I18n::tr("sct_mx_running")
            .arg(i == 0 ? QStringLiteral("V") : QStringLiteral("H")).arg(i + 1));
    });
    connect(m_mxRunner, &SweepRunner::finished, this, [this](bool) {
        if (!m_mxStopped)
            m_mxResult = polarimetricMatrix(m_mxRunner->results(), m_mxTheta,
                                            m_mxPhi, m_mxCenter);
        m_mxFailed = m_mxResult.isEmpty() && !m_mxStopped;
        refreshPolMatrix();
    });
    m_csRunner = new SweepRunner(this);
    connect(m_csRunner, &SweepRunner::logLine, this, &ScatteringTab::sweepLog);
    connect(m_csRunner, &SweepRunner::finished, this, [this](bool) {
        const QVector<SweepResult> &rs = m_csRunner->results();
        if (rs.size() == 1 && !m_csStopped)
            m_csResult = crossSections(rs.first(), m_csSetup);
        m_csFailed = m_csResult.isEmpty() && !m_csStopped;
        refreshPolMatrix();
    });
    connect(m_csRun, &QPushButton::clicked,
            this, &ScatteringTab::startCrossSections);
    m_seRunner = new SweepRunner(this);
    connect(m_seRunner, &SweepRunner::logLine, this, &ScatteringTab::sweepLog);
    connect(m_seRunner, &SweepRunner::finished, this, [this](bool) {
        const QVector<SweepResult> &rs = m_seRunner->results();
        if (rs.size() == 1 && !m_seStopped)
            m_seResult = shieldingPoints(rs.first(), m_seProbes);
        m_seFailed = m_seResult.isEmpty() && !m_seStopped;
        refreshPolMatrix();
    });
    connect(m_seRun, &QPushButton::clicked,
            this, &ScatteringTab::startShielding);
    m_fsRunner = new SweepRunner(this);
    connect(m_fsRunner, &SweepRunner::logLine, this, &ScatteringTab::sweepLog);
    connect(m_fsRunner, &SweepRunner::finished, this, [this](bool) {
        const QVector<SweepResult> &rs = m_fsRunner->results();
        if (rs.size() == 1 && !m_fsStopped)
            m_fsResult = fssPoints(rs.first(), m_fsSetup);
        m_fsFailed = m_fsResult.isEmpty() && !m_fsStopped;
        refreshPolMatrix();
    });
    connect(m_fsRun, &QPushButton::clicked, this, &ScatteringTab::startFss);
    connect(m_mxRun, &QPushButton::clicked, this, &ScatteringTab::startPolMatrix);
    connect(project, &Project::loaded, this, [this] {
        // 開く前の問題の結果は出さない
        m_mxStopped = m_csStopped = m_seStopped = m_fsStopped = true;
        if (m_mxRunner->isRunning()) m_mxRunner->stop();
        if (m_csRunner->isRunning()) m_csRunner->stop();
        if (m_seRunner->isRunning()) m_seRunner->stop();
        if (m_fsRunner->isRunning()) m_fsRunner->stop();
        m_mxResult.clear();
        m_csResult.clear();
        m_seResult.clear();
        m_fsResult.clear();
        m_mxFailed = m_csFailed = m_seFailed = m_fsFailed = false;
        refreshPolMatrix();
    });
    connect(project, &Project::changed, this, [this] {
        m_mxStale = m_csStale = m_seStale = m_fsStale = true;
        refreshPolMatrix();
    });

    // スイープ範囲はスイープ ON のときだけ編集可 (モックのラベル順を維持)
    connect(m_sweep, &QCheckBox::toggled, this, [this] {
        apply();
        updateSweepUi();
    });
    updateSweepUi();

    // ── 入射波 (θ/φ/偏波) の配線: Project::planewave() の View ────────────
    connect(m_theta, &QLineEdit::editingFinished, this, &ScatteringTab::apply);
    connect(m_phi,   &QLineEdit::editingFinished, this, &ScatteringTab::apply);
    connect(m_pol, &QComboBox::currentIndexChanged, this, &ScatteringTab::apply);
    connect(m_sweepAxis, &QComboBox::currentIndexChanged, this,
            &ScatteringTab::apply);
    for (QLineEdit *e : { m_sweepFrom, m_sweepTo, m_sweepPts })
        connect(e, &QLineEdit::editingFinished, this, [this] {
            apply();
            updateSweepUi();
        });

    // SourceTab など他ビューでの平面波編集も反映する (同一モデルの共有)
    connect(project, &Project::loaded,  this, &ScatteringTab::refresh);
    connect(project, &Project::loaded,  this, &ScatteringTab::refreshRcsResult);
    connect(project, &Project::changed, this, &ScatteringTab::refresh);
    refresh();
    // 実行結果の RCS はモデルではなくファイル (<kernel>.log) から来るので、
    // 構築時にも一度読む (loaded シグナルはタブ生成前に飛んでいることがある)
    refreshRcsResult();
}

// widgets → model。入射波 (θ/φ/偏波) のみ。平面波の有効/無効は SourceTab が
// 受け持つため enabled には触れない (planewave 行の書出条件は enabled)。
void ScatteringTab::apply()
{
    if (m_updating) return;
    PlaneWave &pw = m_p->planewave();
    pw.theta = m_theta->text().toDouble();
    pw.phi   = m_phi->text().toDouble();
    // pol 対応は SourceTab と同一: index 0 = V → 1, index 1 = H → 2。
    // 円偏波 (index 2) は選択不可だが、万一の場合もモデルへは書かない。
    if (m_pol->currentIndex() >= 0 && m_pol->currentIndex() <= 1)
        pw.pol = m_pol->currentIndex() + 1;

    ScatteringOpts &s = m_p->scattering();
    s.sweepEnabled = m_sweep->isChecked();
    s.sweepAxis = qBound(0, m_sweepAxis->currentIndex(), 1);
    s.sweepFrom_deg = m_sweepFrom->text().toDouble();
    s.sweepTo_deg = m_sweepTo->text().toDouble();
    s.sweepPoints = m_sweepPts->text().toInt();
    m_p->touch();
}

// スイープ設定の有効性で操作可否を決める。
// 不正な範囲のまま「実行」を押せると、押してから初めて失敗する
// (.claude/rules/gui.md: 警告表示だけで済ませず実行をブロックする)。
void ScatteringTab::updateSweepUi()
{
    const bool on = m_sweep->isChecked();
    const bool busy = m_sweeper && m_sweeper->isRunning();
    m_sweepAxis->setEnabled(on && !busy);
    m_sweepFrom->setEnabled(on && !busy);
    m_sweepTo->setEnabled(on && !busy);
    m_sweepPts->setEnabled(on && !busy);

    const ScatteringOpts &s = m_p->scattering();
    const bool valid = s.sweepValid();
    m_sweepRun->setEnabled(on && (busy || valid));
    m_sweepRun->setToolTip(valid ? QString() : I18n::tr("sct_sweep_need"));
    if (!busy && on && !valid)
        m_sweepStatus->setText(I18n::tr("sct_sweep_need"));
}

void ScatteringTab::startSweep()
{
    if (m_sweeper->isRunning()) {   // 実行中の押下は中止
        m_sweeper->stop();
        return;
    }
    const ScatteringOpts &s = m_p->scattering();
    if (!s.sweepValid()) {
        m_sweepStatus->setText(I18n::tr("sct_sweep_need"));
        return;
    }
    SweepConfig cfg;
    cfg.kind = (s.sweepAxis == 1) ? SweepKind::PlaneWavePhi
                                  : SweepKind::PlaneWaveTheta;
    cfg.from = s.sweepFrom_deg;
    cfg.to = s.sweepTo_deg;
    cfg.points = s.sweepPoints;
    cfg.run = m_runCfg;
    // スイープは 1 点ずつ完結させる (ポストまで走らせて far1d.log を出す)
    cfg.run.mode = RunMode::Both;
    cfg.run.kernel = Runner::kernelForProject(*m_p);

    m_sweepTable->setRowCount(0);
    m_sweepCsv->setEnabled(false);
    m_sweepProgress->setVisible(true);
    m_sweepProgress->setRange(0, cfg.points);
    m_sweepProgress->setValue(0);
    if (!m_sweeper->start(*m_p, cfg)) {
        m_sweepProgress->setVisible(false);
        m_sweepStatus->setText(m_sweeper->busyDir().isEmpty()
            ? I18n::tr("sct_sweep_need")
            : I18n::tr("run_dir_busy").arg(m_sweeper->busyDir()));
        return;
    }
    m_sweepRun->setText(I18n::tr("sct_sweep_stop"));
    updateSweepUi();
}

void ScatteringTab::exportCsv()
{
    const QVector<SweepResult> &rs = m_sweeper->results();
    if (rs.isEmpty()) return;
    const QString p = QFileDialog::getSaveFileName(
        this, I18n::tr("sct_sweep_saveto"),
        QStringLiteral("sweep.csv"), QStringLiteral("CSV (*.csv)"));
    if (p.isEmpty()) return;
    QFile f(p);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        emit sweepLog(QStringLiteral("sweep: cannot write %1: %2")
                          .arg(p, f.errorString()));
        return;
    }
    f.write(SweepRunner::toCsv(rs).toUtf8());
    emit sweepLog(QStringLiteral("sweep: wrote %1").arg(p));
}

// ── 偏波散乱行列を 2 回の実行で揃える ───────────────────────────────────────
void ScatteringTab::startPolMatrix()
{
    if (m_mxRunner->isRunning()) {
        m_mxStopped = true;
        m_mxRunner->stop();
        return;
    }
    if (polarimetricBlock(*m_p) != PolRunBlock::Ok) return;
    SweepConfig cfg = polarimetricSweep();
    cfg.run = m_runCfg;
    cfg.run.mode = RunMode::Both;
    cfg.run.kernel = Kernel::FDTD;
    // 入射角スイープ (sweep/) の結果を上書きしない
    const QString wd = Runner::resolveWorkingDir(m_p, cfg.run);
    if (!wd.isEmpty())
        cfg.baseDir = QDir(wd).filePath(QStringLiteral("polarimetric"));
    m_mxTheta = m_p->planewave().theta;
    m_mxPhi   = m_p->planewave().phi;
    for (int a = 0; a < 3; ++a)
        m_mxCenter[a] = 0.5 * (m_p->mesh(a).min() + m_p->mesh(a).max());
    m_mxResult.clear();
    m_mxFailed = false;
    m_mxStale  = false;
    m_mxStopped = false;
    if (!m_mxRunner->start(*m_p, cfg)) {
        m_mxFailed = true;
        refreshPolMatrix();
        if (!m_mxRunner->busyDir().isEmpty())
            m_mxStatus->setText(I18n::tr("run_dir_busy").arg(m_mxRunner->busyDir()));
        return;
    }
    refreshPolMatrix();
}

void ScatteringTab::refreshPolMatrix()
{
    if (!m_mxBox || !m_mxRunner) return;
    m_mxBox->setVisible(m_rcsMatrix->isChecked());
    const bool mxBusy = m_mxRunner->isRunning();
    const char *why = nullptr;
    switch (polarimetricBlock(*m_p)) {
    case PolRunBlock::Ok:          break;
    case PolRunBlock::NotFdtd:     why = "sct_mx_b_kernel"; break;
    case PolRunBlock::NoPlaneWave: why = "sct_mx_b_pw";     break;
    case PolRunBlock::HasFeed:     why = "sct_mx_b_feed";   break;
    case PolRunBlock::NoFreq2:     why = "sct_mx_b_f2";     break;
    case PolRunBlock::Periodic:    why = "sct_mx_b_pbc";    break;
    }
    refreshShielding(why);
    refreshFss();
    refreshCrossSections(why);
    m_mxRun->setText(I18n::tr(mxBusy ? "sct_mx_stop" : "sct_mx_run"));
    m_mxRun->setEnabled(mxBusy || !why);
    m_mxTable->setRowCount(0);
    m_mxTable->setVisible(!m_mxResult.isEmpty());
    if (mxBusy) return;                    // 文言は pointStarted が出す
    if (m_mxResult.isEmpty()) {
        m_mxStatus->setText(why ? I18n::tr(why)
                                : m_mxFailed ? I18n::tr("sct_mx_failed") : QString());
        return;
    }
    m_mxStatus->setText(I18n::tr("sct_mx_done")
                            .arg(QString::number(m_mxTheta, 'g', 6),
                                 QString::number(m_mxPhi, 'g', 6))
                        + (m_mxStale ? QStringLiteral(" — ") + I18n::tr("sct_mx_stale")
                                     : QString()));
    for (const PolMatrix &m : m_mxResult) {
        const int r = m_mxTable->rowCount();
        m_mxTable->insertRow(r);
        m_mxTable->setItem(r, 0, tabhelp::roItem(
            QStringLiteral("%1 MHz").arg(m.freqHz * 1e-6, 0, 'g', 6)));
        const double v[4] = { m.hh, m.hv, m.vh, m.vv };
        const double d[4] = { m.hhDeg, m.hvDeg, m.vhDeg, m.vvDeg };
        const double top = *std::max_element(v, v + 4);
        for (int c = 0; c < 4; ++c) {
            QString text = rcsText(v[c], m.freqHz);
            // 最大より 60 dB 以上小さい要素は計算の雑音なので、位相は出さない
            if (v[c] > 1e-6 * top)
                text += QStringLiteral(" ∠ %1°").arg(d[c], 0, 'f', 1);
            m_mxTable->setItem(r, c + 1, tabhelp::roItem(text));
        }
    }
    m_mxTable->resizeColumnsToContents();
}

// ── 消散・散乱・吸収断面積 (kernel/ScatterCrossSections) ─────────────────────
void ScatteringTab::startCrossSections()
{
    if (m_csRunner->isRunning()) {
        m_csStopped = true;
        m_csRunner->stop();
        return;
    }
    if (polarimetricBlock(*m_p) != PolRunBlock::Ok) return;
    SweepConfig cfg = crossSectionSweep(*m_p);
    cfg.run = m_runCfg;
    cfg.run.mode = RunMode::Both;
    cfg.run.kernel = Kernel::FDTD;
    const QString wd = Runner::resolveWorkingDir(m_p, cfg.run);
    if (!wd.isEmpty())
        cfg.baseDir = QDir(wd).filePath(QStringLiteral("cross_sections"));
    m_csSetup = crossSectionSetup(*m_p);
    m_csResult.clear();
    m_csFailed = m_csStale = m_csStopped = false;
    if (!m_csRunner->start(*m_p, cfg)) {
        m_csFailed = true;
        refreshPolMatrix();
        if (!m_csRunner->busyDir().isEmpty())
            m_csStatus->setText(I18n::tr("run_dir_busy").arg(m_csRunner->busyDir()));
        return;
    }
    refreshPolMatrix();
}

// why: 実行できない理由のキー (nullptr = 実行できる)
void ScatteringTab::refreshCrossSections(const char *why)
{
    if (!m_csBox || !m_csRunner) return;
    m_csBox->setVisible(m_misc[2]->isChecked() || m_misc[3]->isChecked());
    const bool busy = m_csRunner->isRunning();
    m_csRun->setText(I18n::tr(busy ? "sct_mx_stop" : "sct_cs_run"));
    m_csRun->setEnabled(busy || !why);
    m_csTable->setRowCount(0);
    m_csTable->setVisible(!m_csResult.isEmpty());
    m_csTable->setColumnHidden(3, !m_misc[2]->isChecked());
    if (busy) {
        m_csStatus->setText(I18n::tr("sct_cs_running"));
        return;
    }
    if (m_csResult.isEmpty()) {
        m_csStatus->setText(why ? I18n::tr(why)
                                : m_csFailed ? I18n::tr("sct_mx_failed") : QString());
        return;
    }
    m_csStatus->setText(I18n::tr("sct_cs_done")
                            .arg(QString::number(m_csSetup.theta, 'g', 6),
                                 QString::number(m_csSetup.phi, 'g', 6),
                                 m_csSetup.pol == 2 ? QStringLiteral("H")
                                                    : QStringLiteral("V"))
                        + (m_csStale ? QStringLiteral(" — ") + I18n::tr("sct_mx_stale")
                                     : QString()));
    for (const CrossSections &c : m_csResult) {
        const int r = m_csTable->rowCount();
        m_csTable->insertRow(r);
        m_csTable->setItem(r, 0, tabhelp::roItem(
            QStringLiteral("%1 MHz").arg(c.freqHz * 1e-6, 0, 'g', 6)));
        m_csTable->setItem(r, 1, tabhelp::roItem(rcsText(c.ext, c.freqHz)));
        m_csTable->setItem(r, 2, tabhelp::roItem(rcsText(c.sca, c.freqHz)));
        auto *a = tabhelp::roItem(c.absResolved() ? rcsText(c.abs, c.freqHz)
                                                  : I18n::tr("sct_cs_zero"));
        if (!c.absResolved())
            a->setToolTip(I18n::tr("sct_cs_diff")
                              .arg(c.abs, 0, 'g', 3).arg(c.absFloor, 0, 'g', 3));
        m_csTable->setItem(r, 3, a);
    }
    m_csTable->resizeColumnsToContents();
}

// ── シールド効果 (kernel/ShieldingRun) ─────────────────────────────────────
void ScatteringTab::startShielding()
{
    if (m_seRunner->isRunning()) {
        m_seStopped = true;
        m_seRunner->stop();
        return;
    }
    SweepConfig cfg = shieldingSweep(*m_p);
    cfg.run = m_runCfg;
    cfg.run.mode = RunMode::Both;
    cfg.run.kernel = Kernel::FDTD;
    const QString wd = Runner::resolveWorkingDir(m_p, cfg.run);
    if (!wd.isEmpty())
        cfg.baseDir = QDir(wd).filePath(QStringLiteral("shielding"));
    m_seProbes = m_p->probes();
    m_seResult.clear();
    m_seFailed = m_seStale = m_seStopped = false;
    if (!m_seRunner->start(*m_p, cfg)) {
        m_seFailed = true;
        refreshPolMatrix();
        if (!m_seRunner->busyDir().isEmpty())
            m_seStatus->setText(I18n::tr("run_dir_busy").arg(m_seRunner->busyDir()));
        return;
    }
    refreshPolMatrix();
}

// why: 実行できない理由のキー (nullptr = 実行できる)
void ScatteringTab::refreshShielding(const char *why)
{
    if (!m_seBox || !m_seRunner) return;
    m_seBox->setVisible(m_misc[0]->isChecked());
    // 周期構造の遮蔽 (穴あき板など) は、断面積と違って意味を持つ
    if (polarimetricBlock(*m_p) == PolRunBlock::Periodic) why = nullptr;
    if (!why && m_p->probes().isEmpty()) why = "sct_se_noprobe";
    const bool busy = m_seRunner->isRunning();
    m_seRun->setText(I18n::tr(busy ? "sct_mx_stop" : "sct_se_run"));
    m_seRun->setEnabled(busy || !why);
    m_seTable->setRowCount(0);
    m_seTable->setVisible(!m_seResult.isEmpty());
    if (busy) {
        m_seStatus->setText(I18n::tr("sct_cs_running"));
        return;
    }
    if (m_seResult.isEmpty()) {
        m_seStatus->setText(why ? I18n::tr(why)
                                : m_seFailed ? I18n::tr("sct_mx_failed") : QString());
        return;
    }
    m_seStatus->setText(m_seStale ? I18n::tr("sct_mx_stale") : QString());
    const auto db = [](double v) {
        if (std::fabs(v) < 0.05) v = 0.0;            // "-0.0 dB" と書かない
        return std::isfinite(v) ? QStringLiteral("%1 dB").arg(v, 0, 'f', 1)
                                : QStringLiteral("∞");
    };
    for (const ShieldingPoint &q : m_seResult) {
        const Probe &pr = m_seProbes[q.probe];
        const int r = m_seTable->rowCount();
        m_seTable->insertRow(r);
        m_seTable->setItem(r, 0, tabhelp::roItem(
            QStringLiteral("%1 MHz").arg(q.freqHz * 1e-6, 0, 'g', 6)));
        m_seTable->setItem(r, 1, tabhelp::roItem(
            QStringLiteral("#%1 (%2, %3, %4) mm").arg(q.probe + 1)
                .arg(pr.x * 1e3, 0, 'g', 5).arg(pr.y * 1e3, 0, 'g', 5)
                .arg(pr.z * 1e3, 0, 'g', 5)));
        m_seTable->setItem(r, 2, tabhelp::roItem(db(q.seE_dB)));
        m_seTable->setItem(r, 3, tabhelp::roItem(db(q.seH_dB)));
    }
    m_seTable->resizeColumnsToContents();
}

// ── 周期構造の透過率・反射率 (kernel/PeriodicTransmission) ────────────────────
void ScatteringTab::startFss()
{
    if (m_fsRunner->isRunning()) {
        m_fsStopped = true;
        m_fsRunner->stop();
        return;
    }
    m_fsSetup = fssSetup(*m_p);
    SweepConfig cfg = fssSweep(m_fsSetup);
    cfg.run = m_runCfg;
    cfg.run.mode = RunMode::Both;
    cfg.run.kernel = Kernel::FDTD;
    const QString wd = Runner::resolveWorkingDir(m_p, cfg.run);
    if (!wd.isEmpty())
        cfg.baseDir = QDir(wd).filePath(QStringLiteral("transmission"));
    m_fsResult.clear();
    m_fsFailed = m_fsStale = m_fsStopped = false;
    if (!m_fsRunner->start(*m_p, cfg)) {
        m_fsFailed = true;
        refreshPolMatrix();
        if (!m_fsRunner->busyDir().isEmpty())
            m_fsStatus->setText(I18n::tr("run_dir_busy").arg(m_fsRunner->busyDir()));
        return;
    }
    refreshPolMatrix();
}

void ScatteringTab::refreshFss()
{
    if (!m_fsBox || !m_fsRunner) return;
    m_fsBox->setVisible(m_misc[1]->isChecked());
    const char *why = nullptr;
    switch (fssSetup(*m_p).block) {
    case FssBlock::Ok:          break;
    case FssBlock::NotFdtd:     why = "sct_mx_b_kernel"; break;
    case FssBlock::NoPlaneWave: why = "sct_mx_b_pw";     break;
    case FssBlock::HasFeed:     why = "sct_fs_b_feed";   break;
    case FssBlock::NoFreq2:     why = "sct_mx_b_f2";     break;
    case FssBlock::NotNormal:   why = "sct_fs_b_dir";    break;
    case FssBlock::BadPbc:      why = "sct_fs_b_pbc";    break;
    case FssBlock::OneCell:     why = "sct_fs_b_cell";   break;
    case FssBlock::NoRoom:      why = "sct_fs_b_room";   break;
    }
    const bool busy = m_fsRunner->isRunning();
    m_fsRun->setText(I18n::tr(busy ? "sct_mx_stop" : "sct_fs_run"));
    m_fsRun->setEnabled(busy || !why);
    m_fsTable->setRowCount(0);
    m_fsTable->setVisible(!m_fsResult.isEmpty());
    m_fsPlot->setVisible(m_fsResult.size() > 1);
    if (busy) {
        m_fsStatus->setText(I18n::tr("sct_cs_running"));
        return;
    }
    if (m_fsResult.isEmpty()) {
        m_fsStatus->setText(why ? I18n::tr(why)
                                : m_fsFailed ? I18n::tr("sct_mx_failed") : QString());
        return;
    }
    const auto num = [](double v) {
        if (std::fabs(v) < 0.0005) v = 0.0;          // "-0.000" と書かない
        return QString::number(v, 'f', 3);
    };
    MiniSeries t, rf;
    t.label = QStringLiteral("T");
    rf.label = QStringLiteral("R");
    rf.color = QColor("#D83B01");
    bool high = false, over = false;
    for (const FssPoint &q : m_fsResult) {
        const double ghz = q.freqHz * 1e-9;
        t.pts << QPointF(ghz, q.T);
        rf.pts << QPointF(ghz, q.R);
        high = high || q.higherOrders;
        over = over || q.T + q.R > 1.01;
        const int r = m_fsTable->rowCount();
        m_fsTable->insertRow(r);
        m_fsTable->setItem(r, 0, tabhelp::roItem(
            QStringLiteral("%1 MHz%2").arg(q.freqHz * 1e-6, 0, 'g', 6)
                .arg(q.higherOrders ? QStringLiteral(" *") : QString())));
        m_fsTable->setItem(r, 1, tabhelp::roItem(num(q.T)));
        m_fsTable->setItem(r, 2, tabhelp::roItem(num(q.R)));
        m_fsTable->setItem(r, 3, tabhelp::roItem(num(1.0 - q.T - q.R)));
        m_fsTable->setItem(r, 4, tabhelp::roItem(
            QStringLiteral("%1 / %2").arg(num(q.Tcross), num(q.Rcross))));
    }
    m_fsPlot->setSeries({ t, rf });
    m_fsTable->resizeColumnsToContents();
    QStringList notes;
    if (m_fsStale) notes << I18n::tr("sct_mx_stale");
    if (over) notes << I18n::tr("sct_fs_over");
    if (high)
        notes << I18n::tr("sct_fs_high").arg(m_fsSetup.period * 1e3, 0, 'g', 4);
    m_fsStatus->setText(notes.join(QLatin1Char('\n')));
}

// 断面積を選択中の単位で書く
QString ScatteringTab::rcsText(double sigma, double freqHz) const
{
    switch (m_rcsUnit ? m_rcsUnit->currentIndex() : 0) {
    case 1: {                                  // dBsm
        // far1d.log の下限 (−300 dB 前後) は「無い」と同じ
        const double db = sigma > 1e-20 ? em::rcsDbsm(sigma) : -HUGE_VAL;
        return std::isfinite(db) ? QStringLiteral("%1 dBsm").arg(db, 0, 'f', 2)
                                 : QStringLiteral("−∞ dBsm");
    }
    case 2:                                    // σ/λ²
        return QStringLiteral("%1 λ²")
            .arg(em::rcsPerWavelengthSq(sigma, freqHz), 0, 'g', 4);
    default:                                   // m²
        return QStringLiteral("%1 m²").arg(sigma, 0, 'g', 4);
    }
}

// model → widgets (m_updating ガード付き)
// ── 実行結果の RCS を読み直す ───────────────────────────────────────────────
// <kernel>.log の "=== cross section ===" を読み、選択中の単位で表に出す。
// 無ければ表を隠して理由を出す (空欄を並べない — 絶対規則 5)。
void ScatteringTab::refreshRcsResult()
{
    if (!m_rcsTable) return;
    m_rcsTable->setRowCount(0);
    m_rcsTable->setVisible(false);

    if (m_p->filePath().isEmpty()) {
        m_rcsResultNote->setText(I18n::tr("sct_res_none"));
        return;
    }
    const QFileInfo fi(m_p->filePath());
    // 実行はプロジェクトの隣に <ケース名>.log を作る (Runner の作業ディレクトリ)
    const QString logPath = fi.path() + QLatin1Char('/')
                            + fi.completeBaseName() + QStringLiteral(".log");
    QVector<CrossSectionPoint> cs =
        KernelResultReader::readCrossSection(logPath);
    QString used = logPath;
    if (cs.isEmpty()) {                       // ofd.log という名前でも探す
        const QString alt = fi.path() + QStringLiteral("/ofd.log");
        cs = KernelResultReader::readCrossSection(alt);
        used = alt;
    }
    const bool wantMono = !m_rcsMono || m_rcsMono->isChecked();
    if (cs.isEmpty() || !wantMono) {
        if (cs.isEmpty()) m_rcsResultNote->setText(I18n::tr("sct_res_none"));
        else              m_rcsResultNote->clear();
        refreshBistatic();
        return;
    }

    // ka の基準にする半径: 形状の最大半寸法 (外接直方体の半辺の最大)。
    // 球 (shape 2) ではこれが半径そのものになる。半対角 (外接球半径) を使うと
    // 球でも √3 倍に膨らんで ka がずれるので使わない。球以外では代表寸法の
    // 目安でしかないため、注記でそう言う。
    double radius = 0.0;
    bool isSphere = false;
    for (const Geometry &g : m_p->geometries()) {
        const double hx = 0.5 * std::fabs(g.g[1] - g.g[0]);
        const double hy = 0.5 * std::fabs(g.g[3] - g.g[2]);
        const double hz = 0.5 * std::fabs(g.g[5] - g.g[4]);
        const double h = std::max(hx, std::max(hy, hz));
        if (h > radius) { radius = h; isSphere = (g.shape == 2); }
    }
    // Mie は「その他散乱量」の Mie にチェックがあり、かつ形状が球のときだけ。
    // 球でない形へ球の厳密解を並べると比較になっていない値を出すことになる。
    const bool wantMie = (m_misc.size() > 4 && m_misc[4]
                          && m_misc[4]->isChecked());
    const bool showMie = wantMie && isSphere && radius > 0.0;
    m_rcsTable->setColumnHidden(2, !showMie);
    m_rcsTable->setColumnHidden(4, !showMie);

    const auto fmt = [this](double sigma, double f) { return rcsText(sigma, f); };
    for (const CrossSectionPoint &p : cs) {
        const int r = m_rcsTable->rowCount();
        m_rcsTable->insertRow(r);
        auto ro = [](const QString &t) {
            auto *it = new QTableWidgetItem(t);
            it->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            return it;
        };
        m_rcsTable->setItem(r, 0, ro(QStringLiteral("%1 MHz")
                                         .arg(p.freqHz * 1e-6, 0, 'g', 6)));
        m_rcsTable->setItem(r, 1, ro(fmt(p.backward_m2, p.freqHz)));
        m_rcsTable->setItem(r, 3, ro(fmt(p.forward_m2, p.freqHz)));
        if (showMie) {
            const em::MieSphereRcs m = em::pecSphereRcs(radius, p.freqHz);
            m_rcsTable->setItem(r, 2, ro(m.valid
                ? fmt(m.backward_m2, p.freqHz) : QStringLiteral("—")));
            m_rcsTable->setItem(r, 4, ro(m.valid
                ? fmt(m.forward_m2, p.freqHz) : QStringLiteral("—")));
        } else {
            m_rcsTable->setItem(r, 2, ro(QStringLiteral("—")));
            m_rcsTable->setItem(r, 4, ro(QStringLiteral("—")));
        }
        const double ka = em::sphereKa(radius, p.freqHz);
        m_rcsTable->setItem(r, 5, ro(ka > 0
            ? QStringLiteral("%1").arg(ka, 0, 'f', 3)
            : QStringLiteral("—")));
    }
    m_rcsTable->resizeColumnsToContents();
    m_rcsTable->setVisible(true);
    QString note = I18n::tr("sct_res_ok")
                       .arg(QDir::toNativeSeparators(used))
                       .arg(cs.size())
                       .arg(QString::number(radius, 'g', 4));
    if (showMie)            note += QLatin1Char(' ') + I18n::tr("sct_mie_note");
    else if (wantMie)       note += QLatin1Char(' ')
                                  + I18n::tr("sct_mie_notsphere");
    m_rcsResultNote->setText(note);
    refreshBistatic();
}

// ── バイスタティック RCS と偏波散乱行列 (far1d.log) ────────────────────────
// far1d.log の [dB] 列が RCS になるのは **平面波入射で給電点が無い問題だけ**
// (em::far1dIsRcs)。給電点があると同じ列が相対利得になるので、そのときは
// 値を出さずに理由を出す (絶対規則 5)。
void ScatteringTab::refreshBistatic()
{
    if (!m_biTable || !m_biNote) return;
    const bool wantBi = m_rcsBi && m_rcsBi->isChecked();
    const bool wantMx = m_rcsMatrix && m_rcsMatrix->isChecked();
    m_biTable->setRowCount(0);
    m_biTable->setVisible(false);
    m_mxNote->setVisible(wantMx);
    m_mxNote->clear();
    m_biNote->setVisible(wantBi || wantMx);
    refreshPolMatrix();
    if (!wantBi && !wantMx) return;

    if (m_p->filePath().isEmpty()) {
        m_biNote->setText(I18n::tr("sct_bi_none"));
        return;
    }
    if (!em::far1dIsRcs(m_p->planewave().enabled, m_p->feeds().size())) {
        m_biNote->setText(I18n::tr("sct_bi_notrcs"));
        return;
    }
    if (m_p->post().far1dNorm) {
        m_biNote->setText(I18n::tr("sct_bi_norm"));
        return;
    }
    const QFileInfo fi(m_p->filePath());
    QVector<FarPattern> pats =
        KernelResultReader::readFar1d(fi.path() + QStringLiteral("/far1d.log"));
    if (pats.isEmpty()) {
        m_biNote->setText(I18n::tr("sct_bi_none"));
        return;
    }
    const PlaneWave &pw = m_p->planewave();

    const auto fmt = [this](double sigma, double f) { return rcsText(sigma, f); };
    auto ro = [](const QString &t) {
        auto *it = new QTableWidgetItem(t);
        it->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        return it;
    };

    if (wantBi) {
        QSet<QString> planes;
        bool missingBack = false;
        for (const FarPattern &fp : pats) {
            if (fp.deg.isEmpty()) continue;
            planes.insert(fp.plane);
            int imax = 0, imin = 0;
            for (int i = 1; i < fp.eAbsDb.size(); ++i) {
                if (fp.eAbsDb[i] > fp.eAbsDb[imax]) imax = i;
                if (fp.eAbsDb[i] < fp.eAbsDb[imin]) imin = i;
            }
            // 後方 = 入射方向の点。角度の列は面によって θ だったり φ だったり
            // するので、方向で探す (面が入射方向を通らなければ無い)
            const int ib = KernelResultReader::farCutIndexAt(fp, pw.theta, pw.phi);
            if (ib < 0) missingBack = true;
            const int r = m_biTable->rowCount();
            m_biTable->insertRow(r);
            m_biTable->setItem(r, 0, ro(QStringLiteral("%1 / %2 MHz")
                                            .arg(fp.plane)
                                            .arg(fp.freqHz * 1e-6, 0, 'g', 6)));
            m_biTable->setItem(r, 1, ro(ib < 0 ? QStringLiteral("—")
                : fmt(em::rcsFromFar1dDbsm(fp.eAbsDb[ib]), fp.freqHz)));
            m_biTable->setItem(r, 2, ro(fmt(em::rcsFromFar1dDbsm(fp.eAbsDb[imax]),
                                            fp.freqHz)));
            m_biTable->setItem(r, 3, ro(QStringLiteral("%1°")
                                            .arg(fp.deg[imax], 0, 'f', 1)));
            m_biTable->setItem(r, 4, ro(fmt(em::rcsFromFar1dDbsm(fp.eAbsDb[imin]),
                                            fp.freqHz)));
        }
        m_biTable->resizeColumnsToContents();
        m_biTable->setVisible(m_biTable->rowCount() > 0);
        m_biNote->setText(I18n::tr("sct_bi_ok")
                              .arg(planes.size()).arg(pats.size())
                          + (missingBack
                                 ? QLatin1Char(' ') + I18n::tr("sct_bi_noback")
                                       .arg(QString::number(pw.theta, 'g', 6),
                                            QString::number(pw.phi, 'g', 6))
                                 : QString()));
    }

    if (wantMx) {
        // 偏波散乱行列の「入射させた偏波の列」= 後方方向の θ / φ 散乱成分。
        // 後方の点があり、θ / φ の向きが入射側と揃う面を探す
        const FarPattern *fp = nullptr;
        int ib = -1;
        bool noCols = true;
        for (const FarPattern &c : pats) {
            if (c.eThetaDb.isEmpty() || c.ePhiDb.isEmpty()) continue;
            noCols = false;
            bool basis = false;
            const int i = KernelResultReader::farCutIndexAt(c, pw.theta, pw.phi,
                                                            &basis);
            if (i >= 0 && basis) { fp = &c; ib = i; break; }
        }
        if (noCols) {
            m_mxNote->setText(I18n::tr("sct_mx_nocols"));
        } else if (!fp) {
            m_mxNote->setText(I18n::tr("sct_mx_noback")
                                  .arg(QString::number(pw.theta, 'g', 6),
                                       QString::number(pw.phi, 'g', 6)));
        } else {
            const bool h = pw.pol == 2;       // H 入射では φ 成分が同じ偏波
            const double th = em::rcsFromFar1dDbsm(fp->eThetaDb.value(ib, -300.0));
            const double ph = em::rcsFromFar1dDbsm(fp->ePhiDb.value(ib, -300.0));
            m_mxNote->setText(I18n::tr("sct_mx_fmt").arg(
                h ? QStringLiteral("H") : QStringLiteral("V"),
                fmt(h ? ph : th, fp->freqHz),
                h ? QStringLiteral("V") : QStringLiteral("H"),
                fmt(h ? th : ph, fp->freqHz)));
        }
    }
}

void ScatteringTab::refresh()
{
    m_updating = true;
    const PlaneWave &pw = m_p->planewave();
    m_theta->setText(QString::number(pw.theta, 'g', 8));
    m_phi->setText(QString::number(pw.phi, 'g', 8));
    m_pol->setCurrentIndex(pw.pol == 2 ? 1 : 0);

    const ScatteringOpts &s = m_p->scattering();
    m_sweep->setChecked(s.sweepEnabled);
    m_sweepAxis->setCurrentIndex(qBound(0, s.sweepAxis, 1));
    m_sweepFrom->setText(QString::number(s.sweepFrom_deg, 'g', 8));
    m_sweepTo->setText(QString::number(s.sweepTo_deg, 'g', 8));
    m_sweepPts->setText(QString::number(s.sweepPoints));
    m_updating = false;
    updateSweepUi();
}

SectionBox *ScatteringTab::checkSection(QWidget *parent, const char *titleKey,
                                        const char *const *keys, const bool *checked,
                                        int n, QVector<QCheckBox *> *out)
{
    auto *s = new SectionBox(I18n::tr(titleKey), parent);
    for (int i = 0; i < n; ++i) {
        auto *ck = new QCheckBox(I18n::tr(keys[i]), s);
        ck->setChecked(checked[i]);
        s->vbox()->addWidget(ck);
        out->push_back(ck);
    }
    return s;
}
