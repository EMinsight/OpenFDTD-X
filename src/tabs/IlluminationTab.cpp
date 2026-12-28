// IlluminationTab.cpp
#include "IlluminationTab.h"
#include "TabHelpers.h"
#include "../core/Project.h"
#include "../io/PhotometricIO.h"
#include "../core/IlluminationScene.h"
#include "../io/BsdfCsv.h"
#include "../io/RayFileIO.h"
#include "../optics/IlluminationTrace.h"
#include "../optics/SourceSpectrum.h"
#include "../widgets/FieldHeatmap.h"
#include "../widgets/PolarPlot.h"
#include "../widgets/SectionBox.h"
#include "../I18n.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QMessageBox>
#include <QStackedWidget>
#include <QStringList>
#include <QTableWidget>
#include <QDate>
#include <QVBoxLayout>
#include <QVector>
#include <algorithm>
#include <cmath>
#include <cstring>

using namespace ofd;

// ── タブ専用語彙 (file-local 登録, 接頭辞 ilm_) ──────────────────────────────
namespace {
const bool s_i18n = [] {
    using ofd::I18n;
    // 上段
    I18n::reg("ilm_title", "照明光学・測色 / Illumination & colorimetry",
              "Illumination & colorimetry");
    I18n::reg("ilm_hint",
              "非結像光学系の配光設計と測色評価。LightTools / Photopia 相当。"
              "FDTDは光取り出し (OLED/LEDチップ近傍)、レイトレースは配光を担当。",
              "Intensity-distribution design and colorimetric evaluation of "
              "non-imaging optics, in the class of LightTools / Photopia. FDTD covers "
              "outcoupling (near the OLED / LED chip); ray tracing covers the far-field "
              "distribution.");
    I18n::reg("ilm_app", "用途", "Application");
    I18n::reg("ilm_app_led",       "LED照明", "LED lighting");
    I18n::reg("ilm_app_auto",      "車載ランプ", "Automotive lamp");
    I18n::reg("ilm_app_backlight", "バックライト", "Backlight");
    I18n::reg("ilm_app_solar",     "太陽光集光", "Solar concentrator");

    // 光源
    I18n::reg("ilm_src_sec", "光源 / Light source", "Light source");
    I18n::reg("ilm_model", "モデル", "Model");
    I18n::reg("ilm_mdl_lambert", "ランバート面", "Lambertian surface");
    I18n::reg("ilm_mdl_ray",     "レイデータ (実測)", "Ray data (measured)");
    I18n::reg("ilm_mdl_chip",    "LEDチップ (FDTD連携)", "LED chip (FDTD coupled)");
    I18n::reg("ilm_raydata", "レイデータ", "Ray data");
    I18n::reg("ilm_browse", "📁 参照…", "📁 Browse…");
    I18n::reg("ilm_ray_filter",
              "レイデータ (*.dat *.sdf *.txt *.DAT *.SDF *.TXT);;すべてのファイル (*)",
              "Ray data (*.dat *.sdf *.txt *.DAT *.SDF *.TXT);;All files (*)");
    I18n::reg("ilm_formats",
              "▸ Zemax の光源ファイル (バイナリの .DAT / .SDF とテキスト) を読みます。"
              "IES TM-25、ASAP、LightTools の形式は読めません。光軸は +z、原点は下の"
              "光学系の焦点・中心に置かれます。",
              "▸ Reads Zemax source files (binary .DAT / .SDF and text). IES TM-25, ASAP and "
              "LightTools files are not supported. The optical axis is +z and the origin is "
              "placed at the focus / center of the optics below.");
    I18n::reg("ilm_ray_info",
              "%1 本。出発点は中心から半径 %2 mm 以内、z = %3〜%4 mm。",
              "%1 rays. Starting points: within %2 mm of the axis, z = %3 to %4 mm.");
    I18n::reg("ilm_ray_flux", "ファイルの光束 %1 lm (計算には下の「光束」を使います)。",
              "Flux in the file: %1 lm (the calculation uses the flux below).");
    I18n::reg("ilm_ray_thin", "追跡には %1 本に間引いて使います。",
              "Thinned to %1 rays for tracing.");
    I18n::reg("ilm_ray_color",
              "波長つき: CCT %1 K (Duv %2)。下の表の CCT などは「スペクトル」の欄の値です。",
              "With wavelengths: CCT %1 K (Duv %2). The CCT and related rows in the table "
              "come from the spectrum below.");
    I18n::reg("ilm_ray_err", "読めません: %1", "Cannot read: %1");
    I18n::reg("ilm_spectrum", "スペクトル", "Spectrum");
    I18n::reg("ilm_sp_white", "白色LED (青LED + 蛍光体)",
              "White LED (blue LED + phosphor)");
    I18n::reg("ilm_sp_rgb",   "RGB 3チップ", "RGB 3-chip");
    I18n::reg("ilm_sp_full",  "フルスペクトル (黒体放射)",
              "Full spectrum (blackbody)");
    I18n::reg("ilm_sp_mono",  "単色 (波長指定)", "Monochromatic (specified wavelength)");
    I18n::reg("ilm_flux", "光束", "Luminous flux");
    I18n::reg("ilm_flux_unit", "lm · ", "lm · ");
    I18n::reg("ilm_rays", "レイ数", "Rays");
    I18n::reg("ilm_sp_params", "スペクトル パラメータ", "Spectrum parameters");
    I18n::reg("ilm_sp_hint",
              "▸ 分光分布はここで指定したモデル (ガウシアンローブ / プランク黒体) "
              "から作られ、測色量はその分布から計算される。",
              "▸ The spectral power distribution is built from the model specified "
              "here (Gaussian lobes / Planckian radiator); the colorimetric "
              "quantities below are computed from that distribution.");
    I18n::reg("ilm_blue",  "青LED ピーク / 半値全幅", "Blue LED peak / FWHM");
    I18n::reg("ilm_phos",  "蛍光体 ピーク / 半値全幅 / ピーク強度比",
              "Phosphor peak / FWHM / peak-intensity ratio");
    I18n::reg("ilm_red",   "R ピーク / 半値全幅 / 強度比",
              "R peak / FWHM / intensity ratio");
    I18n::reg("ilm_green", "G ピーク / 半値全幅 / 強度比",
              "G peak / FWHM / intensity ratio");
    I18n::reg("ilm_blue3", "B ピーク / 半値全幅 / 強度比",
              "B peak / FWHM / intensity ratio");
    I18n::reg("ilm_bbtemp", "黒体温度", "Blackbody temperature");
    I18n::reg("ilm_mono",  "波長 / 線幅 (半値全幅)", "Wavelength / linewidth (FWHM)");
    I18n::reg("ilm_nm", "nm", "nm");
    I18n::reg("ilm_slash", "/", "/");
    I18n::reg("ilm_kelvin", "K", "K");
    I18n::reg("ilm_target_sec", "設計目標", "Design targets");
    I18n::reg("ilm_tg_cct", "CCT", "CCT");
    I18n::reg("ilm_tg_pm", "K ±", "K ±");
    I18n::reg("ilm_tg_duv", "K · |Duv| ≤", "K · |Duv| ≤");

    // 光学系
    I18n::reg("ilm_opt_sec", "光学系 / Optics", "Optics");
    I18n::reg("ilm_o_reflector", "リフレクタ (自由曲面)", "Reflector (freeform)");
    I18n::reg("ilm_o_tir",       "TIRレンズ", "TIR lens");
    I18n::reg("ilm_o_diffuser",  "拡散板 (BSDF)", "Diffuser plate (BSDF)");
    I18n::reg("ilm_o_guide",     "導光板 + ドットパターン",
              "Light guide plate + dot pattern");
    I18n::reg("ilm_o_phosphor",  "蛍光体層 (散乱と波長変換)",
              "Phosphor layer (scattering and conversion)");
    I18n::reg("ilm_surface", "表面特性", "Surface property");
    I18n::reg("ilm_sf_specular", "鏡面", "Specular");
    I18n::reg("ilm_sf_lambert",  "拡散", "Diffuse");
    I18n::reg("ilm_sf_bsdf",     "BSDF実測", "Measured BSDF");
    I18n::reg("ilm_sf_abg",      "ABGモデル", "ABG model");

    // 測光・測色
    I18n::reg("ilm_photo_sec", "測光・測色 / Photometry & color",
              "Photometry & color");
    I18n::reg("ilm_c_metric", "指標", "Metric");
    I18n::reg("ilm_c_value",  "値", "Value");
    I18n::reg("ilm_c_target", "目標/規格", "Target / standard");
    I18n::reg("ilm_c_judge",  "判定", "Verdict");
    I18n::reg("ilm_c_basis",  "根拠 / 必要な計算", "Basis / required computation");
    I18n::reg("ilm_pass", "適合", "Pass");
    I18n::reg("ilm_fail", "不適合", "Fail");
    I18n::reg("ilm_ref",  "参考", "Reference");
    I18n::reg("ilm_uncomputed", "未計算", "Not computed");
    I18n::reg("ilm_dash", "—", "—");
    I18n::reg("ilm_m_srcflux", "光源光束 (入力値)", "Source luminous flux (input)");
    I18n::reg("ilm_m_flux",    "系の全光束", "System luminous flux");
    I18n::reg("ilm_m_eff",     "光学効率", "Optical efficiency");
    I18n::reg("ilm_m_beam",    "ビーム角 (FWHM)", "Beam angle (FWHM)");
    I18n::reg("ilm_m_unif",    "照度均斉度", "Illuminance uniformity");
    I18n::reg("ilm_m_cct",     "相関色温度 CCT", "Correlated color temperature CCT");
    I18n::reg("ilm_m_duv",     "Duv (黒体軌跡からのずれ)",
              "Duv (distance from the Planckian locus)");
    I18n::reg("ilm_m_ra",      "演色評価数 Ra", "Color rendering index Ra");
    I18n::reg("ilm_m_tm30",    "TM-30 Rf / Rg", "TM-30 Rf / Rg");
    I18n::reg("ilm_m_xy",      "色度座標 (x, y)", "Chromaticity (x, y)");
    I18n::reg("ilm_m_uv",      "色度座標 (u', v')", "Chromaticity (u', v')");
    I18n::reg("ilm_m_ler",     "放射発光効率 K", "Luminous efficacy of radiation K");
    I18n::reg("ilm_m_peak",    "ピーク波長", "Peak wavelength");
    I18n::reg("ilm_m_uvspread","色ムラ (Δu'v' 配光内)",
              "Color non-uniformity (Δu'v' across the beam)");
    I18n::reg("ilm_m_ugr",     "UGR (グレア)", "UGR (glare)");
    I18n::reg("ilm_b_cie",
              "CIE 1931 等色関数 (Wyman 2013 の解析近似) による三刺激値",
              "Tristimulus values from the CIE 1931 colour-matching functions "
              "(analytic fit, Wyman 2013)");
    I18n::reg("ilm_b_cct",
              "CIE 1960 UCS 上で黒体軌跡までの距離を最小化 (Judd の定義)",
              "Minimum distance to the Planckian locus in the CIE 1960 UCS "
              "(Judd's definition)");
    I18n::reg("ilm_b_ler", "K = 683·∫S·V(λ)dλ / ∫S dλ",
              "K = 683·∫S·V(λ)dλ / ∫S dλ");
    I18n::reg("ilm_b_input", "入力値 (光源仕様)", "Input value (source spec)");
    I18n::reg("ilm_b_needtcs",
              "CIE 13.3 試験色 R1..R8 の分光反射率データが必要 — 未実装",
              "Requires the CIE 13.3 test-colour reflectance data (R1..R8) — "
              "not implemented");
    I18n::reg("ilm_b_needtm30",
              "IES TM-30 の 99 試験色データが必要 — 未実装",
              "Requires the 99 IES TM-30 test colours — not implemented");
    I18n::reg("ilm_b_needugr",
              "器具の輝度分布と観測位置 (CIE 117) が必要 — 未実装",
              "Requires the luminaire luminance distribution and observer geometry "
              "(CIE 117) — not implemented");
    I18n::reg("ilm_cct_undef",
              "黒体軌跡から離れすぎて CCT は定義されない (単色光など)",
              "Too far from the Planckian locus for CCT to be defined "
              "(e.g. monochromatic light)");
    I18n::reg("ilm_photo_note",
              "▸ 測色量は上のスペクトルモデルから計算した結果。"
              "配光量は上のレイトレース幾何を非順次モンテカルロで追跡した結果。"
              "「—」の行は分光反射率データや輝度分布 (いずれも未実装) などが必要な量で、値を推定して表示することはしない。",
              "▸ The colorimetric quantities are computed from the spectrum model "
              "above; the photometric ones come from a non-sequential Monte Carlo "
              "trace of the ray-trace geometry. Rows showing “—” need spectral "
              "reflectance data, a luminance distribution (neither implemented) "
              "or a setting named in the row; no estimated numbers are shown.");
    I18n::reg("ilm_btn_polar", "🗺 配光曲線 (極座標)",
              "🗺 Intensity distribution (polar)");
    I18n::reg("ilm_btn_cie",   "🎨 CIE色度図", "🎨 CIE chromaticity diagram");
    I18n::reg("ilm_btn_illum", "📊 照度分布 (床面)",
              "📊 Illuminance distribution (floor)");
    I18n::reg("ilm_btn_ies",   "💾 IES LM-63 書出", "💾 Export IES LM-63");
    I18n::reg("ilm_btn_ldt", "💾 EULUMDAT (.ldt) 書出",
              "💾 Export EULUMDAT (.ldt)");
    I18n::reg("ilm_dlg_polar", "配光曲線 (光度 I(θ))",
              "Intensity distribution I(theta)");
    I18n::reg("ilm_dlg_illum", "評価面の照度分布", "Illuminance on the target plane");
    I18n::reg("ilm_polar_unit", "cd", "cd");
    I18n::reg("ilm_illum_q", "E", "E");
    I18n::reg("ilm_illum_unit", "lx", "lx");
    I18n::reg("ilm_dlg_close", "閉じる", "Close");
    I18n::reg("ilm_dlg_note",
              "▸ 非順次モンテカルロ・レイトレース (光線 %1 本) の結果。"
              "破線は中心光度の半値 (ビーム角 %2)。",
              "▸ From a non-sequential Monte Carlo ray trace (%1 rays). "
              "The dashed circle is half of the axial intensity (beam angle %2).");
    I18n::reg("ilm_dlg_inote",
              "▸ 評価面 (距離 %1 mm, 半幅 %2 mm) を %3×%3 に分けた照度。"
              "最大 %4 lx / 平均 %5 lx / 均斉度 (min/avg) %6。",
              "▸ Illuminance on the target plane (distance %1 mm, half-width "
              "%2 mm) binned %3x%3. Max %4 lx / mean %5 lx / uniformity "
              "(min/avg) %6.");
    I18n::reg("ilm_ies_title", "IES LM-63 配光ファイルの書出",
              "Export an IES LM-63 photometric file");
    I18n::reg("ilm_ies_filter", "IES 配光ファイル (*.ies);;すべてのファイル (*)",
              "IES photometric file (*.ies);;All files (*)");
    I18n::reg("ilm_ies_ok", "書き出しました: %1\n光源光束 %2 lm / 配光の光束 %3 lm "
              "(光出力比 %4)",
              "Written: %1\nSource flux %2 lm / flux in the distribution %3 lm "
              "(light output ratio %4)");
    I18n::reg("ilm_ies_ng", "書き出せませんでした: %1", "Could not write: %1");
    I18n::reg("ilm_need_trace",
              "配光がまだ計算されていません。下の表の「未計算」の理由を解消すると"
              "作図・書出ができます。",
              "There is no computed distribution yet. Resolve the reason shown "
              "in the table to enable the plots and the export.");
    I18n::reg("ilm_ies_hint",
              "▸ IES LM-63 書出は DIALux・AGi32 等の照明設計ソフト向け。"
              "Type C・TILT=NONE で、鉛直角はビン中心・値はそのビンの平均光度 "
              "(その旨をファイルの [MORE] 行に書きます)。EULUMDAT (.ldt) は"
              "同じ配光を cd/1000lm で書き出します (Isym=1 軸対称)。",
              "▸ The IES LM-63 export targets lighting design tools such as "
              "DIALux and AGi32. It writes Type C with TILT=NONE; the vertical "
              "angles are bin centres and each value is that bin's mean "
              "intensity (stated in the file's [MORE] lines). EULUMDAT (.ldt) "
              "writes the same distribution in cd/1000lm (Isym=1, axially "
              "symmetric).");
    I18n::reg("ilm_ldt_title", "EULUMDAT (.ldt) 配光ファイルの書出",
              "Export a EULUMDAT (.ldt) photometric file");
    I18n::reg("ilm_ldt_filter",
              "EULUMDAT 配光ファイル (*.ldt);;すべてのファイル (*)",
              "EULUMDAT photometric file (*.ldt);;All files (*)");
    I18n::reg("ilm_ldt_ok",
              "書き出しました: %1\n基準ランプ光束 %2 lm / 配光の光束 %3 lm "
              "(LORL %4%)、下向き光束比 (DFF) %5%。\n"
              "光度は cd/1000lm で、読む側が基準光束 %2 lm を掛けて実光度に"
              "戻します。項目 27 の直射比は利用率法を実装していないため 0 です"
              " (DIALux 等は配光から自前で求めます)。",
              "Written: %1\nReference lamp flux %2 lm / flux in the "
              "distribution %3 lm (LORL %4%), downward flux fraction (DFF) "
              "%5%.\nIntensities are in cd/1000lm; the reader multiplies by "
              "the %2 lm reference to get absolute candela. The direct ratios "
              "of item 27 are 0 because the utilisation-factor method is not "
              "implemented (DIALux and friends derive them from the "
              "distribution themselves).");
    I18n::reg("ilm_uw_optics_ok",
              "面の反射モデル「鏡面 / 拡散 / BSDF実測 / ABG」と、リフレクタ・TIRレンズ・導光板・"
              "拡散板・評価面の寸法、蛍光体層 — 下の非順次レイトレースに入り、配光量 (全光束・光学効率・"
              "ビーム角・均斉度) になります",
              "the “specular / diffuse / ABG” surface models and the reflector, "
              "TIR lens, light guide, diffuser and target dimensions, and the phosphor layer — they feed the non-sequential ray "
              "trace below and produce the photometric quantities (flux, "
              "efficiency, beam angle, uniformity)");

    // 非順次レイトレース (optics/IlluminationTrace) の入力と結果
    I18n::reg("ilm_tr_sec", "レイトレース幾何 / Ray-trace geometry",
              "Ray-trace geometry");
    I18n::reg("ilm_tr_refl", "リフレクタ (回転放物面) 焦点距離 / 開口半径 / 反射率",
              "Reflector (paraboloid) focal length / rim radius / reflectance");
    I18n::reg("ilm_tr_diff", "拡散板 位置 z / 半径 / 透過率",
              "Diffuser position z / radius / transmittance");
    I18n::reg("ilm_tr_abg", "ABG 係数 A / B / g", "ABG coefficients A / B / g");
    I18n::reg("ilm_tr_target", "評価面 距離 / 半幅", "Target plane distance / half-width");
    I18n::reg("ilm_tr_chip", "LEDチップ 一辺", "LED chip side");
    I18n::reg("ilm_mm", "mm", "mm");
    I18n::reg("ilm_tr_hint",
              "▸ 光源を焦点に置いた回転放物面。開口半径は R > 2f が要る "
              "(R ≤ 2f では縁が焦点より下に来て光線を捕まえられない)。"
              "評価面は系より遠くに置く。BSDF(Δβ) = A/(B + Δβ^g)。\n"
              "TIRレンズは、点光源の光が平行になるように外形を寸法から決めます。導光板は光源を"
              "端面に並べ、上面が評価面を向きます。ドットの面積率は、取り出しが一様になる形 "
              "(逆数が位置の 1 次) で光源側から反対側へ変わります。どちらも媒質の吸収は含めません。",
              "▸ A paraboloid with the source at its focus. The rim radius must "
              "satisfy R > 2f (at R ≤ 2f the rim sits below the focus and "
              "intercepts nothing). The target plane must be beyond the system. "
              "BSDF(Δβ) = A/(B + Δβ^g).\n"
              "The TIR lens outline is derived from the sizes so that a point source "
              "comes out collimated. The light guide has its sources along one edge and "
              "its top faces the target; the dot coverage varies so that its reciprocal "
              "is linear in position, the form that gives uniform extraction. Neither "
              "includes absorption in the material.");
    I18n::reg("ilm_m_iaxis", "軸上光度", "Axial intensity");
    I18n::reg("ilm_m_ecenter", "評価面 中心照度", "Target-plane centre illuminance");
    I18n::reg("ilm_b_ray", "非順次モンテカルロ・レイトレース (光線 %1 本)",
              "Non-sequential Monte Carlo ray trace (%1 rays)");
    I18n::reg("ilm_b_ray_stat",
              "レイトレース — セルあたりの光線が足りず統計誤差が大きい (光線数を増やす)",
              "Ray trace — too few rays per cell for a meaningful figure "
              "(increase the ray count)");
    I18n::reg("ilm_b_ray_beam",
              "レイトレース — 中心光度の半分へ落ちる角度が無い (視野内に半値点なし)",
              "Ray trace — the intensity never falls to half of its axial value");
    I18n::reg("ilm_b_needwl",
              "蛍光体層か、波長つきのレイデータを使うときに計算します。レンズの分散による色のずれは光タブの"
              "「分散」で見られます",
              "Computed with the phosphor layer or ray data with wavelengths. The color shift from lens "
              "dispersion is available under “Dispersion” in the optical tab");
    I18n::reg("ilm_b_uvspread",
              "ビームの半値の内と外の色の差。光源から出る色の、角度と位置による違いだけによる",
              "Color difference between inside and outside the half-intensity beam. Only "
              "from how the color of the source varies with angle and position");
    I18n::reg("ilm_ly_row1", "蛍光体層 屈折率 / 厚さ / 散乱係数 / 異方性 g",
              "Phosphor layer index / thickness / scattering / anisotropy g");
    I18n::reg("ilm_ly_row2", "蛍光体層 青の吸収係数 / 量子効率 / 下面の反射率",
              "Phosphor layer blue absorption / quantum yield / floor reflectance");
    I18n::reg("ilm_per_mm", "/mm", "/mm");
    I18n::reg("ilm_ly_out",
              "青い光の %1 % がそのまま、%2 % が変換されて上面から出ます (残りは波長変換と"
              "量子効率の損失 %3 %、下面の吸収 %4 %)。変換光/青の強度比は %5、%6。"
              "正面 (30° 以内) と斜め (60° 以上) の色の差は Δu'v' = %7。",
              "%1 % of the blue light leaves unchanged and %2 % leaves converted (the rest: "
              "%3 % lost in conversion, %4 % absorbed by the floor). Converted/blue peak "
              "ratio %5, %6. Color difference between the front (within 30 deg) and the side "
              "(beyond 60 deg): Δu'v' = %7.");
    I18n::reg("ilm_ly_cct", "CCT %1 K (Duv %2)", "CCT %1 K (Duv %2)");
    I18n::reg("ilm_ly_nocct", "CCT は定義されない色", "a color without a CCT");
    I18n::reg("ilm_ly_copy", "この強度比を分光分布に使う",
              "Use this ratio in the spectrum");
    I18n::reg("ilm_ly_note",
              "▸ 既定の係数は計算例です。実際の蛍光体の測定値か、粒径と濃度から求めた値を"
              "入れてください。変換光の再吸収と、温度による効率の低下は入れていません。下の表の"
              "CCT などは、分光分布の欄の強度比から計算した値です。",
              "▸ The default coefficients are an example. Enter values measured for your "
              "phosphor or derived from its particle size and concentration. Re-absorption "
              "of the converted light and thermal quenching are not included. The CCT and "
              "related rows in the table use the ratio in the spectrum section.");
    // 追跡できない理由 (絶対規則 5: 値を出さずに理由を出す)
    I18n::reg("ilm_no_raydata",
              "光源モデル「レイデータ (実測)」— ファイルを読めません (理由は光源の欄)",
              "Source model “ray data (measured)” — the file cannot be read (see the "
              "light source section)");
    I18n::reg("ilm_no_raystart",
              "レイデータの出発点が、レンズの空洞・リフレクタ・拡散板・導光板とのすき間の"
              "いずれかに収まっていない (光源の欄の範囲と寸法を比べてください)",
              "Some ray-data starting points lie outside the lens cavity, the reflector, the "
              "diffuser side or the gap to the light guide (compare the range shown in the "
              "light source section)");
    I18n::reg("ilm_no_phosray",
              "レイデータには蛍光体の光が含まれているので、蛍光体層とは同時に使えません "
              "(蛍光体層のチェックを外すと追跡します)",
              "Ray data already contains the phosphor light and cannot be combined with the "
              "phosphor layer (clear the phosphor layer to trace)");
    I18n::reg("ilm_no_bsdf",
              "面の反射モデル「BSDF実測」— 表を読めません (理由は下の「BSDF の表」)",
              "Surface model “measured BSDF” — the table cannot be read (see “BSDF table” "
              "below)");
    I18n::reg("ilm_bsdf_row", "BSDF の表 (CSV)", "BSDF table (CSV)");
    I18n::reg("ilm_bsdf_filter", "BSDF の表 (*.csv *.txt);;すべてのファイル (*)",
              "BSDF table (*.csv *.txt);;All files (*)");
    I18n::reg("ilm_bsdf_format",
              "1 行に「入射角 θi [°], 散乱角 θs [°], 方位 φs [°], BSDF [1/sr]」。角度は面の法線から、"
              "φs は 0° が光の進む側 (鏡面反射・直進の側)、180° が光の来た側。測っていない角度の"
              "値は 0 とみなします。",
              "One line per value: incidence θi [deg], scatter angle θs [deg], azimuth φs [deg], "
              "BSDF [1/sr]. Angles are from the surface normal; φs = 0 is the forward side "
              "(specular / straight through) and 180 the side the light came from. Angles that "
              "were not measured count as 0.");
    I18n::reg("ilm_bsdf_info",
              "入射角 %1 点 (%2〜%3°)。表を積分した反射率または透過率は %4〜%5。追跡では表の"
              "角度分布だけを使い、全体の量は上の反射率・透過率の欄で決めます。",
              "%1 incidence angles (%2 to %3 deg). The table integrates to a reflectance or "
              "transmittance of %4 to %5. The trace uses only the angular shape; the totals "
              "come from the reflectance and transmittance fields above.");
    I18n::reg("ilm_bsdf_over",
              " 1 を超える値があります。単位が 1/sr か、cosθs を掛けた値でないかを確認してください。",
              " Values above 1 were found: check that the unit is 1/sr and that the data are not "
              "already multiplied by cosθs.");
    I18n::reg("ilm_no_elem",
              "蛍光体層は、分光分布が白色LEDのときだけ使えます "
              "(チェックを外すと追跡します)",
              "The phosphor layer needs the white LED spectrum (clear it to trace)");
    I18n::reg("ilm_no_layer",
              "蛍光体層の値が範囲の外 (屈折率 1〜4、厚さ > 0、係数 0 以上で係数の和 × 厚さ ≤ 100、"
              "|g| < 1、量子効率と反射率は 0〜1、変換光のピークは青より長い波長)",
              "A phosphor layer value is out of range (index 1..4, thickness > 0, "
              "coefficients ≥ 0 with sum × thickness ≤ 100, |g| < 1, yield and reflectance "
              "in 0..1, converted peak at a longer wavelength than blue)");
    I18n::reg("ilm_no_focal", "リフレクタの焦点距離が 0 以下",
              "The reflector focal length must be positive");
    I18n::reg("ilm_no_radius",
              "リフレクタの開口半径は R > 2f が要る (拡散板の半径は 0 より大きく)",
              "The reflector rim radius must satisfy R > 2f (and the diffuser "
              "radius must be positive)");
    I18n::reg("ilm_no_target", "評価面は系より遠くへ置く (距離・半幅が 0 以下)",
              "The target plane must be beyond the system (distance and "
              "half-width must be positive)");
    I18n::reg("ilm_no_flux", "光束 (または LEDチップ寸法) が 0 以下",
              "The luminous flux (or the LED chip size) must be positive");
    I18n::reg("ilm_no_lens",
              "TIRレンズの寸法が成り立たない (1 < 屈折率 < 4、0 < 空洞の半径 < 底の外半径、"
              "高さ > 0、LEDチップの対角が空洞に入ること)",
              "The TIR lens dimensions do not work (1 < index < 4, 0 < cavity radius "
              "< base radius, height > 0, and the LED chip must fit in the cavity)");
    I18n::reg("ilm_no_guide",
              "導光板の寸法が成り立たない (1 < 屈折率 < 4、寸法と間隔は正、光源は 1 個以上、"
              "面積率は 0 より大きく 1 以下、反射率は 0〜1)",
              "The light guide dimensions do not work (1 < index < 4, positive sizes "
              "and gap, at least one source, dot coverage in (0, 1], reflectances in "
              "0..1)");
    I18n::reg("ilm_no_overlap",
              "要素が重なっている (リフレクタは導光板と併用できず、TIRレンズを囲む大きさが要る。"
              "拡散板はレンズや導光板より先に置く。レンズと導光板は一方だけ)",
              "Elements overlap (the reflector cannot be combined with the light guide "
              "and must enclose the TIR lens; the diffuser goes beyond the lens or "
              "guide; use either the lens or the guide)");
    I18n::reg("ilm_no_axis",
              "導光板の配光は軸対称ではないので、1 つの角度では表せない",
              "A light guide's distribution is not axially symmetric, so one angle "
              "cannot describe it");
    I18n::reg("ilm_no_axis_dlg",
              "導光板の配光は軸対称ではないので、軸対称を前提にした配光曲線・IES・EULUMDAT は"
              "出しません。照度分布は表示できます。",
              "A light guide's distribution is not axially symmetric, so the polar plot, "
              "IES and EULUMDAT outputs, which assume symmetry, are not produced. The "
              "illuminance map is available.");
    I18n::reg("ilm_tr_lens", "TIRレンズ 屈折率 / 空洞の半径 / 空洞の高さ / 底の外半径",
              "TIR lens index / cavity radius / cavity height / base radius");
    I18n::reg("ilm_tr_lens_out",
              "開口の直径 %1 mm、高さ %2 mm。光源から %3° より内側は天井、外側は全反射面で"
              "平行にします。",
              "Aperture diameter %1 mm, height %2 mm. Light within %3 deg of the axis is "
              "collimated by the cavity top, the rest by the reflecting side.");
    I18n::reg("ilm_tr_guide", "導光板 屈折率 / 長さ / 幅 / 厚さ",
              "Light guide index / length / width / thickness");
    I18n::reg("ilm_tr_edge", "導光板の光源 個数 / 端面との間隔",
              "Light guide sources: count / gap to the edge");
    I18n::reg("ilm_tr_dots", "ドットの面積率 光源側 / 反対側、反射率 ドット / 反射シート",
              "Dot coverage near / far, reflectance of dots / sheet");
    I18n::reg("ilm_m_guide", "導光板 上面から出る光束", "Light guide: flux from the top");
    I18n::reg("ilm_m_guideunif", "導光板 上面の均斉度 (最小/最大)",
              "Light guide: top-face uniformity (min/max)");
    I18n::reg("ilm_guide_leak",
              "ほかに、反対側の端面から %1 lm が漏れ、ドットと反射シートで %2 lm が吸収される",
              "Besides, %1 lm leaks from the far edge and the dots and sheet absorb %2 lm");
    I18n::reg("ilm_guide_note", "長さ方向を %1 に分けた帯の光束発散度。最小 %2、最大 %3 lm/m²",
              "Exitance of %1 bands along the length; min %2, max %3 lm/m2");
    I18n::reg("ilm_no_rays", "光線数が 0 以下", "The ray count must be positive");
    return true;
}();

// 測光・測色表の 1 行 (kind: "ok"/"warn"/"acc"/"" = 未計算)
struct PhotoOut {
    QString item, value, target, judge, basis;
    const char *kind = "";
};

// バッジ (mock の .badge ok / warn / err / acc)
QString badgeCss(const char *kind)
{
    QString css = "border-radius:3px; padding:1px 6px; font-size:11px;";
    if (qstrcmp(kind, "ok") == 0)        css += "background:#DFF6DD; color:#0F7B0F;";
    else if (qstrcmp(kind, "warn") == 0) css += "background:#FFF4CE; color:#9D5D00;";
    else if (qstrcmp(kind, "err") == 0)  css += "background:#FDE7E9; color:#B91C1C;";
    else if (qstrcmp(kind, "acc") == 0)  css += "background:#DEECF9; color:#0078D4;";
    else                                 css += "background:palette(midlight);";
    return css;
}

QLabel *makeBadge(const QString &text, const char *kind, QWidget *parent)
{
    auto *b = new QLabel(text, parent);
    b->setTextFormat(Qt::PlainText);
    b->setStyleSheet(badgeCss(kind));
    return b;
}

// 表セル内バッジ (左寄せ)
QWidget *badgeCell(const QString &text, const char *kind)
{
    auto *w = new QWidget;
    auto *h = new QHBoxLayout(w);
    h->setContentsMargins(4, 2, 4, 2);
    h->addWidget(makeBadge(text, kind, w));
    h->addStretch(1);
    return w;
}

QLabel *hintLabel(const QString &text, QWidget *parent)
{
    auto *l = new QLabel(text, parent);
    l->setTextFormat(Qt::PlainText);
    l->setWordWrap(true);
    return l;
}

QLabel *noteLabel(const QString &text, QWidget *parent)
{
    auto *l = new QLabel(text, parent);
    l->setTextFormat(Qt::PlainText);
    l->setWordWrap(true);
    l->setStyleSheet("font-size:11px; color:palette(mid);");
    return l;
}

QLineEdit *numEdit(int width, QWidget *parent)
{
    auto *e = new QLineEdit(parent);
    if (width > 0) e->setMaximumWidth(width);
    return e;
}

QCheckBox *makeCheck(const QString &text, QWidget *parent)
{
    return new QCheckBox(text, parent);
}

// <Seg> 相当: 排他 checkable QPushButton の一列
QButtonGroup *segRow(QHBoxLayout *row, const QStringList &labels, QWidget *parent)
{
    auto *g = new QButtonGroup(parent);
    g->setExclusive(true);
    for (int i = 0; i < labels.size(); ++i) {
        auto *b = new QPushButton(labels.at(i), parent);
        b->setCheckable(true);
        b->setStyleSheet("font-size:11px; padding:2px 8px;");
        g->addButton(b, i);
        row->addWidget(b);
    }
    row->addStretch(1);
    return g;
}

void setSeg(QButtonGroup *g, int index)
{
    if (auto *b = g->button(index)) b->setChecked(true);
}

QTableWidgetItem *textItem(const QString &s)
{
    auto *it = new QTableWidgetItem(s);
    it->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    return it;
}

QTableWidgetItem *numItem(const QString &s)
{
    auto *it = textItem(s);
    it->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    return it;
}

QString fmt(double v, int dec) { return QString::number(v, 'f', dec); }

double readNum(QLineEdit *e, double fallback)
{
    bool ok = false;
    const double v = e->text().toDouble(&ok);
    return ok ? v : fallback;
}

// 未計算行 (値も目標も出さない)
PhotoOut uncomputed(const QString &item, const QString &basis)
{
    PhotoOut p;
    p.item = item;
    p.value = I18n::tr("ilm_dash");
    p.target = I18n::tr("ilm_dash");
    p.judge = I18n::tr("ilm_uncomputed");
    p.basis = basis;
    p.kind = "";
    return p;
}

// 計算済みだが判定対象でない行
PhotoOut computed(const QString &item, const QString &value,
                  const QString &basis)
{
    PhotoOut p;
    p.item = item;
    p.value = value;
    p.target = I18n::tr("ilm_dash");
    p.judge = I18n::tr("ilm_ref");
    p.basis = basis;
    p.kind = "acc";
    return p;
}

// パラメータ 1 行 (ラベル + QLineEdit の並び) を作るヘルパー
QWidget *paramRow(QWidget *parent, const QVector<QLineEdit *> &edits,
                  const QStringList &units)
{
    auto *w = new QWidget(parent);
    auto *h = new QHBoxLayout(w);
    h->setContentsMargins(0, 0, 0, 0);
    for (int i = 0; i < edits.size(); ++i) {
        h->addWidget(edits[i]);
        if (i < units.size() && !units[i].isEmpty())
            h->addWidget(new QLabel(units[i], w));
    }
    h->addStretch(1);
    return w;
}
} // namespace

// ── IlluminationTab ─────────────────────────────────────────────────────────
IlluminationTab::IlluminationTab(Project *project, QWidget *parent)
    : QScrollArea(parent), m_p(project),
      m_app(nullptr),
      m_srcModel(nullptr), m_rayFile(nullptr), m_spectrum(nullptr),
      m_flux(nullptr), m_rays(nullptr), m_spectrumStack(nullptr),
      m_bluePeak(nullptr), m_blueFwhm(nullptr), m_phosPeak(nullptr),
      m_phosFwhm(nullptr), m_phosRatio(nullptr),
      m_rPeak(nullptr), m_rFwhm(nullptr), m_rRatio(nullptr),
      m_gPeak(nullptr), m_gFwhm(nullptr), m_gRatio(nullptr),
      m_bPeak(nullptr), m_bFwhm(nullptr), m_bRatio(nullptr),
      m_blackbody(nullptr), m_monoPeak(nullptr), m_monoFwhm(nullptr),
      m_cctTarget(nullptr), m_cctTol(nullptr), m_duvTol(nullptr),
      m_reflector(nullptr), m_tirLens(nullptr), m_diffuser(nullptr),
      m_lightGuide(nullptr), m_phosphor(nullptr), m_surface(nullptr),
      m_photoTable(nullptr)
{
    auto *body = new QWidget(this);
    auto *v = new QVBoxLayout(body);
    v->setContentsMargins(8, 8, 8, 8);
    v->setSpacing(8);

    // ── 照明光学・測色 (用途) ───────────────────────────────────────────────
    auto *sTop = new SectionBox(I18n::tr("ilm_title"), body);
    sTop->vbox()->addWidget(hintLabel(I18n::tr("ilm_hint"), sTop));

    auto *appRow = new QHBoxLayout();
    appRow->setSpacing(4);
    m_app = segRow(appRow, { I18n::tr("ilm_app_led"), I18n::tr("ilm_app_auto"),
                             I18n::tr("ilm_app_backlight"),
                             I18n::tr("ilm_app_solar") }, sTop);
    sTop->form()->addRow(I18n::tr("ilm_app"), appRow);
    v->addWidget(sTop);

    // ── 光源 / Light source ─────────────────────────────────────────────────
    auto *sSrc = new SectionBox(I18n::tr("ilm_src_sec"), body);

    auto *mdlRow = new QHBoxLayout();
    mdlRow->setSpacing(4);
    m_srcModel = segRow(mdlRow, { I18n::tr("ilm_mdl_lambert"),
                                  I18n::tr("ilm_mdl_ray"),
                                  I18n::tr("ilm_mdl_chip") }, sSrc);
    sSrc->form()->addRow(I18n::tr("ilm_model"), mdlRow);

    auto *rayRow = new QHBoxLayout();
    m_rayFile = new QLineEdit(sSrc);
    rayRow->addWidget(m_rayFile, 1);
    // 参照: 読み込みは io/RayFileIO (選んだときに系を組む側が読む)
    auto *rayBrowse = new QPushButton(I18n::tr("ilm_browse"), sSrc);
    connect(rayBrowse, &QPushButton::clicked, this, [this] {
        const QString f = QFileDialog::getOpenFileName(
            this, I18n::tr("ilm_raydata"), m_rayFile->text(),
            I18n::tr("ilm_ray_filter"));
        if (!f.isEmpty()) { m_rayFile->setText(f); onEdited(); }
    });
    rayRow->addWidget(rayBrowse);
    sSrc->form()->addRow(I18n::tr("ilm_raydata"), rayRow);

    m_rayInfo = noteLabel(QString(), sSrc);
    m_rayInfo->setObjectName("ilm_ray_info");
    sSrc->form()->addRow(m_rayInfo);
    sSrc->form()->addRow(hintLabel(I18n::tr("ilm_formats"), sSrc));

    m_spectrum = new QComboBox(sSrc);
    m_spectrum->addItem(I18n::tr("ilm_sp_white"));
    m_spectrum->addItem(I18n::tr("ilm_sp_rgb"));
    m_spectrum->addItem(I18n::tr("ilm_sp_full"));
    m_spectrum->addItem(I18n::tr("ilm_sp_mono"));
    sSrc->form()->addRow(I18n::tr("ilm_spectrum"), m_spectrum);

    // スペクトルモデルのパラメータ (選択したモデルの欄だけを見せる)
    m_spectrumStack = new QStackedWidget(sSrc);
    {   // 0: 白色 LED (青 + 蛍光体)
        auto *pg = new QWidget(m_spectrumStack);
        auto *f = new QFormLayout(pg);
        f->setContentsMargins(0, 0, 0, 0);
        m_bluePeak = numEdit(70, pg); m_blueFwhm = numEdit(70, pg);
        m_phosPeak = numEdit(70, pg); m_phosFwhm = numEdit(70, pg);
        m_phosRatio = numEdit(70, pg);
        f->addRow(I18n::tr("ilm_blue"),
                  paramRow(pg, { m_bluePeak, m_blueFwhm },
                           { I18n::tr("ilm_nm"), I18n::tr("ilm_nm") }));
        f->addRow(I18n::tr("ilm_phos"),
                  paramRow(pg, { m_phosPeak, m_phosFwhm, m_phosRatio },
                           { I18n::tr("ilm_nm"), I18n::tr("ilm_nm"), QString() }));
        m_spectrumStack->addWidget(pg);
    }
    {   // 1: RGB 3 チップ
        auto *pg = new QWidget(m_spectrumStack);
        auto *f = new QFormLayout(pg);
        f->setContentsMargins(0, 0, 0, 0);
        m_rPeak = numEdit(70, pg); m_rFwhm = numEdit(70, pg); m_rRatio = numEdit(70, pg);
        m_gPeak = numEdit(70, pg); m_gFwhm = numEdit(70, pg); m_gRatio = numEdit(70, pg);
        m_bPeak = numEdit(70, pg); m_bFwhm = numEdit(70, pg); m_bRatio = numEdit(70, pg);
        const QStringList u = { I18n::tr("ilm_nm"), I18n::tr("ilm_nm"), QString() };
        f->addRow(I18n::tr("ilm_red"),   paramRow(pg, { m_rPeak, m_rFwhm, m_rRatio }, u));
        f->addRow(I18n::tr("ilm_green"), paramRow(pg, { m_gPeak, m_gFwhm, m_gRatio }, u));
        f->addRow(I18n::tr("ilm_blue3"), paramRow(pg, { m_bPeak, m_bFwhm, m_bRatio }, u));
        m_spectrumStack->addWidget(pg);
    }
    {   // 2: フルスペクトル (黒体放射)
        auto *pg = new QWidget(m_spectrumStack);
        auto *f = new QFormLayout(pg);
        f->setContentsMargins(0, 0, 0, 0);
        m_blackbody = numEdit(80, pg);
        f->addRow(I18n::tr("ilm_bbtemp"),
                  paramRow(pg, { m_blackbody }, { I18n::tr("ilm_kelvin") }));
        m_spectrumStack->addWidget(pg);
    }
    {   // 3: 単色
        auto *pg = new QWidget(m_spectrumStack);
        auto *f = new QFormLayout(pg);
        f->setContentsMargins(0, 0, 0, 0);
        m_monoPeak = numEdit(70, pg); m_monoFwhm = numEdit(70, pg);
        f->addRow(I18n::tr("ilm_mono"),
                  paramRow(pg, { m_monoPeak, m_monoFwhm },
                           { I18n::tr("ilm_nm"), I18n::tr("ilm_nm") }));
        m_spectrumStack->addWidget(pg);
    }
    sSrc->form()->addRow(I18n::tr("ilm_sp_params"), m_spectrumStack);
    sSrc->form()->addRow(noteLabel(I18n::tr("ilm_sp_hint"), sSrc));

    auto *fluxRow = new QHBoxLayout();
    m_flux = numEdit(100, sSrc);
    m_rays = numEdit(100, sSrc);
    fluxRow->addWidget(m_flux);
    fluxRow->addWidget(new QLabel(I18n::tr("ilm_flux_unit"), sSrc));
    fluxRow->addWidget(new QLabel(I18n::tr("ilm_rays"), sSrc));
    fluxRow->addWidget(m_rays);
    fluxRow->addStretch(1);
    sSrc->form()->addRow(I18n::tr("ilm_flux"), fluxRow);

    auto *tgRow = new QHBoxLayout();
    m_cctTarget = numEdit(80, sSrc);
    m_cctTol    = numEdit(70, sSrc);
    m_duvTol    = numEdit(80, sSrc);
    tgRow->addWidget(new QLabel(I18n::tr("ilm_tg_cct"), sSrc));
    tgRow->addWidget(m_cctTarget);
    tgRow->addWidget(new QLabel(I18n::tr("ilm_tg_pm"), sSrc));
    tgRow->addWidget(m_cctTol);
    tgRow->addWidget(new QLabel(I18n::tr("ilm_tg_duv"), sSrc));
    tgRow->addWidget(m_duvTol);
    tgRow->addStretch(1);
    sSrc->form()->addRow(I18n::tr("ilm_target_sec"), tgRow);
    v->addWidget(sSrc);

    // ── 光学系 / Optics ─────────────────────────────────────────────────────
    auto *sOpt = new SectionBox(I18n::tr("ilm_opt_sec"), body);

    auto *o1 = new QHBoxLayout();
    m_reflector = makeCheck(I18n::tr("ilm_o_reflector"), sOpt);
    m_tirLens   = makeCheck(I18n::tr("ilm_o_tir"),       sOpt);
    m_diffuser  = makeCheck(I18n::tr("ilm_o_diffuser"),  sOpt);
    o1->addWidget(m_reflector);
    o1->addWidget(m_tirLens);
    o1->addWidget(m_diffuser);
    o1->addStretch(1);
    sOpt->form()->addRow(o1);

    auto *o2 = new QHBoxLayout();
    m_lightGuide = makeCheck(I18n::tr("ilm_o_guide"),    sOpt);
    m_phosphor   = makeCheck(I18n::tr("ilm_o_phosphor"), sOpt);
    o2->addWidget(m_lightGuide);
    o2->addWidget(m_phosphor);
    o2->addStretch(1);
    sOpt->form()->addRow(o2);

    auto *sfRow = new QHBoxLayout();
    sfRow->setSpacing(4);
    m_surface = segRow(sfRow, { I18n::tr("ilm_sf_specular"),
                                I18n::tr("ilm_sf_lambert"),
                                I18n::tr("ilm_sf_bsdf"),
                                I18n::tr("ilm_sf_abg") }, sOpt);
    sOpt->form()->addRow(I18n::tr("ilm_surface"), sfRow);
    sOpt->vbox()->addWidget(hintLabel(I18n::tr("ilm_uw_optics_ok"), sOpt));
    v->addWidget(sOpt);

    // ── レイトレース幾何 / Ray-trace geometry ──────────────────────────────
    auto *sTr = new SectionBox(I18n::tr("ilm_tr_sec"), body);
    const QString mm = I18n::tr("ilm_mm");
    m_reflF   = numEdit(70, sTr); m_reflR  = numEdit(70, sTr); m_reflRho = numEdit(70, sTr);
    m_diffZ   = numEdit(70, sTr); m_diffR  = numEdit(70, sTr); m_diffTau = numEdit(70, sTr);
    m_abgA    = numEdit(70, sTr); m_abgB   = numEdit(70, sTr); m_abgG    = numEdit(70, sTr);
    m_tgtD    = numEdit(70, sTr); m_tgtW   = numEdit(70, sTr); m_chip    = numEdit(70, sTr);
    sTr->form()->addRow(I18n::tr("ilm_tr_refl"),
                        paramRow(sTr, { m_reflF, m_reflR, m_reflRho },
                                 { mm, mm, QString() }));
    sTr->form()->addRow(I18n::tr("ilm_tr_diff"),
                        paramRow(sTr, { m_diffZ, m_diffR, m_diffTau },
                                 { mm, mm, QString() }));
    m_lensOut = noteLabel(QString(), sTr);
    m_lensOut->setObjectName("ilm_lens_out");
    for (QLineEdit *&e : m_lensEd) e = numEdit(60, sTr);
    for (QLineEdit *&e : m_guideEd) e = numEdit(60, sTr);
    m_lensRow = paramRow(sTr, { m_lensEd[0], m_lensEd[1], m_lensEd[2], m_lensEd[3] },
                         { QString(), mm, mm, mm });
    sTr->form()->addRow(I18n::tr("ilm_tr_lens"), m_lensRow);
    sTr->form()->addRow(m_lensOut);
    m_guideRow[0] = paramRow(sTr, { m_guideEd[0], m_guideEd[1], m_guideEd[2], m_guideEd[3] },
                             { QString(), mm, mm, mm });
    m_guideRow[1] = paramRow(sTr, { m_guideEd[4], m_guideEd[5] }, { QString(), mm });
    m_guideRow[2] = paramRow(sTr, { m_guideEd[6], m_guideEd[7], m_guideEd[8], m_guideEd[9] },
                             { QString(), QString(), QString(), QString() });
    sTr->form()->addRow(I18n::tr("ilm_tr_guide"), m_guideRow[0]);
    sTr->form()->addRow(I18n::tr("ilm_tr_edge"), m_guideRow[1]);
    sTr->form()->addRow(I18n::tr("ilm_tr_dots"), m_guideRow[2]);
    for (QLineEdit *&e : m_layerEd) e = numEdit(60, sTr);
    const QString pmm = I18n::tr("ilm_per_mm");
    m_layerRow[0] = paramRow(sTr, { m_layerEd[0], m_layerEd[1], m_layerEd[2], m_layerEd[3] },
                             { QString(), mm, pmm, QString() });
    m_layerRow[1] = paramRow(sTr, { m_layerEd[4], m_layerEd[5], m_layerEd[6] },
                             { pmm, QString(), QString() });
    m_layerEd[4]->setObjectName("ilm_layer_absorb");
    m_layerCopy = new QPushButton(I18n::tr("ilm_ly_copy"), sTr);
    m_layerCopy->setObjectName("ilm_layer_copy");
    m_layerRow[1]->layout()->addWidget(m_layerCopy);
    m_layerOut = noteLabel(QString(), sTr);
    m_layerOut->setObjectName("ilm_layer_out");
    sTr->form()->addRow(I18n::tr("ilm_ly_row1"), m_layerRow[0]);
    sTr->form()->addRow(I18n::tr("ilm_ly_row2"), m_layerRow[1]);
    sTr->form()->addRow(m_layerOut);
    sTr->form()->addRow(I18n::tr("ilm_tr_abg"),
                        paramRow(sTr, { m_abgA, m_abgB, m_abgG },
                                 { QString(), QString(), QString() }));
    m_bsdfRow = new QWidget(sTr);
    auto *bl = new QHBoxLayout(m_bsdfRow);
    bl->setContentsMargins(0, 0, 0, 0);
    m_bsdfFile = new QLineEdit(m_bsdfRow);
    m_bsdfFile->setObjectName("ilm_bsdf_file");
    bl->addWidget(m_bsdfFile, 1);
    auto *bsdfBrowse = new QPushButton(I18n::tr("ilm_browse"), m_bsdfRow);
    connect(bsdfBrowse, &QPushButton::clicked, this, [this] {
        const QString f = QFileDialog::getOpenFileName(
            this, I18n::tr("ilm_bsdf_row"), m_bsdfFile->text(), I18n::tr("ilm_bsdf_filter"));
        if (!f.isEmpty()) { m_bsdfFile->setText(f); onEdited(); }
    });
    bl->addWidget(bsdfBrowse);
    sTr->form()->addRow(I18n::tr("ilm_bsdf_row"), m_bsdfRow);
    m_bsdfInfo = noteLabel(QString(), sTr);
    m_bsdfInfo->setObjectName("ilm_bsdf_info");
    sTr->form()->addRow(m_bsdfInfo);
    sTr->form()->addRow(I18n::tr("ilm_tr_target"),
                        paramRow(sTr, { m_tgtD, m_tgtW }, { mm, mm }));
    sTr->form()->addRow(I18n::tr("ilm_tr_chip"),
                        paramRow(sTr, { m_chip }, { mm }));
    sTr->vbox()->addWidget(hintLabel(I18n::tr("ilm_tr_hint"), sTr));
    v->addWidget(sTr);

    // ── 測光・測色 / Photometry & color ─────────────────────────────────────
    auto *sPh = new SectionBox(I18n::tr("ilm_photo_sec"), body);

    m_photoTable = new QTableWidget(0, 5, sPh);
    m_photoTable->setHorizontalHeaderLabels({ I18n::tr("ilm_c_metric"),
                                              I18n::tr("ilm_c_value"),
                                              I18n::tr("ilm_c_target"),
                                              I18n::tr("ilm_c_judge"),
                                              I18n::tr("ilm_c_basis") });
    m_photoTable->verticalHeader()->setVisible(false);
    m_photoTable->verticalHeader()->setDefaultSectionSize(26);
    m_photoTable->horizontalHeader()
        ->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_photoTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
    m_photoTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_photoTable->setMinimumHeight(330);
    sPh->vbox()->addWidget(m_photoTable);
    sPh->vbox()->addWidget(noteLabel(I18n::tr("ilm_photo_note"), sPh));

    auto *btnRow = new QHBoxLayout();
    // 配光曲線・照度分布・IES/EULUMDAT 書出はレイトレース結果から作る (実装済み)。
    // CIE 色度図は未実装 — 無効化して明示する (絶対規則 5)
    auto *btnPolar = new QPushButton(I18n::tr("ilm_btn_polar"), sPh);
    auto *btnIllum = new QPushButton(I18n::tr("ilm_btn_illum"), sPh);
    auto *btnIes   = new QPushButton(I18n::tr("ilm_btn_ies"), sPh);
    auto *btnCie   = new QPushButton(I18n::tr("ilm_btn_cie"), sPh);
    auto *btnLdt   = new QPushButton(I18n::tr("ilm_btn_ldt"), sPh);
    connect(btnPolar, &QPushButton::clicked, this, &IlluminationTab::showPolarPlot);
    connect(btnIllum, &QPushButton::clicked, this, &IlluminationTab::showIlluminanceMap);
    connect(btnIes,   &QPushButton::clicked, this, &IlluminationTab::exportIes);
    connect(btnLdt,   &QPushButton::clicked, this, &IlluminationTab::exportLdt);
    // CIE 色度図: 既存の等色関数は Wyman et al. の解析近似で、波長ごとに
    //   正規化するスペクトル軌跡では末端が大きく外れる (700 nm で x = 0.568、
    //   実測の表では 0.735)。CIE 1931 の数表とその出所・ライセンスが要る。
    tabhelp::markNotImplemented(btnCie, I18n::tr(tabhelp::notimpl::kData));
    for (QPushButton *b : { btnPolar, btnIllum, btnIes, btnCie, btnLdt })
        btnRow->addWidget(b);
    btnRow->addStretch(1);
    sPh->vbox()->addLayout(btnRow);

    sPh->vbox()->addWidget(hintLabel(I18n::tr("ilm_ies_hint"), sPh));
    v->addWidget(sPh);

    v->addStretch(1);
    setWidget(body);
    setWidgetResizable(true);
    setFrameShape(QFrame::NoFrame);

    // ── 配線 ────────────────────────────────────────────────────────────────
    for (QLineEdit *e : m_lensEd)
        connect(e, &QLineEdit::editingFinished, this, &IlluminationTab::onEdited);
    for (QLineEdit *e : m_layerEd)
        connect(e, &QLineEdit::editingFinished, this, &IlluminationTab::onEdited);
    connect(m_layerCopy, &QPushButton::clicked, this, [this] {
        const illum::PhosphorEmission e = illum::phosphorFromOpts(m_p->illumination());
        if (!e.valid) return;
        m_phosRatio->setText(fmt(e.peakRatio(), 3));
        onEdited();
    });
    m_phosphor->setObjectName("ilm_phosphor");
    for (QLineEdit *e : m_guideEd)
        connect(e, &QLineEdit::editingFinished, this, &IlluminationTab::onEdited);
    m_tirLens->setObjectName("ilm_tir");
    m_lightGuide->setObjectName("ilm_guide");
    m_photoTable->setObjectName("ilm_photo");
    for (QLineEdit *e : { m_reflF, m_reflR, m_reflRho, m_diffZ, m_diffR,
                          m_diffTau, m_abgA, m_abgB, m_abgG,
                          m_tgtD, m_tgtW, m_chip })
        connect(e, &QLineEdit::editingFinished, this, &IlluminationTab::onEdited);
    for (QLineEdit *e : { m_rayFile, m_bsdfFile, m_flux, m_rays,
                          m_bluePeak, m_blueFwhm, m_phosPeak, m_phosFwhm,
                          m_phosRatio, m_rPeak, m_rFwhm, m_rRatio,
                          m_gPeak, m_gFwhm, m_gRatio, m_bPeak, m_bFwhm, m_bRatio,
                          m_blackbody, m_monoPeak, m_monoFwhm,
                          m_cctTarget, m_cctTol, m_duvTol })
        connect(e, &QLineEdit::editingFinished, this, &IlluminationTab::onEdited);
    for (QCheckBox *c : { m_reflector, m_tirLens, m_diffuser, m_lightGuide,
                          m_phosphor })
        connect(c, &QCheckBox::toggled, this, &IlluminationTab::onEdited);
    for (QButtonGroup *g : { m_app, m_srcModel, m_surface })
        connect(g, &QButtonGroup::idClicked, this, &IlluminationTab::onEdited);
    connect(m_spectrum, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { updateSpectrumPage(); onEdited(); });
    connect(project, &Project::loaded, this, &IlluminationTab::refresh);

    refresh();
}

void IlluminationTab::apply()
{
    if (m_updating) return;
    IlluminationOpts &o = m_p->illumination();

    o.app      = qBound(0, m_app->checkedId(), 3);
    o.srcModel = qBound(0, m_srcModel->checkedId(), 2);
    o.rayFile  = m_rayFile->text();
    o.bsdfFile = m_bsdfFile->text().trimmed();
    o.spectrum = qBound(0, m_spectrum->currentIndex(), 3);
    o.flux_lm  = readNum(m_flux, o.flux_lm);
    o.rays     = readNum(m_rays, o.rays);

    o.reflector  = m_reflector->isChecked();
    o.tirLens    = m_tirLens->isChecked();
    o.diffuser   = m_diffuser->isChecked();
    o.lightGuide = m_lightGuide->isChecked();
    o.phosphor   = m_phosphor->isChecked();
    o.surface    = qBound(0, m_surface->checkedId(), 3);

    o.bluePeak_nm = readNum(m_bluePeak, o.bluePeak_nm);
    o.blueFwhm_nm = readNum(m_blueFwhm, o.blueFwhm_nm);
    o.phosPeak_nm = readNum(m_phosPeak, o.phosPeak_nm);
    o.phosFwhm_nm = readNum(m_phosFwhm, o.phosFwhm_nm);
    o.phosRatio   = readNum(m_phosRatio, o.phosRatio);
    o.rPeak_nm = readNum(m_rPeak, o.rPeak_nm);
    o.rFwhm_nm = readNum(m_rFwhm, o.rFwhm_nm);
    o.rRatio   = readNum(m_rRatio, o.rRatio);
    o.gPeak_nm = readNum(m_gPeak, o.gPeak_nm);
    o.gFwhm_nm = readNum(m_gFwhm, o.gFwhm_nm);
    o.gRatio   = readNum(m_gRatio, o.gRatio);
    o.bPeak_nm = readNum(m_bPeak, o.bPeak_nm);
    o.bFwhm_nm = readNum(m_bFwhm, o.bFwhm_nm);
    o.bRatio   = readNum(m_bRatio, o.bRatio);
    o.blackbody_K = readNum(m_blackbody, o.blackbody_K);
    o.monoPeak_nm = readNum(m_monoPeak, o.monoPeak_nm);
    o.monoFwhm_nm = readNum(m_monoFwhm, o.monoFwhm_nm);

    o.cctTarget_K = readNum(m_cctTarget, o.cctTarget_K);
    o.cctTol_K    = readNum(m_cctTol, o.cctTol_K);
    o.duvTol      = readNum(m_duvTol, o.duvTol);

    o.reflFocal_mm  = readNum(m_reflF, o.reflFocal_mm);
    o.reflRadius_mm = readNum(m_reflR, o.reflRadius_mm);
    o.reflReflect   = readNum(m_reflRho, o.reflReflect);
    o.diffZ_mm      = readNum(m_diffZ, o.diffZ_mm);
    o.diffRadius_mm = readNum(m_diffR, o.diffRadius_mm);
    o.diffTrans     = readNum(m_diffTau, o.diffTrans);
    o.abgA          = readNum(m_abgA, o.abgA);
    o.abgB          = readNum(m_abgB, o.abgB);
    o.abgG          = readNum(m_abgG, o.abgG);
    o.targetDist_mm = readNum(m_tgtD, o.targetDist_mm);
    o.targetHalf_mm = readNum(m_tgtW, o.targetHalf_mm);
    o.chipSize_mm   = readNum(m_chip, o.chipSize_mm);

    double *const lens[4] = { &o.tirIndex, &o.tirCavityR_mm, &o.tirCavityH_mm,
                              &o.tirBaseR_mm };
    for (int i = 0; i < 4; ++i) *lens[i] = readNum(m_lensEd[i], *lens[i]);
    double leds = o.lgLeds;
    double *const guide[10] = { &o.lgIndex, &o.lgLength_mm, &o.lgWidth_mm, &o.lgThick_mm,
                                &leds, &o.lgGap_mm, &o.lgDotStart, &o.lgDotEnd,
                                &o.lgDotRefl, &o.lgSheetRefl };
    for (int i = 0; i < 10; ++i) *guide[i] = readNum(m_guideEd[i], *guide[i]);
    o.lgLeds = int(qBound(0.0, leds, 10000.0));
    double *const layer[7] = { &o.phLayerIndex, &o.phThick_mm, &o.phScatter_mm, &o.phAniso,
                               &o.phAbsorb_mm, &o.phYield, &o.phFloorRefl };
    for (int i = 0; i < 7; ++i) *layer[i] = readNum(m_layerEd[i], *layer[i]);

    m_p->touch();
}

void IlluminationTab::refresh()
{
    m_updating = true;
    const IlluminationOpts &o = m_p->illumination();

    setSeg(m_app, o.app);
    setSeg(m_srcModel, o.srcModel);
    m_rayFile->setText(o.rayFile);
    m_bsdfFile->setText(o.bsdfFile);
    m_spectrum->setCurrentIndex(qBound(0, o.spectrum, 3));
    m_flux->setText(fmt(o.flux_lm, 1));
    m_rays->setText(QString::number(o.rays, 'g', 9));

    m_reflector->setChecked(o.reflector);
    m_tirLens->setChecked(o.tirLens);
    m_diffuser->setChecked(o.diffuser);
    m_lightGuide->setChecked(o.lightGuide);
    m_phosphor->setChecked(o.phosphor);
    setSeg(m_surface, o.surface);

    m_bluePeak->setText(fmt(o.bluePeak_nm, 1));
    m_blueFwhm->setText(fmt(o.blueFwhm_nm, 1));
    m_phosPeak->setText(fmt(o.phosPeak_nm, 1));
    m_phosFwhm->setText(fmt(o.phosFwhm_nm, 1));
    m_phosRatio->setText(fmt(o.phosRatio, 3));
    m_rPeak->setText(fmt(o.rPeak_nm, 1));
    m_rFwhm->setText(fmt(o.rFwhm_nm, 1));
    m_rRatio->setText(fmt(o.rRatio, 3));
    m_gPeak->setText(fmt(o.gPeak_nm, 1));
    m_gFwhm->setText(fmt(o.gFwhm_nm, 1));
    m_gRatio->setText(fmt(o.gRatio, 3));
    m_bPeak->setText(fmt(o.bPeak_nm, 1));
    m_bFwhm->setText(fmt(o.bFwhm_nm, 1));
    m_bRatio->setText(fmt(o.bRatio, 3));
    m_blackbody->setText(fmt(o.blackbody_K, 1));
    m_monoPeak->setText(fmt(o.monoPeak_nm, 1));
    m_monoFwhm->setText(fmt(o.monoFwhm_nm, 2));

    m_cctTarget->setText(fmt(o.cctTarget_K, 1));
    m_cctTol->setText(fmt(o.cctTol_K, 1));
    m_duvTol->setText(fmt(o.duvTol, 4));

    m_reflF->setText(fmt(o.reflFocal_mm, 2));
    m_reflR->setText(fmt(o.reflRadius_mm, 2));
    m_reflRho->setText(fmt(o.reflReflect, 3));
    m_diffZ->setText(fmt(o.diffZ_mm, 2));
    m_diffR->setText(fmt(o.diffRadius_mm, 2));
    m_diffTau->setText(fmt(o.diffTrans, 3));
    m_abgA->setText(QString::number(o.abgA, 'g', 4));
    m_abgB->setText(QString::number(o.abgB, 'g', 4));
    m_abgG->setText(fmt(o.abgG, 2));
    m_tgtD->setText(fmt(o.targetDist_mm, 1));
    m_tgtW->setText(fmt(o.targetHalf_mm, 1));
    m_chip->setText(fmt(o.chipSize_mm, 3));

    const double lens[4] = { o.tirIndex, o.tirCavityR_mm, o.tirCavityH_mm, o.tirBaseR_mm };
    for (int i = 0; i < 4; ++i) m_lensEd[i]->setText(QString::number(lens[i], 'g', 10));
    const double guide[10] = { o.lgIndex, o.lgLength_mm, o.lgWidth_mm, o.lgThick_mm,
                               double(o.lgLeds), o.lgGap_mm, o.lgDotStart, o.lgDotEnd,
                               o.lgDotRefl, o.lgSheetRefl };
    for (int i = 0; i < 10; ++i) m_guideEd[i]->setText(QString::number(guide[i], 'g', 10));
    const double layer[7] = { o.phLayerIndex, o.phThick_mm, o.phScatter_mm, o.phAniso,
                              o.phAbsorb_mm, o.phYield, o.phFloorRefl };
    for (int i = 0; i < 7; ++i) m_layerEd[i]->setText(QString::number(layer[i], 'g', 10));

    m_updating = false;
    updateSpectrumPage();
    recompute();
}

void IlluminationTab::onEdited()
{
    if (m_updating) return;
    apply();
    recompute();
}

void IlluminationTab::updateSpectrumPage()
{
    m_spectrumStack->setCurrentIndex(qBound(0, m_spectrum->currentIndex(), 3));
}

// IlluminationOpts → 非順次レイトレースの系。写像そのものは光タブと共有
// (core/IlluminationScene) で、ここは**理由の識別子をこのタブの文言へ
// 割り当てるだけ**にする (絶対規則 5: 計算しない理由をそのまま出す)。
static const char *buildTraceScene(const IlluminationOpts &o,
                                   ofd::illum::Scene *sc, long long *nRays)
{
    const char *b = ofd::illum::sceneFromOpts(o, sc, nRays);
    if (b == nullptr) return nullptr;
    if (std::strcmp(b, "raydata") == 0) return "ilm_no_raydata";
    if (std::strcmp(b, "raystart") == 0) return "ilm_no_raystart";
    if (std::strcmp(b, "phosphor_ray") == 0) return "ilm_no_phosray";
    if (std::strcmp(b, "bsdf") == 0)    return "ilm_no_bsdf";
    if (std::strcmp(b, "phosphor_led") == 0) return "ilm_no_elem";
    if (std::strcmp(b, "phosphor") == 0) return "ilm_no_layer";
    if (std::strcmp(b, "rays") == 0)    return "ilm_no_rays";
    if (std::strcmp(b, "flux") == 0)    return "ilm_no_flux";
    if (std::strcmp(b, "focal") == 0)   return "ilm_no_focal";
    if (std::strcmp(b, "radius") == 0)  return "ilm_no_radius";
    if (std::strcmp(b, "lens") == 0)    return "ilm_no_lens";
    if (std::strcmp(b, "guide") == 0)   return "ilm_no_guide";
    if (std::strcmp(b, "overlap") == 0) return "ilm_no_overlap";
    return "ilm_no_target";
}

// スペクトルモデル → 測色量、レイトレース → 配光量。
// 分光反射率データ・輝度分布が要る量は「—」のまま (絶対規則 5)。
void IlluminationTab::recompute()
{
    const IlluminationOpts &o = m_p->illumination();
    const optics::SourceColor c = optics::evaluateSource(o);

    m_lensRow->setEnabled(o.tirLens);
    for (QWidget *w : m_guideRow) w->setEnabled(o.lightGuide);
    const illum::TirLensShape shape({ true, o.tirIndex, o.tirCavityR_mm, o.tirCavityH_mm,
                                      o.tirBaseR_mm });
    m_lensOut->setVisible(o.tirLens);
    m_lensOut->setText(!shape.valid() ? I18n::tr("ilm_no_lens")
        : I18n::tr("ilm_tr_lens_out").arg(fmt(2.0 * shape.aperture_mm(), 2),
              fmt(shape.height_mm(), 2), fmt(shape.edgeAngle_rad() * 180.0 / M_PI, 1)));

    m_bsdfRow->setEnabled(o.surface == 2);
    m_bsdfInfo->setVisible(o.surface == 2);
    if (o.surface == 2) {
        QString err, t;
        if (const illum::MeasuredBsdfPtr b = BsdfCsv::cached(o.bsdfFile, &err)) {
            double lo = b->integral(0), hi = lo;
            const std::vector<double> &ti = b->incidence_deg();
            for (size_t j = 1; j < ti.size(); ++j) {
                lo = std::min(lo, b->integral(j));
                hi = std::max(hi, b->integral(j));
            }
            t = I18n::tr("ilm_bsdf_info").arg(int(ti.size()))
                    .arg(fmt(ti.front(), 1), fmt(ti.back(), 1), fmt(lo, 3), fmt(hi, 3));
            if (hi > 1.02) t += I18n::tr("ilm_bsdf_over");
        } else if (!o.bsdfFile.isEmpty()) {
            t = I18n::tr("ilm_ray_err").arg(err);
        }
        if (!t.isEmpty()) t += QLatin1Char('\n');
        m_bsdfInfo->setText(t + QStringLiteral("▸ ") + I18n::tr("ilm_bsdf_format"));
    }
    m_rayInfo->setVisible(o.srcModel == 1);
    if (o.srcModel == 1) {
        RayFileInfo fi;
        QString err;
        if (const illum::RaySetPtr set = RayFileIO::cached(o.rayFile, &fi, &err)) {
            QString t = I18n::tr("ilm_ray_info").arg(fi.raysInFile)
                .arg(fmt(set->radius, 3), fmt(set->zMin, 3), fmt(set->zMax, 3));
            if (fi.raysInFile > RayFileIO::kMaxRays)
                t += QLatin1Char(' ') + I18n::tr("ilm_ray_thin").arg(set->rays.size());
            if (fi.lumens)
                t += QLatin1Char(' ') + I18n::tr("ilm_ray_flux").arg(fmt(fi.totalFlux, 1));
            const auto cct = colorimetry::correlatedColorTemperature(
                colorimetry::chromaticity(set->color));
            if (cct.valid)
                t += QLatin1Char(' ') + I18n::tr("ilm_ray_color")
                                            .arg(fmt(cct.cct_K, 0), fmt(cct.duv, 4));
            if (!fi.description.isEmpty()) t += QStringLiteral("\n「%1」").arg(fi.description);
            m_rayInfo->setText(t);
        } else {
            m_rayInfo->setText(I18n::tr("ilm_ray_err").arg(err));
        }
    }
    for (QWidget *w : m_layerRow) w->setEnabled(o.phosphor);
    m_layerOut->setVisible(o.phosphor);
    m_layerCopy->setEnabled(o.phosphor && o.spectrum == 0);
    if (o.phosphor) {
        const illum::PhosphorEmission e = illum::phosphorFromOpts(o);
        if (e.valid) {
            // 正面と斜め: sin²θ が 1/4 以下と 3/4 以上
            colorimetry::XYZ front, side;
            const int n = illum::PhosphorEmission::kBins / 4;
            for (int k = 0; k < n; ++k) {
                const colorimetry::XYZ a = e.xyz(k), b = e.xyz(4 * n - 1 - k);
                front.X += a.X; front.Y += a.Y; front.Z += a.Z;
                side.X += b.X; side.Y += b.Y; side.Z += b.Z;
            }
            const auto cct = colorimetry::correlatedColorTemperature(
                colorimetry::chromaticity(e.xyz()));
            m_layerOut->setText(I18n::tr("ilm_ly_out")
                .arg(fmt(100.0 * e.blue, 1), fmt(100.0 * e.converted, 1),
                     fmt(100.0 * e.heat, 1), fmt(100.0 * (e.floorLoss + e.trapped), 1),
                     fmt(e.peakRatio(), 3),
                     cct.valid ? I18n::tr("ilm_ly_cct").arg(fmt(cct.cct_K, 0), fmt(cct.duv, 4))
                               : I18n::tr("ilm_ly_nocct"),
                     fmt(colorimetry::deltaUV(colorimetry::chromaticity(front),
                                              colorimetry::chromaticity(side)), 4))
                + QLatin1Char('\n') + I18n::tr("ilm_ly_note"));
        } else {
            m_layerOut->setText(I18n::tr(o.spectrum == 0 ? "ilm_no_layer" : "ilm_no_elem"));
        }
    }

    QVector<PhotoOut> rows;
    PhotoOut spread = uncomputed(I18n::tr("ilm_m_uvspread"), I18n::tr("ilm_b_needwl"));

    // 入力値であることを明示した光源光束 (系の全光束ではない)
    rows.push_back(computed(I18n::tr("ilm_m_srcflux"),
                            fmt(o.flux_lm, 1) + QString::fromUtf8(" lm"),
                            I18n::tr("ilm_b_input")));

    if (c.valid) {
        // CCT: 目標との突き合わせ (判定バッジは計算値に対してのみ出す)
        if (c.cct.valid) {
            PhotoOut cct;
            cct.item = I18n::tr("ilm_m_cct");
            cct.value = fmt(c.cct.cct_K, 0) + QString::fromUtf8(" K");
            cct.target = fmt(o.cctTarget_K, 0) + QString::fromUtf8(" ± ")
                       + fmt(o.cctTol_K, 0) + QString::fromUtf8(" K");
            const bool ok = std::fabs(c.cct.cct_K - o.cctTarget_K) <= o.cctTol_K;
            cct.kind = ok ? "ok" : "warn";
            cct.judge = I18n::tr(ok ? "ilm_pass" : "ilm_fail");
            cct.basis = I18n::tr("ilm_b_cct");
            rows.push_back(cct);

            PhotoOut duv;
            duv.item = I18n::tr("ilm_m_duv");
            duv.value = QString::number(c.cct.duv, 'f', 5);
            duv.target = QString::fromUtf8("|Duv| ≤ ") + fmt(o.duvTol, 4);
            const bool dok = std::fabs(c.cct.duv) <= o.duvTol;
            duv.kind = dok ? "ok" : "warn";
            duv.judge = I18n::tr(dok ? "ilm_pass" : "ilm_fail");
            duv.basis = I18n::tr("ilm_b_cct");
            rows.push_back(duv);
        } else {
            rows.push_back(uncomputed(I18n::tr("ilm_m_cct"),
                                      I18n::tr("ilm_cct_undef")));
            rows.push_back(uncomputed(I18n::tr("ilm_m_duv"),
                                      I18n::tr("ilm_cct_undef")));
        }

        rows.push_back(computed(I18n::tr("ilm_m_xy"),
                                fmt(c.chrom.x, 4) + QString::fromUtf8(", ")
                                    + fmt(c.chrom.y, 4),
                                I18n::tr("ilm_b_cie")));
        rows.push_back(computed(I18n::tr("ilm_m_uv"),
                                fmt(c.chrom.up, 4) + QString::fromUtf8(", ")
                                    + fmt(c.chrom.vp, 4),
                                I18n::tr("ilm_b_cie")));
        rows.push_back(computed(I18n::tr("ilm_m_ler"),
                                fmt(c.efficacy_lm_W, 1)
                                    + QString::fromUtf8(" lm/W"),
                                I18n::tr("ilm_b_ler")));
        rows.push_back(computed(I18n::tr("ilm_m_peak"),
                                fmt(c.peak_nm, 1) + QString::fromUtf8(" nm"),
                                I18n::tr("ilm_b_cie")));
    } else {
        for (const char *key : { "ilm_m_cct", "ilm_m_duv", "ilm_m_xy",
                                 "ilm_m_uv", "ilm_m_ler", "ilm_m_peak" })
            rows.push_back(uncomputed(I18n::tr(key), I18n::tr("ilm_b_cie")));
    }

    // 分光反射率の数表が要る演色性指標 (未実装)
    rows.push_back(uncomputed(I18n::tr("ilm_m_ra"), I18n::tr("ilm_b_needtcs")));
    rows.push_back(uncomputed(I18n::tr("ilm_m_tm30"), I18n::tr("ilm_b_needtm30")));

    // ── 配光量 = 非順次レイトレース (optics/IlluminationTrace) の実計算 ────
    illum::Scene scene;
    long long nRays = 0;
    if (const char *why = buildTraceScene(o, &scene, &nRays)) {
        for (const char *key : { "ilm_m_flux", "ilm_m_eff", "ilm_m_beam",
                                 "ilm_m_unif", "ilm_m_iaxis", "ilm_m_ecenter" })
            rows.push_back(uncomputed(I18n::tr(key), I18n::tr(why)));
    } else {
        const illum::Result t = illum::trace(scene, nRays);
        const QString basis = I18n::tr("ilm_b_ray").arg(nRays);
        if (!o.lightGuide && t.colorInside.valid && t.colorOutside.valid)
            spread = computed(I18n::tr("ilm_m_uvspread"),
                              fmt(colorimetry::deltaUV(t.colorInside, t.colorOutside), 4),
                              I18n::tr("ilm_b_uvspread"));
        rows.push_back(computed(I18n::tr("ilm_m_flux"),
                                fmt(t.fluxOut_lm, 1) + QString::fromUtf8(" lm"),
                                basis));
        rows.push_back(computed(I18n::tr("ilm_m_eff"),
                                fmt(100.0 * t.efficiency, 1)
                                    + QString::fromUtf8(" %"),
                                basis));
        if (o.lightGuide) {
            rows.push_back(uncomputed(I18n::tr("ilm_m_beam"), I18n::tr("ilm_no_axis")));
            rows.push_back(computed(I18n::tr("ilm_m_guide"),
                                    fmt(t.guideFlux_lm[illum::GuideTop], 1)
                                        + QString::fromUtf8(" lm"),
                                    I18n::tr("ilm_guide_leak")
                                        .arg(fmt(t.guideFlux_lm[illum::GuideFar], 1),
                                             fmt(t.fluxAbsorbed_lm, 1))));
            const auto e = std::minmax_element(t.guideExitance_lm_m2.begin(),
                                               t.guideExitance_lm_m2.end());
            // 帯あたり 400 本 (統計誤差 5 %) に満たなければ出さない
            if (*std::min_element(t.guideRays.begin(), t.guideRays.end()) >= 400)
                rows.push_back(computed(I18n::tr("ilm_m_guideunif"),
                                        fmt(*e.first / *e.second, 3),
                                        I18n::tr("ilm_guide_note")
                                            .arg(illum::Result::kGuideBins)
                                            .arg(fmt(*e.first, 0), fmt(*e.second, 0))));
            else
                rows.push_back(uncomputed(I18n::tr("ilm_m_guideunif"),
                                          I18n::tr("ilm_b_ray_stat")));
        } else if (t.beamValid)
            rows.push_back(computed(I18n::tr("ilm_m_beam"),
                                    fmt(t.beamAngleFwhm_deg, 1)
                                        + QString::fromUtf8(" °"),
                                    basis));
        else
            rows.push_back(uncomputed(I18n::tr("ilm_m_beam"),
                                      I18n::tr("ilm_b_ray_beam")));
        if (t.uniformityValid)
            rows.push_back(computed(I18n::tr("ilm_m_unif"),
                                    fmt(t.uniformityMinAvg, 3), basis));
        else
            rows.push_back(uncomputed(I18n::tr("ilm_m_unif"),
                                      I18n::tr("ilm_b_ray_stat")));
        rows.push_back(computed(I18n::tr("ilm_m_iaxis"),
                                fmt(t.axialIntensity_cd, 1)
                                    + QString::fromUtf8(" cd"),
                                basis));
        rows.push_back(computed(I18n::tr("ilm_m_ecenter"),
                                fmt(t.illumCenter_lx, 1)
                                    + QString::fromUtf8(" lx"),
                                basis));
    }
    // UGR は輝度分布が要る (未実装)
    rows.push_back(spread);
    rows.push_back(uncomputed(I18n::tr("ilm_m_ugr"), I18n::tr("ilm_b_needugr")));

    m_photoTable->clearContents();
    m_photoTable->setRowCount(rows.size());
    for (int r = 0; r < rows.size(); ++r) {
        const PhotoOut &p = rows[r];
        m_photoTable->setItem(r, 0, textItem(p.item));
        m_photoTable->setItem(r, 1, numItem(p.value));
        m_photoTable->setItem(r, 2, numItem(p.target));
        m_photoTable->setCellWidget(r, 3, badgeCell(p.judge, p.kind));
        m_photoTable->setItem(r, 4, textItem(p.basis));
        // 「根拠」列は左パネルが狭いと隠れるので、行全体のツールチップにも出す
        for (int c = 0; c < 5; ++c)
            if (auto *it = m_photoTable->item(r, c)) it->setToolTip(p.basis);
    }
}

// ── 追跡 / 作図 / 書出 ─────────────────────────────────────────────────────

bool IlluminationTab::traceNow(illum::Result *out, long long *rays) const
{
    illum::Scene scene;
    long long n = 0;
    if (buildTraceScene(m_p->illumination(), &scene, &n) != nullptr) return false;
    const illum::Result r = illum::trace(scene, n);
    if (!r.valid) return false;
    if (out) *out = r;
    if (rays) *rays = n;
    return true;
}

void IlluminationTab::showPolarPlot()
{
    if (m_p->illumination().lightGuide) {
        QMessageBox::information(this, I18n::tr("ilm_dlg_polar"), I18n::tr("ilm_no_axis_dlg"));
        return;
    }
    illum::Result r;
    long long rays = 0;
    if (!traceNow(&r, &rays)) {
        QMessageBox::information(this, I18n::tr("ilm_dlg_polar"),
                                 I18n::tr("ilm_need_trace"));
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(I18n::tr("ilm_dlg_polar"));
    auto *v = new QVBoxLayout(&dlg);

    auto *plot = new PolarPlot(&dlg);
    QVector<double> vals;
    vals.reserve(static_cast<int>(r.intensity_cd.size()));
    for (double c : r.intensity_cd) vals.push_back(c);
    plot->setData(vals, I18n::tr("ilm_polar_unit"));
    plot->setTitle(I18n::tr("ilm_dlg_polar"));
    plot->setMinimumSize(460, 420);
    v->addWidget(plot, 1);

    const QString beam = r.beamValid
        ? fmt(r.beamAngleFwhm_deg, 1) + QString::fromUtf8("°")
        : I18n::tr("ilm_dash");
    v->addWidget(noteLabel(I18n::tr("ilm_dlg_note")
                               .arg(QString::number(rays), beam), &dlg));

    auto *bb = new QDialogButtonBox(QDialogButtonBox::Close, &dlg);
    bb->button(QDialogButtonBox::Close)->setText(I18n::tr("ilm_dlg_close"));
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    v->addWidget(bb);
    dlg.resize(560, 560);
    dlg.exec();
}

void IlluminationTab::showIlluminanceMap()
{
    illum::Result r;
    long long rays = 0;
    if (!traceNow(&r, &rays) || r.cells <= 0 || !(r.illumMax_lx > 0.0)) {
        QMessageBox::information(this, I18n::tr("ilm_dlg_illum"),
                                 I18n::tr("ilm_need_trace"));
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(I18n::tr("ilm_dlg_illum"));
    auto *v = new QVBoxLayout(&dlg);

    auto *map = new FieldHeatmap(&dlg);
    // FieldHeatmap は 0..1 正規化を受けるので最大値で割り、実スケールは
    // カラーバーの凡例に出す (正規化した数字だけを見せない)
    QVector<double> cells;
    cells.reserve(r.cells * r.cells);
    for (double e : r.illuminance_lx) cells.push_back(e / r.illumMax_lx);
    map->setData(cells, r.cells, r.cells);
    map->setTitle(I18n::tr("ilm_dlg_illum"));
    map->setLegend(I18n::tr("ilm_illum_q"), I18n::tr("ilm_illum_unit"),
                   fmt(r.illumMax_lx, 1));
    map->setMinimumSize(460, 420);
    v->addWidget(map, 1);

    const IlluminationOpts &o = m_p->illumination();
    const QString unif = r.uniformityValid ? fmt(r.uniformityMinAvg, 3)
                                           : I18n::tr("ilm_dash");
    v->addWidget(noteLabel(I18n::tr("ilm_dlg_inote")
                               .arg(fmt(o.targetDist_mm, 1),
                                    fmt(o.targetHalf_mm, 1),
                                    QString::number(r.cells),
                                    fmt(r.illumMax_lx, 1),
                                    fmt(r.illumAvg_lx, 1), unif), &dlg));

    auto *bb = new QDialogButtonBox(QDialogButtonBox::Close, &dlg);
    bb->button(QDialogButtonBox::Close)->setText(I18n::tr("ilm_dlg_close"));
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    v->addWidget(bb);
    dlg.resize(560, 560);
    dlg.exec();
}

void IlluminationTab::exportIes()
{
    if (m_p->illumination().lightGuide) {
        QMessageBox::information(this, I18n::tr("ilm_ies_title"), I18n::tr("ilm_no_axis_dlg"));
        return;
    }
    illum::Result r;
    long long rays = 0;
    if (!traceNow(&r, &rays)) {
        QMessageBox::information(this, I18n::tr("ilm_ies_title"),
                                 I18n::tr("ilm_need_trace"));
        return;
    }
    const QString path = QFileDialog::getSaveFileName(
        this, I18n::tr("ilm_ies_title"), QStringLiteral("luminaire.ies"),
        I18n::tr("ilm_ies_filter"));
    if (path.isEmpty()) return;

    PhotometricData d = PhotometricIO::fromTrace(r, m_p->illumination().flux_lm);
    d.manufacturer = QStringLiteral("OpenFDTD-X");
    d.luminaire = I18n::tr("ilm_title");
    d.issueDate = QDate::currentDate().toString(Qt::ISODate);

    QString err;
    if (!PhotometricIO::writeIes(path, d, &err)) {
        QMessageBox::warning(this, I18n::tr("ilm_ies_title"),
                             I18n::tr("ilm_ies_ng").arg(err));
        return;
    }
    QMessageBox::information(
        this, I18n::tr("ilm_ies_title"),
        I18n::tr("ilm_ies_ok").arg(path, fmt(r.fluxIn_lm, 1),
                                   fmt(PhotometricIO::integratedFlux(d), 1),
                                   fmt(r.efficiency, 4)));
}

void IlluminationTab::exportLdt()
{
    if (m_p->illumination().lightGuide) {
        QMessageBox::information(this, I18n::tr("ilm_ldt_title"), I18n::tr("ilm_no_axis_dlg"));
        return;
    }
    illum::Result r;
    long long rays = 0;
    if (!traceNow(&r, &rays)) {
        QMessageBox::information(this, I18n::tr("ilm_ldt_title"),
                                 I18n::tr("ilm_need_trace"));
        return;
    }
    const QString path = QFileDialog::getSaveFileName(
        this, I18n::tr("ilm_ldt_title"), QStringLiteral("luminaire.ldt"),
        I18n::tr("ilm_ldt_filter"));
    if (path.isEmpty()) return;

    PhotometricData d = PhotometricIO::fromTrace(r, m_p->illumination().flux_lm);
    d.manufacturer = QStringLiteral("OpenFDTD-X");
    d.luminaire = I18n::tr("ilm_title");
    d.issueDate = QDate::currentDate().toString(Qt::ISODate);
    // EULUMDAT に注記欄は無く、測定報告番号の欄も 78 字で切れる。
    // 追跡結果の [MORE] をそのまま入れると文の途中で切れるので、
    // 「測定ではない」ことがその字数で必ず残る短い文にする
    d.test = QStringLiteral("OpenFDTD-X ray trace, %1 rays (not a measurement)")
                 .arg(r.rays);

    QString err;
    if (!PhotometricIO::writeLdt(path, d, &err)) {
        QMessageBox::warning(this, I18n::tr("ilm_ldt_title"),
                             I18n::tr("ilm_ies_ng").arg(err));
        return;
    }
    // 案内には「読む側が何を掛けるか」を必ず書く (cd/1000lm は絶対値ではない)
    const double flux = PhotometricIO::integratedFlux(d);
    const double ref  = d.lamps * d.lumensPerLamp;
    QMessageBox::information(
        this, I18n::tr("ilm_ldt_title"),
        I18n::tr("ilm_ldt_ok").arg(path, fmt(ref, 1), fmt(flux, 1),
                                   fmt(ref > 0.0 ? 100.0 * flux / ref : 0.0, 1),
                                   fmt(flux > 0.0
                                           ? 100.0 * PhotometricIO::partialFlux(d, 0.0, 90.0) / flux
                                           : 0.0, 1)));
}
