// SarTab.cpp
#include "SarTab.h"
#include "HeatingPanel.h"
#include "TabHelpers.h"
#include "../core/Project.h"
#include "../em/LayeredTissue.h"
#include "../em/SarMetrics.h"
#include "../kernel/FieldHeating.h"
#include "../widgets/MiniPlot.h"
#include "../widgets/SectionBox.h"
#include "../I18n.h"
#include "../Theme.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QFont>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStringList>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QVector>

#include <cmath>
#include <utility>

using namespace ofd;

// ── タブ固有語彙 (sar_) — file-local 登録 ───────────────────────────────────
namespace {
const bool s_i18n = [] {
    using ofd::I18n;
    // タブ名 (MainWindow 配線用)
    I18n::reg("t_sar", "🧠 SAR / 生体", "🧠 SAR / bio");

    // 概要
    I18n::reg("sar_title", "SAR / 生体電磁 解析 (IEC 62704 / IEEE 1528)",
              "SAR / bio-electromagnetics (IEC 62704 / IEEE 1528)");
    I18n::reg("sar_hint",
              "人体内の比吸収率 (SAR) を算出し、電波防護指針への適合を評価。"
              "OpenFDTD本家の代表的用途。\n"
              "FDTD で計算した形状の SAR と温度は「発熱・SAR・温度上昇の分布」で、"
              "平らな層の目安は「層構造の組織」で求めます "
              "(SAM 頭部と数値人体モデルの取り込みは未実装です)",
              "Computes the specific absorption rate (SAR) inside the human body "
              "and checks it against the RF exposure guidelines — a flagship use "
              "of the original OpenFDTD.\n"
              "“Heat, SAR and temperature rise” works on any shape computed with FDTD, and "
              "“Layered tissue” gives estimates for flat layers. (Importing the SAM head or an "
              "anatomical model is not implemented.)");
    I18n::reg("sar_model", "人体モデル", "Human model");
    I18n::reg("sar_model_head", "SAM頭部ファントム", "SAM head phantom");
    I18n::reg("sar_model_flat", "平板ファントム", "Flat phantom");
    I18n::reg("sar_model_voxel", "数値人体モデル (voxel)",
              "Numerical human model (voxel)");

    // 数値人体モデル (voxel)
    I18n::reg("sar_voxel_model", "モデル", "Model");
    I18n::reg("sar_vx_taro", "TARO (成人男性 2mm, NICT)",
              "TARO (adult male, 2 mm, NICT)");
    I18n::reg("sar_vx_hanako", "HANAKO (成人女性 2mm, NICT)",
              "HANAKO (adult female, 2 mm, NICT)");
    I18n::reg("sar_vx_duke", "Duke / Ella (Virtual Family, IT'IS)",
              "Duke / Ella (Virtual Family, IT'IS)");
    I18n::reg("sar_vx_child", "子供モデル (3歳/7歳)",
              "Child models (3 / 7 years old)");
    I18n::reg("sar_vx_icrp", "ICRP 標準ファントム", "ICRP reference phantom");
    I18n::reg("sar_tissues", "組織数", "Tissue count");
    I18n::reg("sar_tissues_val", "51 組織", "51 tissues");
    I18n::reg("sar_gabriel", "周波数依存の誘電率 (Gabriel モデル)",
              "Frequency-dependent permittivity (Gabriel model)");

    // SAM頭部ファントム
    I18n::reg("sar_liquid", "液剤", "Tissue-equivalent liquid");
    I18n::reg("sar_liq_head", "頭部液剤 (HSL)", "Head simulating liquid (HSL)");
    I18n::reg("sar_liq_body", "体部液剤 (BSL)", "Body simulating liquid (BSL)");
    I18n::reg("sar_gap", "離隔距離", "Separation distance");
    I18n::reg("sar_gap_unit", "mm (Touch / Tilt 15°)", "mm (Touch / Tilt 15°)");

    // 曝露源
    I18n::reg("sar_src_section", "曝露源 / Exposure source", "Exposure source");
    I18n::reg("sar_device", "機器", "Device");
    I18n::reg("sar_dev_phone", "スマートフォン (内蔵アンテナ)",
              "Smartphone (internal antenna)");
    I18n::reg("sar_dev_wpt", "ワイヤレス給電コイル (WPT)",
              "Wireless power transfer coil (WPT)");
    I18n::reg("sar_dev_bs", "基地局アンテナ (遠方界)",
              "Base-station antenna (far field)");
    I18n::reg("sar_dev_mri", "MRI RFコイル", "MRI RF coil");
    I18n::reg("sar_dev_wear", "ウェアラブル/イヤホン", "Wearable / earbuds");
    I18n::reg("sar_freq", "周波数", "Frequency");
    I18n::reg("sar_multiband", "複数バンド一括 (700M/1.9G/2.4G/3.5G/28G)",
              "All bands at once (700 M / 1.9 G / 2.4 G / 3.5 G / 28 G)");
    I18n::reg("sar_tx_power", "送信電力", "Transmit power");
    I18n::reg("sar_tx_power_unit", "dBm (最大送信条件)",
              "dBm (maximum transmit condition)");

    // 評価指標
    I18n::reg("sar_metrics_section", "評価指標 / Metrics", "Metrics");
    I18n::reg("sar_col_metric", "指標", "Metric");
    I18n::reg("sar_col_value", "算出値", "Computed");
    I18n::reg("sar_col_limit", "指針値", "Guideline");
    I18n::reg("sar_col_std", "規格", "Standard");
    I18n::reg("sar_col_verdict", "判定", "Verdict");
    I18n::reg("sar_m_10g", "ピーク空間平均 SAR (10g)",
              "Peak spatial-average SAR (10 g)");
    I18n::reg("sar_m_1g", "ピーク空間平均 SAR (1g)",
              "Peak spatial-average SAR (1 g)");
    I18n::reg("sar_m_wb", "全身平均 SAR", "Whole-body average SAR");
    I18n::reg("sar_m_pd", "入射電力密度 (>6GHz)",
              "Incident power density (>6 GHz)");
    I18n::reg("sar_m_temp", "温度上昇 (BioHeat連成)",
              "Temperature rise (BioHeat coupling)");
    I18n::reg("sar_std_icnirp_gp", "ICNIRP 一般環境",
              "ICNIRP general public");
    I18n::reg("sar_std_fcc", "FCC / IEEE C95.1", "FCC / IEEE C95.1");
    I18n::reg("sar_std_fcc47", "FCC 47 CFR", "FCC 47 CFR");
    I18n::reg("sar_std_ieee2019", "IEEE C95.1-2019", "IEEE C95.1-2019");
    I18n::reg("sar_std_icnirp", "ICNIRP", "ICNIRP");
    I18n::reg("sar_std_icnirp2020", "ICNIRP 2020", "ICNIRP 2020");
    I18n::reg("sar_std_ieee_th", "IEEE 熱指標", "IEEE thermal metric");
    I18n::reg("sar_ok", "適合", "Compliant");
    I18n::reg("sar_ng", "不適合", "Non-compliant");
    I18n::reg("sar_na", "対象外", "Not applicable");
    I18n::reg("sar_uneval", "未評価", "Not evaluated");
    // 曝露区分 (指針値は区分で変わる)
    I18n::reg("sar_category", "曝露区分", "Exposure category");
    I18n::reg("sar_cat_gp", "一般環境 (uncontrolled)",
              "General public (uncontrolled)");
    I18n::reg("sar_cat_occ", "職業 (controlled)", "Occupational (controlled)");
    I18n::reg("sar_m_temp_basis", "局所温度上昇 (健康影響の根拠値)",
              "Local temperature rise (adverse-effect basis)");
    // 点 SAR 換算 (定義式による実計算)
    I18n::reg("sar_point_section", "点 SAR 換算 / Point SAR conversion",
              "Point SAR conversion");
    I18n::reg("sar_pt_hint",
              "定義式 SAR = σ|E|²/(2ρ) (|E| は振幅) をその場で評価します。"
              "IEEE Std C95.1-2019 §3 / IEC 62704-1:2017 の定義。",
              "Evaluates the definition SAR = σ|E|²/(2ρ) (|E| = amplitude) "
              "directly. Definition per IEEE Std C95.1-2019 §3 / "
              "IEC 62704-1:2017.");
    I18n::reg("sar_pt_sigma", "導電率 σ", "Conductivity σ");
    I18n::reg("sar_pt_rho", "組織密度 ρ", "Tissue density ρ");
    I18n::reg("sar_pt_efield", "電界 |E| (実効値)", "Electric field |E| (rms)");
    I18n::reg("sar_pt_cp", "比熱 c_p", "Specific heat c_p");
    I18n::reg("sar_pt_time", "曝露時間", "Exposure time");
    I18n::reg("sar_pt_result", "算出値", "Computed");
    I18n::reg("sar_pt_caveat",
              "⚠ 点 SAR は 1 g / 10 g 空間平均 SAR とは別量で、下表の指針値との"
              "適合判定には使えません (空間平均には電界分布全体が必要)。\n"
              "温度上昇は熱伝導・血流灌流を無視した断熱上限 (ΔT = SAR·t/c_p)。",
              "⚠ Point SAR is a different quantity from the 1 g / 10 g "
              "spatial-average SAR and cannot be compared with the limits in "
              "the table below (spatial averaging needs the full field "
              "distribution).\nThe temperature rise is the adiabatic upper "
              "bound ΔT = SAR·t/c_p (conduction and perfusion neglected).");
    I18n::reg("sar_pt_bad", "⚠ 入力が不正です (σ ≥ 0, ρ > 0, |E| ≥ 0)",
              "⚠ Invalid input (σ ≥ 0, ρ > 0, |E| ≥ 0)");
    I18n::reg("sar_bioheat", "Pennes BioHeat 方程式で温度上昇も計算",
              "Also compute the temperature rise with the Pennes BioHeat equation");
    I18n::reg("sar_ly_section", "層構造の組織 / Layered tissue", "Layered tissue");
    I18n::reg("sar_ly_hint",
              "皮膚・脂肪・筋肉の平らな層に、平面波が垂直に当たるときの SAR と温度上昇です。誘電率は "
              "Gabriel の Cole-Cole 式で、曝露源の周波数を使います (10 MHz〜100 GHz)。",
              "SAR and temperature rise when a plane wave hits flat layers of skin, fat and muscle "
              "at normal incidence. The permittivity follows the Gabriel Cole-Cole model at the source "
              "frequency (10 MHz to 100 GHz).");
    I18n::reg("sar_ly_caveat",
              "⚠ 体の丸みやアンテナの近傍界は入っていないので、適合の判定には使えません。密度・比熱・"
              "熱伝導率・血流は代表値で、文献によって 1〜2 割違います。評価に使う値へ直してください。",
              "⚠ Body curvature and antenna near fields are not included, so this cannot be used to "
              "declare conformity. Density, specific heat, conductivity and perfusion are typical "
              "values that differ by 10 to 20 % between sources; replace them with the values you use.");
    I18n::reg("sar_ly_power", "入射電力密度", "Incident power density");
    I18n::reg("sar_ly_from", "曝露源の値を使う", "Use the exposure source");
    I18n::reg("sar_ly_env", "表面の熱伝達率 / 曝露時間", "Surface heat transfer / exposure time");
    I18n::reg("sar_ly_c_tissue", "組織", "Tissue");
    I18n::reg("sar_ly_c_thick", "厚さ mm", "Thickness mm");
    I18n::reg("sar_ly_c_rho", "密度 kg/m³", "Density kg/m³");
    I18n::reg("sar_ly_c_heat", "比熱 J/(kg·K)", "Specific heat J/(kg·K)");
    I18n::reg("sar_ly_c_k", "熱伝導率 W/(m·K)", "Conductivity W/(m·K)");
    I18n::reg("sar_ly_c_w", "血流 mL/min/kg", "Perfusion mL/min/kg");
    I18n::reg("sar_ly_skin", "皮膚", "Skin");
    I18n::reg("sar_ly_fat", "脂肪", "Fat");
    I18n::reg("sar_ly_muscle", "筋肉", "Muscle");
    I18n::reg("sar_ly_rest", "残り", "the rest");
    I18n::reg("sar_ly_bad",
              "⚠ 入力が範囲外です (周波数 10 MHz〜100 GHz、皮膚 0〜20 mm、脂肪 0〜100 mm)",
              "⚠ An input is out of range (10 MHz to 100 GHz, skin 0 to 20 mm, fat 0 to 100 mm)");
    I18n::reg("sar_ly_near",
              "⚠ 評価距離が反応性近傍界の中なので、曝露源の値は使えません",
              "⚠ The evaluation distance is inside the reactive near field, so the source cannot be used");
    I18n::reg("sar_ly_out",
              "反射 %1 %、吸収電力密度 %2 W/m² (皮膚 %3 / 脂肪 %4 / 筋肉 %5 %)。SAR は表面で %6 W/kg、"
              "10 g 平均 %7 W/kg、1 g 平均 %8 W/kg。",
              "%1 % reflected, absorbed power density %2 W/m² (skin %3 / fat %4 / muscle %5 %). SAR is "
              "%6 W/kg at the surface, %7 W/kg over 10 g and %8 W/kg over 1 g.");
    I18n::reg("sar_ly_temp",
              " 温度上昇は最大で、%1 分後 %2 K、定常 %3 K (深さ %4 mm)。",
              " The largest temperature rise is %2 K after %1 min and %3 K in the steady state "
              "(depth %4 mm).");
    I18n::reg("sar_ly_limit", " 指針値 %1 %2 の %3 倍 (%4)。", " That is %3 of the %1 %2 limit (%4).");
    I18n::reg("sar_ly_band",
              "%1 MHz: 吸収 %2 W/m²、10 g 平均 SAR %3 W/kg、指針値の %4 倍",
              "%1 MHz: absorbed %2 W/m², 10 g SAR %3 W/kg, %4 of the limit");
    I18n::reg("sar_ly_band_t", "、定常の温度上昇 %1 K", ", steady rise %1 K");
    I18n::reg("sar_ly_depth", "深さ [mm]", "Depth [mm]");
    I18n::reg("sar_ly_after", "%1 分後", "after %1 min");
    I18n::reg("sar_ly_steady", "定常", "steady");
    I18n::reg("sar_unc_why",
              "不確かさの合成には、格子・収束・位置決めを変えた計算の組と、規格の検証データとの照合が要ります",
              "The uncertainty budget needs a set of runs with varied grid, convergence and positioning, "
              "and the comparison with the reference data of the standard");
    I18n::reg("sar_zone_head", "参考レベルになる距離 (遠方界の式):",
              "Distance where the reference level is reached (far-field formula):");
    I18n::reg("sar_zone_line", "    %1 — 一般環境 %2、職業 %3",
              "    %1: general public %2, occupational %3");
    I18n::reg("sar_zone_near", "%1 (近傍界の中なので目安になりません)",
              "%1 (inside the near field, not usable)");
    I18n::reg("sar_uncertainty", "不確かさ評価 (IEC 62704-1 準拠)",
              "Uncertainty assessment (per IEC 62704-1)");
    I18n::reg("sar_zoning", "曝露ゾーニング (参考レベルになる距離)",
              "Exposure zoning (distance to the reference level)");

    // 出力
    I18n::reg("sar_out_section", "出力 / Output", "Output");
    I18n::reg("sar_btn_dist", "🗺 SAR分布 (断面) へ",
              "🗺 Go to the SAR distribution (slice)");
    I18n::reg("sar_anim_why", "H5アニメは電磁界の時系列だけを読みます。温度の時間変化は、上の節のグラフで見られます",
              "The H5 animation reads only field series. The section above plots the temperature over time");
    I18n::reg("sar_report_why", "適合宣言には、規格の検証データとの照合と不確かさの評価が要ります (どちらも未実装)",
              "A declaration needs the comparison with the reference data of the standard and the uncertainty "
              "budget, and neither is implemented");
    I18n::reg("sar_btn_anim", "🎬 H5アニメで可視化",
              "🎬 Visualize as an H5 animation");
    I18n::reg("sar_btn_report", "📄 適合宣言用レポート (IEC 62704)",
              "📄 Declaration-of-conformity report (IEC 62704)");

    // 安全規制に関わる表のため強い注記を付ける (絶対規則 5)。
    // 算出値は持たない (未計算) ので「サンプル値」ではなく状態を説明する。
    I18n::reg("sar_status_warn",
              "⚠ 適合宣言には使えません。算出値は上の「発熱・SAR・温度上昇の分布」の結果です。"
              "SAM 頭部・数値人体モデルの取り込みと不確かさの評価は未実装です。",
              "⚠ Not for a declaration of conformity. The computed values come from “Heat, SAR and "
              "temperature rise” above. Importing the SAM head or an anatomical model and the "
              "uncertainty budget are not implemented.");
    I18n::reg("sar_from_none", "まだ計算していないので、算出値は空欄です。",
              "Nothing has been calculated yet, so the computed values are empty.");
    I18n::reg("sar_from_feed", "%1 MHz、給電の正味の入力電力 %2 W での値。指針値もこの周波数で引いています。",
              "Values at %1 MHz for a net input power of %2 W. The limits are for this frequency, too.");
    I18n::reg("sar_from_wave", "%1 MHz、平面波の入射電力密度 %2 W/m² での値。指針値もこの周波数で引いています。",
              "Values at %1 MHz for a plane wave of %2 W/m². The limits are for this frequency, too.");
    I18n::reg("sar_v_ok", "指針値以下", "Within the limit");
    I18n::reg("sar_v_over", "超過", "Over the limit");
    I18n::reg("sar_limits_note",
              "▸ 「指針値」欄は規格の基本制限そのもの (周波数と曝露区分から選択)。"
              "SAR は計算した電力を出し続けたときの値です。間欠的に送信する機器では、"
              "平均化時間 (6 分・30 分) の平均の電力を入れてください。温度上昇は定常の最大です。",
              "▸ The “Guideline” column holds the basic restrictions of the "
              "standards themselves (selected by frequency and exposure "
              "category). The SAR is for the given power applied continuously; for a device that "
              "transmits in bursts, enter the power averaged over the averaging time (6 or 30 min). "
              "The temperature rise is the steady maximum.");
    I18n::reg("sar_col_avg", "平均化", "Averaging");
    I18n::reg("sar_uw_dev", "機器の選択 (既定値の目安としてのみ使います)",
              "the device selection (used only as a hint for the defaults)");
    I18n::reg("sar_uw_dev_ok",
              "送信電力・アンテナ利得・距離・周波数・曝露区分 "
              "(下の「曝露源からの入射量」と指針値の引き当てに使われます)",
              "the transmit power, antenna gain, distance, frequency and "
              "exposure category (used for the incident quantities below and "
              "for looking up the limits)");
    I18n::reg("sar_src_gain", "アンテナ利得", "Antenna gain");
    I18n::reg("sar_src_dist", "評価距離", "Evaluation distance");
    I18n::reg("sar_exp_title", "曝露源からの入射量 (遠方界)",
              "Incident quantities from the source (far field)");
    I18n::reg("sar_exp_hint",
              "S = P·G/(4πd²)、E_rms = √(S·Z0)。ICNIRP 2020 / IEEE C95.1 の"
              "参考レベルは S と E で与えられるので、この値をそのまま比べられます。"
              "SAR そのものは場の分布が要るので、ここからは求まりません。",
              "S = P*G/(4*pi*d^2) and E_rms = sqrt(S*Z0). The reference levels "
              "of ICNIRP 2020 and IEEE C95.1 are given in S and E, so these "
              "values can be compared directly. SAR itself needs the field "
              "distribution and cannot be obtained here.");
    I18n::reg("sar_exp_bad", "入力が不正です (電力・利得・距離・周波数)",
              "Invalid input (power, gain, distance or frequency)");
    I18n::reg("sar_exp_near",
              "▸ 距離 %1 m は反応性近傍界の境界 λ/(2π) = %2 m より内側です。"
              "遠方界の式は使えません — この配置では SAR を場の分布から直接"
              "求める必要があります (携帯電話やウェアラブルの密着配置がこれに"
              "当たります)。FDTD で解いて「発熱・SAR・温度上昇の分布」で計算してください。",
              "▸ The distance of %1 m is inside the reactive near-field "
              "boundary lambda/(2*pi) = %2 m. The far-field formula does not "
              "apply - this arrangement needs SAR from the field distribution "
              "itself (a handset or wearable held against the body is such a "
              "case). Run FDTD and use \"Heat, SAR and temperature rise\".");
    I18n::reg("sar_exp_ok",
              "S = %1 W/m²    E_rms = %2 V/m    (P_t = %3 W, %4 dBm)",
              "S = %1 W/m^2    E_rms = %2 V/m    (P_t = %3 W, %4 dBm)");
    I18n::reg("sar_exp_limit",
              "    %3: 参考レベル %1 W/m² に対して %2",
              "    %3: against the %1 W/m^2 reference level - %2");
    I18n::reg("sar_exp_within", "適合 (×%1)", "within (x%1)");
    I18n::reg("sar_exp_over",   "超過 (×%1)", "over (x%1)");
    I18n::reg("sar_exp_nolimit",
              "    この周波数を範囲に含む入射電力密度の参考レベルは、"
              "収録した 3 規格のいずれにもありません",
              "    none of the three standards included here defines an "
              "incident-power-density reference level covering this frequency");
    return true;
}();

// ── 小物ヘルパー (mock の badge / muted / q-table / Seg 相当) ───────────────
const char kMuted[] = "#888888";    // badge (色指定なし)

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

QHBoxLayout *unitRow(QWidget *w, const QString &unit, QWidget *parent)
{
    auto *h = new QHBoxLayout();
    h->addWidget(w);
    h->addWidget(new QLabel(unit, parent));
    h->addStretch(1);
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

// 判定セル (mock の <span className="badge ok"> / 無色 badge)
QTableWidgetItem *badgeItem(const QString &s, const char *color)
{
    auto *it = new QTableWidgetItem(s);
    it->setForeground(QColor(color));
    QFont f = it->font();
    f.setBold(true);
    it->setFont(f);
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

// 評価指標表の行定義。
// 「指針値」は規格そのもの (src/em/SarMetrics) から周波数・曝露区分に応じて
// 引く実データ。「算出値」は HeatingPanel の結果で、計算するまでは空欄
// (固定のサンプル値を出さない — CLAUDE.md 絶対規則 5・6)。
struct MetricRow {
    const char    *nameKey;
    em::Standard   standard;
    em::Metric     metric;
    const char    *stdKey;
};
const MetricRow kMetrics[5] = {
    { "sar_m_10g",        em::Standard::Icnirp2020,
      em::Metric::LocalSar10g,          "sar_std_icnirp2020" },
    { "sar_m_1g",         em::Standard::Fcc47Cfr,
      em::Metric::LocalSar1g,           "sar_std_fcc47"      },
    { "sar_m_wb",         em::Standard::Icnirp2020,
      em::Metric::WholeBodySar,         "sar_std_icnirp2020" },
    { "sar_m_pd",         em::Standard::Icnirp2020,
      em::Metric::IncidentPowerDensity, "sar_std_icnirp2020" },
    { "sar_m_temp_basis", em::Standard::IeeeC95_1_2019,
      em::Metric::LocalTemperatureRise, "sar_std_ieee2019"   },
};

// 計算結果から指標の値を取る。無ければ false
bool metricValue(const HeatingResult &r, em::Metric m, double *v)
{
    switch (m) {
    case em::Metric::LocalSar10g:  *v = r.sar10g.peak; return r.sar10g.valid;
    case em::Metric::LocalSar1g:   *v = r.sar1g.peak;  return r.sar1g.valid;
    case em::Metric::WholeBodySar: *v = r.wholeBody_Wkg; return r.tissue_kg > 0.0;
    case em::Metric::IncidentPowerDensity: *v = r.job.opts.density_Wm2; return r.job.wave.on;
    case em::Metric::LocalTemperatureRise: *v = r.tissueRise_K; return r.tissue_kg > 0.0 && std::isfinite(*v);
    default: return false;
    }
}

// 平均化の説明 ("10 g / 6 min")
QString averagingText(const em::ExposureLimit &l)
{
    QStringList parts;
    if (l.averagingMass_g > 0.0)
        parts << QString::number(l.averagingMass_g, 'g', 3) + " g";
    if (l.averagingTime_s > 0.0)
        parts << QString::number(l.averagingTime_s / 60.0, 'g', 3) + " min";
    return parts.isEmpty() ? QString::fromUtf8("—") : parts.join(" / ");
}
} // namespace

// ── SarTab ──────────────────────────────────────────────────────────────────
SarTab::SarTab(Project *project, QWidget *parent)
    : QScrollArea(parent), m_p(project)
{
    auto *body = new QWidget(this);
    auto *v = new QVBoxLayout(body);
    v->setContentsMargins(8, 8, 8, 8);
    v->setSpacing(8);

    // ── SAR / 生体電磁 解析 (概要 + 人体モデル + 条件付き行) ────────────────
    auto *sm = new SectionBox(I18n::tr("sar_title"), body);
    sm->vbox()->addWidget(makeHint(I18n::tr("sar_hint"), sm));
    sm->form()->addRow(I18n::tr("sar_model"),
                       segRow(sm, &m_model, { I18n::tr("sar_model_head"),
                                              I18n::tr("sar_model_flat"),
                                              I18n::tr("sar_model_voxel") }, 0));
    // モックの {model === …} 条件行を 1 枚のペインに畳んで出し入れする
    m_voxelPane = buildVoxelPane(sm);
    m_headPane  = buildHeadPane(sm);
    sm->form()->addRow(m_voxelPane);
    sm->form()->addRow(m_headPane);
    v->addWidget(sm);

    // ── 曝露源 / Exposure source ────────────────────────────────────────────
    auto *ss = new SectionBox(I18n::tr("sar_src_section"), body);
    m_device = new QComboBox(ss);
    m_device->addItems({ I18n::tr("sar_dev_phone"), I18n::tr("sar_dev_wpt"),
                         I18n::tr("sar_dev_bs"), I18n::tr("sar_dev_mri"),
                         I18n::tr("sar_dev_wear") });
    ss->form()->addRow(I18n::tr("sar_device"), m_device);

    m_freq      = numEdit("1950", ss);
    m_multiBand = makeCheck(I18n::tr("sar_multiband"), false, ss);
    auto *fr = new QHBoxLayout();
    fr->addWidget(m_freq);
    fr->addWidget(new QLabel("MHz", ss));
    fr->addWidget(m_multiBand);
    fr->addStretch(1);
    ss->form()->addRow(I18n::tr("sar_freq"), fr);

    m_txPower = numEdit("24", ss);
    ss->form()->addRow(I18n::tr("sar_tx_power"),
                       unitRow(m_txPower, I18n::tr("sar_tx_power_unit"), ss));
    // 曝露区分 — 指針値の選択に実際に使う (機器/送信電力はまだ未使用)
    m_category = new QComboBox(ss);
    m_category->addItems({ I18n::tr("sar_cat_gp"), I18n::tr("sar_cat_occ") });
    ss->form()->addRow(I18n::tr("sar_category"), m_category);
    // アンテナ利得と評価距離 (遠方界の入射量を出すのに要る)
    m_srcGain = numEdit("0", ss);
    ss->form()->addRow(I18n::tr("sar_src_gain"),
                       unitRow(m_srcGain, QStringLiteral("dBi"), ss));
    m_srcDist = numEdit("1.0", ss);
    ss->form()->addRow(I18n::tr("sar_src_dist"),
                       unitRow(m_srcDist, QStringLiteral("m"), ss));

    auto *expTitle = new QLabel(I18n::tr("sar_exp_title"), ss);
    expTitle->setStyleSheet("font-weight:600;");
    ss->vbox()->addWidget(expTitle);
    auto *expHint = new QLabel(I18n::tr("sar_exp_hint"), ss);
    expHint->setWordWrap(true);
    expHint->setStyleSheet("font-size:11px; color:palette(mid);");
    ss->vbox()->addWidget(expHint);
    m_srcResult = new QLabel(ss);
    m_srcResult->setWordWrap(true);
    m_srcResult->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_srcResult->setStyleSheet("font-family:monospace;");
    ss->vbox()->addWidget(m_srcResult);

    m_zoning = makeCheck(I18n::tr("sar_zoning"), true, ss);
    ss->vbox()->addLayout(checkRow({ m_zoning }));

    for (QLineEdit *e : { m_txPower, m_srcGain, m_srcDist, m_freq })
        connect(e, &QLineEdit::textChanged, this, &SarTab::updateExposure);
    connect(m_zoning, &QCheckBox::toggled, this, &SarTab::updateExposure);
    connect(m_category, &QComboBox::currentIndexChanged,
            this, &SarTab::updateExposure);
    updateExposure();

    // 機器の選択だけは既定値の目安にしか使っていない (絶対規則 5)
    ss->vbox()->addWidget(tabhelp::unwiredNote(ss, I18n::tr("sar_uw_dev"),
                                               I18n::tr("sar_uw_dev_ok")));
    v->addWidget(ss);

    // ── 点 SAR 換算 (定義式による実計算) ────────────────────────────────────
    v->addWidget(buildPointSarSection(body));
    v->addWidget(buildLayeredSection(body));

    m_heating = new HeatingPanel(m_p, body);
    v->addWidget(m_heating);
    connect(m_heating, &HeatingPanel::resultChanged, this, &SarTab::fillMetricsTable);

    // ── 評価指標 / Metrics ──────────────────────────────────────────────────
    auto *sme = new SectionBox(I18n::tr("sar_metrics_section"), body);
    auto *statusWarn = new QLabel(I18n::tr("sar_status_warn"), sme);
    statusWarn->setWordWrap(true);
    statusWarn->setStyleSheet("font-weight:600; color:#B91C1C;");
    sme->vbox()->addWidget(statusWarn);
    m_metrics = makeTable({ I18n::tr("sar_col_metric"), I18n::tr("sar_col_value"),
                            I18n::tr("sar_col_limit"), I18n::tr("sar_col_avg"),
                            I18n::tr("sar_col_std"),
                            I18n::tr("sar_col_verdict") }, 5, sme, 165);
    m_metrics->setObjectName(QStringLiteral("sarMetrics"));
    sme->vbox()->addWidget(m_metrics);
    m_metricsFrom = makeHint(QString(), sme);
    sme->vbox()->addWidget(m_metricsFrom);
    auto *limitsNote = new QLabel(I18n::tr("sar_limits_note"), sme);
    limitsNote->setWordWrap(true);
    limitsNote->setStyleSheet("font-size:11px; color:palette(mid);");
    sme->vbox()->addWidget(limitsNote);
    fillMetricsTable();
    m_uncertainty = makeCheck(I18n::tr("sar_uncertainty"), false, sme);
    tabhelp::markNotImplemented(m_uncertainty, I18n::tr("sar_unc_why"));
    sme->vbox()->addLayout(checkRow({ m_uncertainty }));
    v->addWidget(sme);

    // ── 出力 / Output ───────────────────────────────────────────────────────
    auto *so = new SectionBox(I18n::tr("sar_out_section"), body);
    auto *ob = new QHBoxLayout();
    auto *distBtn   = new QPushButton(I18n::tr("sar_btn_dist"), so);
    auto *animBtn   = new QPushButton(I18n::tr("sar_btn_anim"), so);
    auto *reportBtn = new QPushButton(I18n::tr("sar_btn_report"), so);
    connect(distBtn, &QPushButton::clicked, this, [this] { ensureWidgetVisible(m_heating, 0, m_heating->height()); });
    tabhelp::markNotImplemented(animBtn, I18n::tr("sar_anim_why"));
    tabhelp::markNotImplemented(reportBtn, I18n::tr("sar_report_why"));
    ob->addWidget(distBtn);
    ob->addWidget(animBtn);
    ob->addWidget(reportBtn);
    ob->addStretch(1);
    so->vbox()->addLayout(ob);
    v->addWidget(so);

    v->addStretch(1);
    setWidget(body);
    setWidgetResizable(true);
    setFrameShape(QFrame::NoFrame);

    connect(m_model, &QButtonGroup::idClicked, this, [this](int id) {
        // ローカル state のみ (Project に対応フィールド無し → 永続化しない)
        if (m_updating) return;
        m_modelIdx = id;
        onModelChanged();
    });
    // 周波数・曝露区分は指針値の選択に効く → 変更のたびに表を作り直す
    connect(m_freq, &QLineEdit::textChanged, this,
            [this](const QString &) { fillMetricsTable(); });
    connect(m_category, &QComboBox::currentIndexChanged, this,
            [this](int) { fillMetricsTable(); });
    connect(project, &Project::loaded, this, &SarTab::refresh);
    refresh();
}

// ── 点 SAR 換算 (SAR = σ|E|²/(2ρ)) ─────────────────────────────────────────
QWidget *SarTab::buildPointSarSection(QWidget *parent)
{
    auto *s = new SectionBox(I18n::tr("sar_point_section"), parent);
    s->vbox()->addWidget(makeHint(I18n::tr("sar_pt_hint"), s));

    // 既定値は 1950 MHz の筋肉 (IT'IS Tissue Properties Database V4.1)
    m_ptSigma = numEdit("1.45", s);
    s->form()->addRow(I18n::tr("sar_pt_sigma"), unitRow(m_ptSigma, "S/m", s));
    m_ptRho = numEdit("1090", s);
    s->form()->addRow(I18n::tr("sar_pt_rho"),
                      unitRow(m_ptRho, QString::fromUtf8("kg/m³"), s));
    m_ptField = numEdit("61.4", s);
    s->form()->addRow(I18n::tr("sar_pt_efield"),
                      unitRow(m_ptField, "V/m (rms)", s));
    m_ptCp = numEdit("3421", s);
    s->form()->addRow(I18n::tr("sar_pt_cp"),
                      unitRow(m_ptCp, QString::fromUtf8("J/(kg·K)"), s));
    m_ptTime = numEdit("360", s);
    s->form()->addRow(I18n::tr("sar_pt_time"), unitRow(m_ptTime, "s", s));

    m_ptResult = makeMono(QString::fromUtf8("—"), s);
    m_ptResult->setTextInteractionFlags(Qt::TextSelectableByMouse);
    s->form()->addRow(I18n::tr("sar_pt_result"), m_ptResult);

    auto *caveat = makeHint(I18n::tr("sar_pt_caveat"), s);
    caveat->setStyleSheet("color:#B45309;");
    s->vbox()->addWidget(caveat);

    for (QLineEdit *e : { m_ptSigma, m_ptRho, m_ptField, m_ptCp, m_ptTime })
        connect(e, &QLineEdit::textChanged, this, &SarTab::updatePointSar);
    updatePointSar();
    return s;
}

// 送信電力・利得・距離 → 遠方界の入射電力密度と E_rms。
// 近傍界 (d < λ/2π) では遠方界の式が成り立たないので、値を出さずに理由を出す。
void SarTab::updateExposure()
{
    if (!m_srcResult) return;
    updateLayered();
    bool okP = false, okG = false, okD = false, okF = false;
    const double dbm  = m_txPower->text().trimmed().toDouble(&okP);
    const double gain = m_srcGain->text().trimmed().toDouble(&okG);
    const double dist = m_srcDist->text().trimmed().toDouble(&okD);
    const double fMHz = m_freq->text().trimmed().toDouble(&okF);
    if (!okP || !okG || !okD || !okF || !(dist > 0.0) || !(fMHz > 0.0)) {
        m_srcResult->setText(I18n::tr("sar_exp_bad"));
        return;
    }
    const double f = fMHz * 1e6;
    const double near = em::reactiveNearFieldBoundary(f);
    // 参考レベルになる距離: S = P·G/(4πd²) を d について解く
    QString zones;
    if (m_zoning->isChecked()) {
        const double eirp = em::farFieldPowerDensity(em::dbmToWatts(dbm), gain, 1.0);
        for (const auto std : { em::Standard::Icnirp2020, em::Standard::IeeeC95_1_2019,
                                em::Standard::Fcc47Cfr }) {
            QString d[2], ref;
            for (int c = 0; c < 2; ++c) {
                const em::ExposureLimit lim = em::exposureLimit(
                    std, c ? em::Category::Occupational : em::Category::GeneralPublic,
                    em::Metric::IncidentPowerDensity, f);
                if (!lim.defined || !lim.applicable || !(lim.value > 0.0)) break;
                const double r = std::sqrt(eirp / lim.value);
                const QString text = QString::number(r, 'g', 3) + QStringLiteral(" m");
                d[c] = r < near ? I18n::tr("sar_zone_near").arg(text) : text;
                ref = QString::fromUtf8(lim.reference);
            }
            if (!d[1].isEmpty())
                zones += QLatin1Char('\n') + I18n::tr("sar_zone_line").arg(ref, d[0], d[1]);
        }
        if (!zones.isEmpty()) zones.prepend(QLatin1Char('\n') + I18n::tr("sar_zone_head"));
    }
    if (dist < near) {
        m_srcResult->setText(I18n::tr("sar_exp_near")
                                 .arg(dist, 0, 'g', 3)
                                 .arg(near, 0, 'g', 3) + zones);
        return;
    }
    const double pw = em::dbmToWatts(dbm);
    const double s  = em::farFieldPowerDensity(pw, gain, dist);
    const double e  = em::rmsFieldFromPowerDensity(s);
    QString text = I18n::tr("sar_exp_ok")
                       .arg(QString::number(s, 'g', 4))
                       .arg(QString::number(e, 'g', 4))
                       .arg(QString::number(pw, 'g', 4))
                       .arg(QString::number(dbm, 'g', 4));
    // 参考レベル (入射電力密度) と比べる。**規格ごとに適用周波数が違う**ので
    // (ICNIRP 2020 は 2 GHz 以上、FCC は 1.5 GHz 以上)、収録した 3 規格すべてを
    // 引いて該当したものを並べる。1 つだけ引いて「参考レベルが無い」と出すと、
    // 他の規格には有ることを隠してしまう。
    const auto cat = (m_category->currentIndex() == 1)
                         ? em::Category::Occupational
                         : em::Category::GeneralPublic;
    bool anyLimit = false;
    for (const auto std : { em::Standard::Icnirp2020,
                            em::Standard::IeeeC95_1_2019,
                            em::Standard::Fcc47Cfr }) {
        const em::ExposureLimit lim = em::exposureLimit(
            std, cat, em::Metric::IncidentPowerDensity, f);
        if (!lim.defined || !lim.applicable || !(lim.value > 0.0)) continue;
        anyLimit = true;
        const double ratio = s / lim.value;
        text += QLatin1Char('\n') + I18n::tr("sar_exp_limit")
                    .arg(QString::number(lim.value, 'g', 4))
                    .arg(ratio <= 1.0 ? I18n::tr("sar_exp_within")
                                            .arg(QString::number(ratio, 'g', 3))
                                      : I18n::tr("sar_exp_over")
                                            .arg(QString::number(ratio, 'g', 3)))
                    .arg(QString::fromUtf8(lim.reference));
    }
    if (!anyLimit) text += QLatin1Char('\n') + I18n::tr("sar_exp_nolimit");
    m_srcResult->setText(text + zones);
}

// ── 層構造の組織 ────────────────────────────────────────────────────────────
QWidget *SarTab::buildLayeredSection(QWidget *parent)
{
    auto *s = new SectionBox(I18n::tr("sar_ly_section"), parent);
    s->vbox()->addWidget(makeHint(I18n::tr("sar_ly_hint"), s));
    m_lyPower = numEdit("10", s);
    m_lyPower->setObjectName("sar_ly_power");
    m_lyFromSource = makeCheck(I18n::tr("sar_ly_from"), false, s);
    m_lyFromSource->setObjectName("sar_ly_from");
    auto *pr = unitRow(m_lyPower, QStringLiteral("W/m²"), s);
    pr->insertWidget(pr->count() - 1, m_lyFromSource);
    s->form()->addRow(I18n::tr("sar_ly_power"), pr);
    m_lySurface = numEdit("10", s);
    m_lyTime = numEdit("30", s);
    auto *er = new QHBoxLayout();
    er->addWidget(m_lySurface);
    er->addWidget(new QLabel(QStringLiteral("W/(m²·K)"), s));
    er->addWidget(m_lyTime);
    er->addWidget(new QLabel(QStringLiteral("min"), s));
    er->addStretch(1);
    s->form()->addRow(I18n::tr("sar_ly_env"), er);

    m_lyTable = makeTable({ I18n::tr("sar_ly_c_tissue"), I18n::tr("sar_ly_c_thick"),
                            I18n::tr("sar_ly_c_rho"), I18n::tr("sar_ly_c_heat"),
                            I18n::tr("sar_ly_c_k"), I18n::tr("sar_ly_c_w") }, 3, s, 104);
    m_lyTable->setMaximumHeight(110);
    m_lyTable->setEditTriggers(QAbstractItemView::AllEditTriggers);
    m_lyTable->setObjectName("sar_ly_table");
    const char *names[3] = { "sar_ly_skin", "sar_ly_fat", "sar_ly_muscle" };
    const em::LayeredExposure def;
    for (int r = 0; r < 3; ++r) {
        const em::TissueThermal &t = def.thermal[r];
        const auto fixed = [](QTableWidgetItem *it) {
            it->setFlags(it->flags() & ~Qt::ItemIsEditable);
            return it;
        };
        m_lyTable->setItem(r, 0, fixed(new QTableWidgetItem(I18n::tr(names[r]))));
        m_lyTable->setItem(r, 1, r == 2 ? fixed(new QTableWidgetItem(I18n::tr("sar_ly_rest")))
                                        : new QTableWidgetItem(QString::number((r ? def.fat_m : def.skin_m) * 1e3)));
        const double v[4] = { t.rho, t.heat, t.conductivity, t.perfusion };
        for (int c = 0; c < 4; ++c) m_lyTable->setItem(r, 2 + c, new QTableWidgetItem(QString::number(v[c])));
    }
    s->vbox()->addWidget(m_lyTable);
    m_bioHeat = makeCheck(I18n::tr("sar_bioheat"), true, s);
    s->vbox()->addLayout(checkRow({ m_bioHeat }));
    m_lyOut = makeHint(QString(), s);
    m_lyOut->setObjectName("sar_ly_out");
    m_lyOut->setTextInteractionFlags(Qt::TextSelectableByMouse);
    s->vbox()->addWidget(m_lyOut);
    auto *plots = new QHBoxLayout();
    m_lySarPlot = new MiniPlot(s);
    m_lyTempPlot = new MiniPlot(s);
    m_lySarPlot->setLabels(I18n::tr("sar_ly_depth"), QStringLiteral("SAR [W/kg]"));
    m_lyTempPlot->setLabels(I18n::tr("sar_ly_depth"), QStringLiteral("ΔT [K]"));
    for (MiniPlot *p : { m_lySarPlot, m_lyTempPlot }) {
        p->setMinimumSize(240, 170);
        plots->addWidget(p, 1);
    }
    s->vbox()->addLayout(plots);
    auto *caveat = makeHint(I18n::tr("sar_ly_caveat"), s);
    caveat->setStyleSheet("color:#B45309;");
    s->vbox()->addWidget(caveat);
    for (QLineEdit *e : { m_lyPower, m_lySurface, m_lyTime })
        connect(e, &QLineEdit::textChanged, this, &SarTab::updateLayered);
    for (QCheckBox *c : { m_lyFromSource, m_bioHeat, m_multiBand })
        connect(c, &QCheckBox::toggled, this, &SarTab::updateLayered);
    connect(m_lyTable, &QTableWidget::cellChanged, this, &SarTab::updateLayered);
    updateLayered();
    return s;
}

void SarTab::updateLayered()
{
    if (!m_lyTempPlot) return;                       // 組み立て中
    const auto val = [](const QString &text) {
        bool ok = false;
        const double v = text.trimmed().toDouble(&ok);
        return ok ? v : -1.0;                        // 数でなければ範囲外にする
    };
    em::LayeredExposure s;
    s.freq_Hz = val(m_freq->text()) * 1e6;
    const bool linked = m_lyFromSource->isChecked(), thermal = m_bioHeat->isChecked();
    m_lyPower->setEnabled(!linked);
    m_lyTempPlot->setVisible(thermal);
    s.power_Wm2 = val(m_lyPower->text());
    m_lySarPlot->setSeries({});
    m_lyTempPlot->setSeries({});
    if (linked) {
        const double dist = val(m_srcDist->text());
        if (s.freq_Hz > 0.0 && dist > 0.0 && dist < em::reactiveNearFieldBoundary(s.freq_Hz)) {
            m_lyOut->setText(I18n::tr("sar_ly_near"));
            return;
        }
        bool okP = false, okG = false;
        const double dbm = m_txPower->text().trimmed().toDouble(&okP);
        const double gain = m_srcGain->text().trimmed().toDouble(&okG);
        s.power_Wm2 = okP && okG && dist > 0.0
            ? em::farFieldPowerDensity(em::dbmToWatts(dbm), gain, dist) : -1.0;
    }
    s.surface_Wm2K = val(m_lySurface->text());
    const double minutes = val(m_lyTime->text());
    s.time_s = minutes * 60.0;
    s.skin_m = val(m_lyTable->item(0, 1)->text()) * 1e-3;
    s.fat_m = val(m_lyTable->item(1, 1)->text()) * 1e-3;
    for (int r = 0; r < 3; ++r) {
        s.thermal[r].rho = val(m_lyTable->item(r, 2)->text());
        s.thermal[r].heat = val(m_lyTable->item(r, 3)->text());
        s.thermal[r].conductivity = val(m_lyTable->item(r, 4)->text());
        s.thermal[r].perfusion = val(m_lyTable->item(r, 5)->text());
    }
    const em::LayeredResult r = em::solveLayeredTissue(s, thermal);
    if (!r.valid) {
        m_lyOut->setText(I18n::tr("sar_ly_bad"));
        return;
    }
    const auto num = [](double v) { return QString::number(v, 'g', 3); };
    const auto share = [&](int i) { return QString::number(100.0 * r.layer_Wm2[i] / r.absorbed_Wm2, 'f', 0); };
    QString text = I18n::tr("sar_ly_out").arg(QString::number(100.0 * r.reflection, 'f', 0),
                                              num(r.absorbed_Wm2), share(0), share(1), share(2),
                                              num(r.sar.front()), num(r.sar10g), num(r.sar1g));
    // 6 GHz までは 10 g 平均、それより上は吸収電力密度が指針の量
    const em::Category cat = m_category->currentIndex() == 1 ? em::Category::Occupational
                                                             : em::Category::GeneralPublic;
    const auto ratio = [&](const em::LayeredResult &res, double f, em::ExposureLimit *lim) {
        for (const auto &m : { std::make_pair(em::Metric::LocalSar10g, res.sar10g),
                               std::make_pair(em::Metric::AbsorbedPowerDensity, res.absorbed_Wm2) }) {
            *lim = em::exposureLimit(em::Standard::Icnirp2020, cat, m.first, f);
            if (lim->defined && lim->applicable) return m.second / lim->value;
        }
        return -1.0;
    };
    em::ExposureLimit lim;
    const double used = ratio(r, s.freq_Hz, &lim);
    if (used >= 0.0)
        text += I18n::tr("sar_ly_limit").arg(num(lim.value), QString::fromUtf8(lim.unit), num(used),
                                             QString::fromUtf8(lim.reference));
    if (thermal)
        text += I18n::tr("sar_ly_temp").arg(num(minutes), num(r.maxRiseTime), num(r.maxRiseSteady),
                                            num(r.depthSteady_m * 1e3));
    if (m_multiBand->isChecked()) {
        for (double f : { 700e6, 1.9e9, 2.4e9, 3.5e9, 28e9 }) {
            em::LayeredExposure band = s;            // 入射電力密度は同じ
            band.freq_Hz = f;
            const em::LayeredResult b = em::solveLayeredTissue(band, thermal);
            text += QLatin1Char('\n')
                  + I18n::tr("sar_ly_band").arg(QString::number(f * 1e-6), num(b.absorbed_Wm2), num(b.sar10g),
                                                num(ratio(b, f, &lim)));
            if (thermal) text += I18n::tr("sar_ly_band_t").arg(num(b.maxRiseSteady));
        }
    }
    m_lyOut->setText(text);

    const double shown = s.skin_m + s.fat_m + 0.04;
    MiniSeries sar, now, steady;
    for (std::size_t i = 0; i < r.z.size() && r.z[i] <= shown; ++i) {
        sar.pts.append({ r.z[i] * 1e3, r.sar[i] });
        if (!thermal) continue;
        now.pts.append({ r.z[i] * 1e3, r.riseTime[i] });
        steady.pts.append({ r.z[i] * 1e3, r.riseSteady[i] });
    }
    m_lySarPlot->setSeries({ sar });
    if (!thermal) return;
    now.label = I18n::tr("sar_ly_after").arg(num(minutes));
    steady.label = I18n::tr("sar_ly_steady");
    steady.color = QColor("#B45309");
    steady.dashed = true;
    m_lyTempPlot->setSeries({ now, steady });
}

void SarTab::updatePointSar()
{
    bool ok[5] = { false, false, false, false, false };
    const double sigma = m_ptSigma->text().trimmed().toDouble(&ok[0]);
    const double rho   = m_ptRho->text().trimmed().toDouble(&ok[1]);
    const double erms  = m_ptField->text().trimmed().toDouble(&ok[2]);
    const double cp    = m_ptCp->text().trimmed().toDouble(&ok[3]);
    const double t     = m_ptTime->text().trimmed().toDouble(&ok[4]);
    for (bool b : ok) if (!b) {
        m_ptResult->setText(I18n::tr("sar_pt_bad"));
        return;
    }
    if (sigma < 0.0 || rho <= 0.0 || erms < 0.0) {
        m_ptResult->setText(I18n::tr("sar_pt_bad"));
        return;
    }
    const double sar = em::sarFromRmsField(sigma, erms, rho);
    const double pd  = em::planeWavePowerDensityFromRms(erms);
    const double dT  = em::adiabaticTemperatureRise(sar, t, cp);
    m_ptResult->setText(
        QString::fromUtf8("SAR = %1 W/kg    S = %2 W/m²    ΔT ≤ %3 K")
            .arg(QString::number(sar, 'g', 4))
            .arg(QString::number(pd, 'g', 4))
            .arg(QString::number(dT, 'g', 3)));
}

void SarTab::refresh()
{
    m_updating = true;
    if (auto *b = m_model->button(m_modelIdx)) b->setChecked(true);
    m_updating = false;
    onModelChanged();
}

void SarTab::onModelChanged()
{
    // mock: {model === "voxel" && …} / {model === "head" && …}
    // 平板ファントム (1) はどちらの追加行も出さない
    m_headPane->setVisible(m_modelIdx == 0);
    m_voxelPane->setVisible(m_modelIdx == 2);
}

// ── 数値人体モデル (voxel) の追加行 ─────────────────────────────────────────
QWidget *SarTab::buildVoxelPane(QWidget *parent)
{
    auto *pane = new QWidget(parent);
    auto *fl = new QFormLayout(pane);
    fl->setContentsMargins(0, 0, 0, 0);
    fl->setHorizontalSpacing(8);
    fl->setVerticalSpacing(4);

    m_voxelModel = new QComboBox(pane);
    m_voxelModel->addItems({ I18n::tr("sar_vx_taro"), I18n::tr("sar_vx_hanako"),
                             I18n::tr("sar_vx_duke"), I18n::tr("sar_vx_child"),
                             I18n::tr("sar_vx_icrp") });
    fl->addRow(I18n::tr("sar_voxel_model"), m_voxelModel);

    m_tissueCount = makeMono(I18n::tr("sar_tissues_val"), pane);
    m_gabriel     = makeCheck(I18n::tr("sar_gabriel"), true, pane);
    auto *th = new QHBoxLayout();
    th->addWidget(m_tissueCount);
    th->addWidget(m_gabriel);
    th->addStretch(1);
    fl->addRow(I18n::tr("sar_tissues"), th);
    return pane;
}

// ── SAM頭部ファントムの追加行 ──────────────────────────────────────────────
QWidget *SarTab::buildHeadPane(QWidget *parent)
{
    auto *pane = new QWidget(parent);
    auto *fl = new QFormLayout(pane);
    fl->setContentsMargins(0, 0, 0, 0);
    fl->setHorizontalSpacing(8);
    fl->setVerticalSpacing(4);

    fl->addRow(I18n::tr("sar_liquid"),
               segRow(pane, &m_liquid, { I18n::tr("sar_liq_head"),
                                         I18n::tr("sar_liq_body") }, 0));
    m_gap = numEdit("5", pane);
    fl->addRow(I18n::tr("sar_gap"),
               unitRow(m_gap, I18n::tr("sar_gap_unit"), pane));
    return pane;
}

// 指針値は規格 (src/em/SarMetrics) から周波数・曝露区分に応じて引く。
// 算出値は無いので空欄 + 「未評価」/「対象外」とする (絶対規則 5)。
void SarTab::fillMetricsTable()
{
    bool okF = false;
    const double fMHz = m_freq->text().trimmed().toDouble(&okF);
    const HeatingResult *res = m_heating->result();
    const double f_Hz = res ? res->job.freq_Hz : (okF && fMHz > 0.0) ? fMHz * 1.0e6 : -1.0;
    m_metricsFrom->setText(!res ? I18n::tr("sar_from_none")
        : I18n::tr(res->job.wave.on ? "sar_from_wave" : "sar_from_feed")
              .arg(QString::number(f_Hz / 1.0e6, 'g', 6),
                   QString::number(res->job.wave.on ? res->job.opts.density_Wm2 : res->job.feed_W, 'g', 4)));
    const em::Category cat = (m_category->currentIndex() == 1)
                                 ? em::Category::Occupational
                                 : em::Category::GeneralPublic;
    const QString catText = I18n::tr(m_category->currentIndex() == 1
                                         ? "sar_cat_occ" : "sar_cat_gp");
    const QString dash = QString::fromUtf8("—");

    for (int r = 0; r < 5; ++r) {
        const MetricRow &row = kMetrics[r];
        const em::ExposureLimit lim =
            em::exposureLimit(row.standard, cat, row.metric,
                              f_Hz > 0.0 ? f_Hz : 0.0);

        m_metrics->setItem(r, 0, textItem(I18n::tr(row.nameKey)));
        double value = 0.0;
        const bool has = res && metricValue(*res, row.metric, &value);
        m_metrics->setItem(r, 1, numItem(has ? QString::number(value, 'g', 4)
            + (lim.defined ? " " + QString::fromUtf8(lim.unit) : QString()) : dash));
        // 指針値 (規格値)
        const QString limitText =
            lim.defined ? QString::number(lim.value, 'g', 3) + " "
                              + QString::fromUtf8(lim.unit)
                        : dash;
        m_metrics->setItem(r, 2, numItem(limitText));
        m_metrics->setItem(r, 3, textItem(lim.defined ? averagingText(lim)
                                                      : dash));
        m_metrics->setItem(r, 4,
                           textItem(I18n::tr(row.stdKey) + " / " + catText));
        // 判定: 未計算なら「未評価」。周波数が適用範囲外なら「対象外」
        const em::Verdict v = em::evaluate(lim, value, has);
        m_metrics->setItem(r, 5,
            v == em::Verdict::Compliant ? badgeItem(I18n::tr("sar_v_ok"), "#15803D")
            : v == em::Verdict::NonCompliant ? badgeItem(I18n::tr("sar_v_over"), "#B91C1C")
            : badgeItem(I18n::tr(v == em::Verdict::NotApplicable ? "sar_na" : "sar_uneval"), kMuted));

        // 出典条項と適用周波数範囲をツールチップに (表示欄は狭いため)
        if (lim.defined) {
            const QString tip =
                QString::fromUtf8("%1\n%2 – %3 MHz")
                    .arg(QString::fromUtf8(lim.reference))
                    .arg(QString::number(lim.fmin_Hz / 1.0e6, 'g', 4))
                    .arg(QString::number(lim.fmax_Hz / 1.0e6, 'g', 4));
            for (int c = 0; c < 6; ++c)
                if (auto *it = m_metrics->item(r, c)) it->setToolTip(tip);
        }
    }
}
