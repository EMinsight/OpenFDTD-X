// SoundproofTab.cpp
#include "SoundproofTab.h"
#include "ImpactRatingPanel.h"
#include "SavedInputs.h"
#include "../core/FlankingTransmission.h"
#include "../core/ImpactSound.h"
#include "../core/Project.h"
#include "../widgets/MiniPlot.h"
#include "../widgets/SectionBox.h"
#include "../widgets/TabReport.h"
#include "../I18n.h"
#include "TabHelpers.h"

#include "../core/RoomAcoustics.h"
#include "../acoustics/core/FacadeNoise.h"
#include "../acoustics/core/SoundInsulation.h"
#include "../acoustics/core/SpeechPrivacy.h"
#include "../io/DxfOutline.h"
#include "../MainWindow.h"   // automation() — 自動実行でモーダルを出さない

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QFileDialog>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonObject>
#include <QMenu>
#include <QFileInfo>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

using namespace ofd;
namespace ins = ofd::acoustics::insulation;

// ── タブ専用語彙 (file-local 登録, 接頭辞 sp_) ──────────────────────────────
namespace {
const bool s_i18n = [] {
    using ofd::I18n;
    // タブ名 (MainWindow 配線用)
    I18n::reg("t_soundproof", "🔇 防音設計", "🔇 Soundproofing");
    // シナリオ選択
    I18n::reg("sp_scenario_section", "解析シナリオ", "Scenario");
    I18n::reg("sp_scenario_hint",
              "評価したい防音シナリオを選択 — 下に表示される設定ページが切り替わります。",
              "Choose the soundproofing scenario — this switches the settings "
              "page shown below.");
    I18n::reg("sp_sc_partition", "間仕切壁", "Partition (airborne)");
    I18n::reg("sp_sc_partition_d",
              "オフィス・住居の隣室間の遮音。STC / Rw を評価。",
              "Room-to-room insulation in offices and dwellings. Rates STC / Rw.");
    I18n::reg("sp_sc_facade", "外壁・窓", "Facade wall && window");
    I18n::reg("sp_sc_facade_d",
              "道路・鉄道騒音の屋内侵入。交通騒音スペクトル C_tr 加算。",
              "Road/rail noise intrusion. Adds traffic spectrum C_tr.");
    I18n::reg("sp_sc_floor", "床衝撃音", "Floor impact");
    I18n::reg("sp_sc_floor_d",
              "上階の足音・物落下。タッピングマシンで Ln,w / IIC を測定。",
              "Footsteps and drops from above. Tapping machine gives Ln,w / IIC.");
    I18n::reg("sp_sc_flank", "側路伝搬", "Flanking transmission");
    I18n::reg("sp_sc_flank_d",
              "壁を回り込む音 (柱・床スラブ・天井裏)。実測値は直接透過のみより悪化。",
              "Sound bypassing the wall (columns, slabs, plenum). Field values "
              "are worse than direct-only.");
    I18n::reg("sp_sc_duct", "ダクト・配管音", "Duct && piping noise");
    I18n::reg("sp_sc_duct_d",
              "空調ダクト経由の音漏れ。減衰量・自己生成騒音を評価。",
              "Leakage via HVAC ducts. Rates attenuation and self-noise.");
    I18n::reg("sp_sc_machine", "設備機器囲い", "Machinery enclosure");
    I18n::reg("sp_sc_machine_d",
              "室外機・ポンプの遮音カバー設計。挿入損失 IL [dB]。",
              "Enclosure design for outdoor units and pumps. Insertion loss IL [dB].");
    I18n::reg("sp_sc_reverb", "室内残響対策", "Room reverberation");
    I18n::reg("sp_sc_reverb_d",
              "オフィス・体育館の吸音処理。RT60 を目標値に収める。",
              "Absorption treatment for offices and gyms. Brings RT60 to target.");
    I18n::reg("sp_sc_speech", "会話プライバシー", "Speech privacy");
    I18n::reg("sp_sc_speech_d",
              "執務空間の話し声漏れ。STI とスピーチプライバシーの等級。",
              "Speech leakage in workspaces. STI / Speech Privacy Class.");
    // 共通
    I18n::reg("sp_vol_fmt", "体積 %1 m³", "volume %1 m³");
    // 間仕切壁
    I18n::reg("sp_rooms_section", "送信室・受信室", "Source && receiving rooms");
    I18n::reg("sp_src_room", "送信室", "Source room");
    I18n::reg("sp_src_room_def", "6.0 × 4.5 × 2.7 m (会議室)",
              "6.0 × 4.5 × 2.7 m (meeting room)");
    I18n::reg("sp_rcv_room", "受信室", "Receiving room");
    I18n::reg("sp_rcv_room_def", "5.5 × 4.5 × 2.7 m (隣接会議室)",
              "5.5 × 4.5 × 2.7 m (adjacent meeting room)");
    I18n::reg("sp_rcv_rt", "受信室 残響時間 T", "Receiving room RT60 T");
    I18n::reg("sp_wall_area", "仕切壁面積 S", "Partition area S");
    I18n::reg("sp_build_section", "壁構造", "Partition build-up");
    I18n::reg("sp_build_hint",
              "層構造を上から順に。厚さ・密度・ヤング率 E・内部損失 η が R(f) の"
              "計算に入ります。\nE 欄が「—」の層は空隙 (空気層・充填吸音材) として"
              "扱い、葉 (パネル) を分離します。",
              "Layers top to bottom. Thickness, density, Young's modulus E and "
              "internal loss η feed the R(f) calculation.\nA layer whose E cell "
              "is \"—\" is treated as a cavity (air gap / porous fill) and "
              "separates the leaves.");
    I18n::reg("sp_h_material", "材質", "Material");
    I18n::reg("sp_h_thick", "厚さ [mm]", "Thickness [mm]");
    I18n::reg("sp_h_density", "密度 [kg/m³]", "Density [kg/m³]");
    I18n::reg("sp_h_surfdens", "面密度 [kg/m²]", "Surface density [kg/m²]");
    I18n::reg("sp_h_young", "E [GPa]", "E [GPa]");
    I18n::reg("sp_h_eta", "η (内部損失)", "η (internal loss)");
    I18n::reg("sp_gypsum", "石膏ボード GB-R", "Gypsum board GB-R");
    I18n::reg("sp_glasswool", "グラスウール 32K", "Glass wool 32K");
    I18n::reg("sp_airgap", "空気層", "Air gap");
    I18n::reg("sp_total", "合計", "Total");
    I18n::reg("sp_add_layer", "＋ 層を追加", "+ Add layer");
    I18n::reg("sp_add_layer_tip", "選んでいる層の下に入れます (選んでいなければ一番下)。"
              "入る値は代表値なので、使う材料に合わせて直してください。",
              "Inserted below the selected layer (at the bottom if none is selected). "
              "The values are typical ones; change them to match your material.");
    I18n::reg("sp_del_layer", "層を削除", "Delete layer");
    I18n::reg("sp_layer_up", "↑ 上へ", "↑ Up");
    I18n::reg("sp_layer_down", "↓ 下へ", "↓ Down");
    I18n::reg("sp_preset_btn", "📚 標準工法プリセット", "📚 Standard build presets");
    I18n::reg("sp_dxf_btn", "📁 .dxf 取込", "📁 Import .dxf");
    // .dxf 取込 — 閉じた LWPOLYLINE の囲む面積を仕切壁面積 S に入れる
    I18n::reg("sp_dxf_title", ".dxf から仕切壁面積を読む",
              "Read the partition area from a .dxf");
    I18n::reg("sp_dxf_filter", "AutoCAD DXF (*.dxf)", "AutoCAD DXF (*.dxf)");
    I18n::reg("sp_dxf_fail", "読めません: %1", "Cannot read: %1");
    I18n::reg("sp_dxf_noloop",
              "閉じた LWPOLYLINE がありません。読めたのは 線分 %1 本 / "
              "閉じていないポリライン %2 本 / 読まなかった実体 %3 個 です。"
              "面積は閉じたポリラインからしか求められません",
              "No closed LWPOLYLINE found. Read: %1 line segments, "
              "%2 open polylines, %3 entities not read. An area can only "
              "come from a closed polyline");
    I18n::reg("sp_dxf_unit_ask",
              "この図面には単位がありません ($INSUNITS なし)。"
              "図面の単位を選んでください",
              "This drawing carries no unit ($INSUNITS absent). "
              "Choose the unit of the drawing");
    I18n::reg("sp_dxf_pick",
              "使う輪郭を選んでください (仕切壁の外形)",
              "Choose the outline to use (the partition)");
    I18n::reg("sp_dxf_loop_item", "輪郭 %1: %2 m² (頂点 %3)",
              "Outline %1: %2 m2 (%3 vertices)");
    I18n::reg("sp_dxf_done",
              "仕切壁面積 S = %1 m² を入れました (%2 の図面 · 輪郭 %3/%4)",
              "Partition area S = %1 m2 applied (drawing in %2, "
              "outline %3 of %4)");
    I18n::reg("sp_dxf_arc",
              " · 円弧の頂点が %1 個あります。面積は円弧を直線で近似した値です",
              " · %1 vertices carry arcs; the area approximates them as "
              "straight segments");
    I18n::reg("sp_dxf_rest",
              " · 読まなかった実体 %1 個 / 線分 %2 本 (輪郭には使っていません)",
              " · %1 entities not read, %2 line segments (not used as outlines)");
    I18n::reg("sp_dxf_auto",
              "自動実行中は取込を行いません (単位と輪郭の選択に対話が要ります)",
              "Import is skipped in automated runs (choosing the unit and "
              "the outline needs a dialog)");
    I18n::reg("sp_dxf_zero",
              "選んだ輪郭の面積が 0 です (自己交差しているか、面積がありません)",
              "The chosen outline has zero area (it self-intersects or is "
              "degenerate)");
    I18n::reg("sp_rc", "コンクリート (RC)", "Concrete (RC)");
    I18n::reg("sp_alc", "ALC パネル", "ALC panel");
    I18n::reg("sp_steel", "鋼板", "Steel plate");
    I18n::reg("sp_ps_gb2gw",
              "乾式二重壁: 石膏ボード12.5×2 + GW50 + 石膏ボード12.5×2 (Rw≈50)",
              "Drywall double leaf: gypsum 12.5×2 + GW50 + gypsum 12.5×2 "
              "(Rw≈50)");
    I18n::reg("sp_ps_gb1",
              "軽鉄間仕切 (最小構成): 石膏ボード12.5 + 空気層65 + 石膏ボード12.5 "
              "(Rw≈33)",
              "Steel-stud partition (minimal): gypsum 12.5 + air 65 + "
              "gypsum 12.5 (Rw≈33)");
    I18n::reg("sp_ps_rc150", "RC 造壁 150mm (Rw≈53)", "RC wall 150 mm (Rw≈53)");
    I18n::reg("sp_ps_rc200", "RC 造壁 200mm (Rw≈56)", "RC wall 200 mm (Rw≈56)");
    I18n::reg("sp_ps_alc100", "ALC パネル 100mm 素板 (Rw≈40)",
              "Bare ALC panel 100 mm (Rw≈40)");
    I18n::reg("sp_rw_ref_fmt", "参考: 同種構造の公表値 Rw ≈ %1 dB",
              "Reference: published Rw ≈ %1 dB for this build-up");
    I18n::reg("sp_rw_ref_none", "参考値: — (プリセット未選択)",
              "Reference: — (no preset selected)");
    I18n::reg("sp_detail_section", "ディテール", "Construction details");
    I18n::reg("sp_det_double", "二重壁構造 (空気層で葉が分離 = 構造的結合なし)",
              "Double-leaf (leaves separated by the cavity, no rigid ties)");
    I18n::reg("sp_det_damp", "制振材塗布 (内側)", "Damping compound (inner side)");
    I18n::reg("sp_det_resil", "弾性支持 (防振金具)",
              "Resilient channel mounting");
    I18n::reg("sp_det_seal", "気密処理 (シーリング・隙間ゼロ)",
              "Airtight sealing (zero gaps)");
    I18n::reg("sp_det_seal_note", "隙間が壁の面積の 1 % あると、R は 20 dB で頭打ち",
              "a gap of 1% of the wall area limits R to 20 dB");
    I18n::reg("sp_det_gap", "隙間の面積 (気密処理なしのとき)", "Area of the gaps (without sealing)");
    I18n::reg("sp_det_door", "扉の面積 (0 = 扉なし)", "Door area (0 = no door)");
    I18n::reg("sp_det_door_mass", "扉の面密度", "Surface mass of the door");
    I18n::reg("sp_weak_need_gap", "R(f) 未計算 — 隙間の面積を 0 以上の数で入れてください。",
              "R(f) not computed — enter the gap area as a number of 0 or more.");
    I18n::reg("sp_weak_need_door", "R(f) 未計算 — 扉の面積 (0 以上) と、扉があるときは面密度を入れてください。",
              "R(f) not computed — enter the door area (0 or more) and, with a door, its surface mass.");
    I18n::reg("sp_weak_need_area", "R(f) 未計算 — 扉と隙間があるときは、それより大きい壁の面積が要ります。",
              "R(f) not computed — with a door or gaps, the wall area must be given and be larger than both together.");
    I18n::reg("sp_weak_fmt", "扉 %1 m² と隙間 %2 cm² を含めた値です。壁だけなら Rw = %3 dB (図の破線)。",
              "Includes a door of %1 m² and gaps of %2 cm². The wall alone gives Rw = %3 dB (dashed line).");
    I18n::reg("sp_det_outlet", "コンセント・開口部の遮音処理",
              "Treat outlets and openings");
    I18n::reg("sp_det_frame", "柱・梁(剛接合)", "Columns/beams (rigid joint)");
    I18n::reg("sp_det_yes", "あり", "Present");
    I18n::reg("sp_det_frame_note", "側路伝搬の主因", "main cause of flanking");
    I18n::reg("sp_det_wired_note",
              "R(f) の計算に反映されるのは「二重壁構造」(OFF = 空隙をまたぐ構造的結合ありとみなし、全層を合計面密度の"
              "単一壁として扱う)、「気密処理」と隙間、扉です。扉と隙間は壁の面積の一部とし、面積で重み付けして"
              "合成します。隙間は音がそのまま通る (τ = 1) とし、扉は面密度だけで決まる質量則です (扉の周りのすき間は"
              "隙間の面積に入れてください)。他の項目は計算に反映されません。",
              "The R(f) calculation uses \"Double-leaf\" (OFF = rigid "
              "ties across the cavity, so the whole stack is treated as one "
              "leaf of the combined surface mass), the sealing with its gaps, and the door. Door and gaps are part of the "
              "wall area and are combined with it by area. Gaps let all sound through (τ = 1); the door follows the mass law "
              "for its surface mass (put the clearance around it into the gap area). The other items are not "
              "used in the calculation.");
    I18n::reg("sp_tl_section", "音響透過損失 R(f)",
              "Sound transmission loss R(f)");
    I18n::reg("sp_tl_none",
              "R(f) 未計算 — 層構成 (厚さ・密度) を入力してください。",
              "R(f) not computed — enter the layer build-up (thickness, "
              "density).");
    I18n::reg("sp_tl_model_single",
              "モデル: 単一壁 — 場入射質量則 + コインシデンス (Sharp 1973)。"
              "面密度 %1 kg/m²、限界周波数 fc = %2 Hz、η_tot(500Hz) = %3。",
              "Model: single leaf — field-incidence mass law + coincidence "
              "(Sharp 1973). Surface mass %1 kg/m², critical frequency "
              "fc = %2 Hz, η_tot(500 Hz) = %3.");
    I18n::reg("sp_tl_model_double",
              "モデル: 二重壁 (Sharp 1973)。葉 %1 / %2 kg/m²、空隙 %3 mm、"
              "質量-空気-質量共鳴 f0 = %4 Hz、限界周波数 fl = %5 Hz。",
              "Model: double leaf (Sharp 1973). Leaves %1 / %2 kg/m², cavity "
              "%3 mm, mass-air-mass resonance f0 = %4 Hz, limiting frequency "
              "fl = %5 Hz.");
    I18n::reg("sp_tl_fc_none", "限界周波数 fc: — (E 未入力 → 質量則のみ)",
              "Critical frequency fc: — (no E entered → mass law only)");
    I18n::reg("sp_tl_scope",
              "適用範囲: 拡散音場入射・無限大パネルの理想化による予測です。"
              "パネル寸法・端部条件・施工精度・側路伝搬は含みません。"
              "実測値や FDTD の結果を置き換えるものではありません。",
              "Scope: a prediction based on diffuse-field incidence and an "
              "infinite-panel idealisation. Panel size, edge conditions, "
              "workmanship and flanking are not included. It does not replace "
              "measurements or FDTD results.");
    I18n::reg("sp_tl_scope_double",
              "二重壁モデルは「空隙に吸音材が充填され、葉どうしが構造的に"
              "結合していない」理想状態 (上限値) を仮定します。"
              "スタッド等で結合した壁は中高域でこれより 5〜15 dB 低下します。",
              "The double-leaf model assumes the ideal case of an "
              "absorption-filled cavity with no structural ties between the "
              "leaves (an upper bound). Stud-connected walls fall 5-15 dB "
              "below this at mid/high frequencies.");
    I18n::reg("sp_tl_no_fill",
              "⚠ 空隙に吸音材がありません — モデルの前提 (充填吸音) を外れる"
              "ため、空洞共鳴により実際はこれより低下します。",
              "⚠ The cavity has no absorptive fill — this violates the model's "
              "assumption, and cavity resonances will lower the real value.");
    I18n::reg("sp_tl_reduced",
              "⚠ 葉が 3 枚以上あります — もっとも厚い空隙で 2 葉に集約して"
              "計算しています (近似)。",
              "⚠ More than two leaves — reduced to two leaves at the thickest "
              "cavity (approximation).");
    I18n::reg("sp_rating_section", "シングルナンバー評価", "Single-number rating");
    I18n::reg("sp_h_metric", "指標", "Metric");
    I18n::reg("sp_h_value", "値", "Value");
    I18n::reg("sp_h_meaning", "意味", "Meaning");
    I18n::reg("sp_r_c", "C (補正)", "C (adaptation)");
    I18n::reg("sp_r_ctr", "Ctr (交通騒音)", "Ctr (traffic)");
    I18n::reg("sp_m_rw", "遮音単一数値 (ISO 717-1)",
              "Weighted sound reduction (ISO 717-1)");
    I18n::reg("sp_m_stc", "米国規格 (ASTM E413)", "US rating (ASTM E413)");
    I18n::reg("sp_m_c", "ピンクノイズスペクトル補正",
              "Pink-noise spectrum adaptation");
    I18n::reg("sp_m_ctr", "道路・鉄道騒音適用時", "Applied for road/rail noise");
    I18n::reg("sp_m_rwctr", "交通騒音実効値", "Effective value for traffic noise");
    I18n::reg("sp_m_dntw", "標準化レベル差 = Rw + 10log10(0.32V/S)",
              "Standardized level difference = Rw + 10log10(0.32V/S)");
    I18n::reg("sp_rating_note",
              "Rw / C / Ctr は ISO 717-1、STC は ASTM E413 の基準曲線あてはめ"
              "手順を上の R(f) に適用して求めた計算値です。DnT,w は受信室体積 V "
              "と仕切壁面積 S から換算した現場相当値 (ISO 12354-1)。",
              "Rw / C / Ctr follow the ISO 717-1 contour-fitting procedure and "
              "STC the ASTM E413 procedure, both applied to the R(f) above. "
              "DnT,w is converted from the receiving-room volume V and the "
              "partition area S (ISO 12354-1).");
    I18n::reg("sp_use_hint", "用途別目安:", "Guideline by use:");
    I18n::reg("sp_use_hosp", "病室・録音 ≥55", "Hospital / studio ≥55");
    I18n::reg("sp_use_dwell", "住宅隣接 ≥50", "Adjacent dwellings ≥50");
    I18n::reg("sp_use_office", "オフィス 45-50", "Office 45-50");
    // 外壁・窓
    I18n::reg("sp_ext_section", "外部騒音源", "External noise");
    I18n::reg("sp_ext_type", "騒音源種別", "Noise source type");
    I18n::reg("sp_ext_road", "道路交通 (混合 — C_tr 適用)",
              "Road traffic (mixed — apply C_tr)");
    I18n::reg("sp_ext_rail", "鉄道 (高架)", "Railway (elevated)");
    I18n::reg("sp_ext_air", "航空機 (離着陸)", "Aircraft (takeoff/landing)");
    I18n::reg("sp_ext_constr", "建設機械", "Construction machinery");
    I18n::reg("sp_ext_custom", "カスタム スペクトル", "Custom spectrum");
    I18n::reg("sp_ext_level", "ファサード入射レベル Lp1",
              "Incident level at the facade Lp1");
    I18n::reg("sp_ext_level_u", "dB(A)", "dB(A)");
    I18n::reg("sp_ext_ref", "レベルの基準", "Level refers to");
    I18n::reg("sp_ext_ref_wall", "壁の前 (壁の反射を含む)", "In front of the facade (reflection included)");
    I18n::reg("sp_ext_ref_free", "建物が無いときの値 (+3 dB)", "Without the building (+3 dB)");
    I18n::reg("sp_ext_ref_hint",
              "騒音の予測値や騒音地図は、ふつう建物が無いときの値です。壁の前では反射で約 3 dB 大きくなります。",
              "Predicted levels and noise maps usually leave the building out. In front of the facade the reflection adds about 3 dB.");
    I18n::reg("sp_ext_take", "屋外騒音タブの受音点の値を入れる", "Take the receiver level of the outdoor noise tab");
    I18n::reg("sp_ext_take_none", "屋外騒音タブで、受音点の騒音がまだ計算できていません。",
              "The outdoor noise tab has no receiver level yet.");
    I18n::reg("sp_ext_took", "受音点 (距離 %1 m、高さ %2 m) の %3 dB(A) を入れました。", "Took %3 dB(A) at the receiver (distance %1 m, height %2 m).");
    I18n::reg("sp_ext_took_bands", "騒音のスペクトルも入れ、周波数ごとに計算しています (125 Hz〜4 kHz の分)。",
              "The spectrum was taken as well and the calculation is per band (125 Hz to 4 kHz).");
    I18n::reg("sp_ext_took_level", "スペクトルは、屋外騒音タブで「オクターブ帯域ごとに計算」していないので入っていません。",
              "No spectrum was taken because the outdoor noise tab does not calculate per octave band.");
    I18n::reg("sp_ext_took_once", "あとで屋外騒音タブを変えたら、もう一度押してください。", "Press again after changing the outdoor noise tab.");
    I18n::reg("sp_ext_adapt", "スペクトル適応項", "Spectrum adaptation term");
    I18n::reg("sp_ext_adapt_u", "dB (Rw に加算)", "dB (added to Rw)");
    I18n::reg("sp_ext_adapt_ctr",
              "ISO 717-1 では道路交通騒音に Ctr を適用します "
              "(製品の公表値を入力してください)。",
              "ISO 717-1 applies Ctr for road traffic noise (enter the "
              "published value for the product).");
    I18n::reg("sp_ext_adapt_c",
              "ISO 717-1 ではこの音源には C を適用します "
              "(製品の公表値を入力してください)。",
              "ISO 717-1 applies C for this source (enter the published value "
              "for the product).");
    I18n::reg("sp_ext_angle", "入射角", "Incidence angle");
    I18n::reg("sp_ext_angle_u", "° (壁面法線から)", "° (from facade normal)");
    I18n::reg("sp_ext_diffuse", "拡散入射",
              "Diffuse-field incidence");
    I18n::reg("sp_ext_unused",
              "入射角・「拡散入射」チェックは計算に使用しません — Rw は"
              "拡散音場入射で定義された量なので、常に拡散入射として扱います。",
              "The incidence angle and the \"diffuse incidence\" checkbox are "
              "not used — Rw is defined for diffuse-field incidence, which is "
              "always assumed here.");
    I18n::reg("sp_fn_section", "周波数ごとの計算", "Per-band calculation");
    I18n::reg("sp_fn_on", "周波数ごとに計算する (100 Hz〜5 kHz)", "Calculate per frequency band (100 Hz to 5 kHz)");
    I18n::reg("sp_fn_hint",
              "騒音のスペクトルと、壁・窓の帯域ごとの R から室内の騒音を求めます。適応項は自動で決まるので入力しません。"
              "騒音の形は、道路交通が ISO 717-1 の No.2 (市街地の道路)、鉄道・航空機・建設機械が No.1、カスタムは下の欄です。",
              "The indoor noise follows from the noise spectrum and R of the wall and the glazing in each band; the adaptation term "
              "comes out of it and is not entered. Road traffic uses spectrum No. 2 of ISO 717-1 (urban road), railway, aircraft and "
              "construction No. 1, and the custom spectrum the field below.");
    I18n::reg("sp_fn_noise", "騒音のスペクトル", "Noise spectrum");
    I18n::reg("sp_fn_noise_u", "dB (A 特性なし。形だけを使います)", "dB (unweighted; only the shape counts)");
    I18n::reg("sp_fn_win", "窓の R (製品の値)", "Glazing R (product data)");
    I18n::reg("sp_fn_win_u", "dB (空欄なら窓種別から推定)", "dB (empty: estimated from the glazing type)");
    I18n::reg("sp_fn_six", "125, 250, 500, 1k, 2k, 4k Hz の 6 つの値をカンマで区切ります。",
              "Six values for 125, 250, 500, 1k, 2k and 4k Hz, separated by commas.");
    I18n::reg("sp_fn_need_noise", "騒音のスペクトルに 6 つの値を入れてください。", "Enter six values for the noise spectrum.");
    I18n::reg("sp_fn_need_win", "窓の R は、6 つの値 (0 以上) を入れるか空欄にしてください。",
              "Enter six values (0 or more) for the glazing R, or leave it empty.");
    I18n::reg("sp_fn_ax", "帯域レベル [dB(A)]", "Band level [dB(A)]");
    I18n::reg("sp_fn_out", "壁面", "Facade");
    I18n::reg("sp_fn_in", "室内", "Indoor");
    I18n::reg("sp_fn_result",
              "この騒音に対する複合 R = %1 dB (壁 %2 m² / 窓 %3 m² / 開口 %4 m²)、A = %5 m²\n"
              "室内に届く音の内訳: 壁 %6 % / 窓 %7 % / 開口 %8 %。室内でいちばん大きい帯域は %9 Hz です。",
              "Composite R for this noise = %1 dB (wall %2 m² / glazing %3 m² / opening %4 m²), A = %5 m²\n"
              "Sound reaching the room: wall %6 % / glazing %7 % / opening %8 %. The loudest band indoors is %9 Hz.");
    I18n::reg("sp_fn_note",
              "壁の R は ISO 717-1 の基準曲線の形、窓の R は質量則とコインシデンスの計算の形を、それぞれの Rw に高さをそろえて使います。"
              "複層ガラスの計算は低い音の遮音を小さめに見るので、製品の帯域別の値があれば入れてください。"
              "100 Hz より低い音、側路伝搬、音の入射角は含みません。室内の残響時間は全帯域で同じとします。",
              "The wall takes the shape of the ISO 717-1 reference curve, the glazing that of the mass law with coincidence, each moved to "
              "its Rw. For insulating glass the calculation underrates the low frequencies, so enter product data per band if you have "
              "them. Sound below 100 Hz, flanking and the incidence angle are not included. The reverberation time is the same in all bands.");
    I18n::reg("sp_drop_facade", "外壁・窓: 壁面に当たる音と室内の音との差 (受音室の残響時間 %1 秒)",
              "Facade: difference between the sound at the facade and in the room (reverberation time %1 s)");
    I18n::reg("sp_facade_section", "ファサード構成", "Facade build-up");
    I18n::reg("sp_fac_wall_area", "壁面積", "Wall area");
    I18n::reg("sp_fac_win_area", "窓面積", "Window area");
    I18n::reg("sp_fac_wall_rw", "壁 Rw", "Wall Rw");
    I18n::reg("sp_fac_win_type", "窓種別", "Glazing type");
    I18n::reg("sp_win1", "単板ガラス 5mm (Rw≈25)", "Single glazing 5 mm (Rw≈25)");
    I18n::reg("sp_win2", "複層ガラス 5+12A+5 (Rw≈30)",
              "Double glazing 5+12A+5 (Rw≈30)");
    I18n::reg("sp_win3", "遮音複層 5+12A+8 (Rw≈35)",
              "Acoustic double 5+12A+8 (Rw≈35)");
    I18n::reg("sp_win4", "合わせ遮音 8.8+12A+6.4 (Rw≈40)",
              "Laminated acoustic 8.8+12A+6.4 (Rw≈40)");
    I18n::reg("sp_fac_sash", "サッシ気密", "Sash airtightness");
    I18n::reg("sp_fac_sash_a4", "気密等級 A-4 (最高)",
              "Airtightness class A-4 (best)");
    I18n::reg("sp_fac_sash_note", "(気密等級は計算に反映されません)",
              "(the airtightness class is not used in the calculation)");
    I18n::reg("sp_fac_vent", "換気口・通気口を考慮 (τ = 1 の開口として合成)",
              "Include vents (combined as a τ = 1 opening)");
    I18n::reg("sp_fac_vent_area", "換気口 相当開口面積", "Equivalent vent area");
    I18n::reg("sp_fac_rcv", "受音室", "Receiving room");
    I18n::reg("sp_fac_rcv_v", "体積 V", "Volume V");
    I18n::reg("sp_fac_rcv_t", "残響時間 T", "RT60 T");
    I18n::reg("sp_fac_use", "用途 (基準値)", "Use (criterion)");
    I18n::reg("sp_fac_use_dwell", "住宅 ≤ 40 dB(A)", "Dwelling ≤ 40 dB(A)");
    I18n::reg("sp_fac_use_hosp", "病院 ≤ 35 dB(A)", "Hospital ≤ 35 dB(A)");
    I18n::reg("sp_fac_use_office", "オフィス ≤ 45 dB(A)", "Office ≤ 45 dB(A)");
    I18n::reg("sp_indoor_section", "室内騒音予測", "Predicted indoor SPL");
    I18n::reg("sp_indoor_lp_fmt", "室内 Lp = %1 dB(A)", "Indoor Lp = %1 dB(A)");
    I18n::reg("sp_indoor_rcomp_fmt",
              "複合 R = %1 dB (壁 %2 m² / 窓 %3 m² / 開口 %4 m² の面積加重 τ 平均, "
              "適応項 %5 dB 込み)、A = %6 m²",
              "Composite R = %1 dB (area-weighted τ average of wall %2 m² / "
              "glazing %3 m² / opening %4 m², adaptation %5 dB included), "
              "A = %6 m²");
    I18n::reg("sp_indoor_ref", "基準値", "Criteria");
    I18n::reg("sp_indoor_ref_note",
              "住宅 ≤ 40dB(A)、病院 ≤ 35dB(A)、オフィス ≤ 45dB(A) - WHO/建築学会",
              "Dwelling ≤ 40 dB(A), hospital ≤ 35 dB(A), office ≤ 45 dB(A) "
              "— WHO / AIJ");
    I18n::reg("sp_indoor_ok", "基準クリア", "Meets the criterion");
    I18n::reg("sp_indoor_ng", "基準未達", "Does not meet the criterion");
    I18n::reg("sp_indoor_note",
              "Lp2 = Lp1 − R + 10·log10(S/A) (ISO 12354-1 の R の定義)。"
              "A = 0.161·V/T (Sabine)。単一数値 Rw による概算で、周波数特性・"
              "側路伝搬・振動伝搬は含みません。",
              "Lp2 = Lp1 − R + 10·log10(S/A) (the definition of R in "
              "ISO 12354-1), with A = 0.161·V/T (Sabine). A single-number "
              "estimate: frequency dependence, flanking and structure-borne "
              "paths are not included.");
    I18n::reg("sp_indoor_need",
              "室内 Lp 未計算 — 入射レベル・面積・受音室 V / T を入力してください。",
              "Indoor Lp not computed — enter the incident level, the areas "
              "and the receiving-room V / T.");
    // 床衝撃音
    I18n::reg("sp_floor_section", "床構造", "Floor build-up");
    I18n::reg("sp_floor_finish", "床仕上げ", "Floor finish");
    I18n::reg("sp_fin_carpet", "カーペット ΔLw = -25 dB", "Carpet ΔLw = -25 dB");
    I18n::reg("sp_fin_cushion", "クッションフロア ΔLw = -18 dB",
              "Cushioned vinyl ΔLw = -18 dB");
    I18n::reg("sp_fin_iso", "遮音フローリング ΔLw = -15 dB",
              "Acoustic flooring ΔLw = -15 dB");
    I18n::reg("sp_fin_std", "標準フローリング ΔLw = 0 dB",
              "Standard flooring ΔLw = 0 dB");
    I18n::reg("sp_fin_tile", "タイル ΔLw = +5 dB (悪化)", "Tile ΔLw = +5 dB (worse)");
    I18n::reg("sp_floor_base", "床下地", "Structural floor");
    I18n::reg("sp_base_rc150", "RC スラブ 150mm", "RC slab 150 mm");
    I18n::reg("sp_base_rc200", "RC スラブ 200mm (推奨)",
              "RC slab 200 mm (recommended)");
    I18n::reg("sp_base_wood", "木造合板 28mm", "Wood panel 28 mm");
    I18n::reg("sp_floor_ceil", "天井", "Ceiling");
    I18n::reg("sp_ceil_direct", "直天井 (なし)", "Direct ceiling (none)");
    I18n::reg("sp_ceil_susp", "吊天井 (空気層あり)", "Suspended (air gap)");
    I18n::reg("sp_ceil_damp", "制振天井 (推奨)", "Damped ceiling (recommended)");
    I18n::reg("sp_floor_bare", "素床 (仕上げ無し) の Ln,w",
              "Bare floor Ln,w (before the covering)");
    I18n::reg("sp_floor_bare_u", "dB — 実測値 / 公表値 (空欄可)",
              "dB — measured or published value (may be left empty)");
    I18n::reg("sp_floor_unwired",
              "床下地は、素床の Ln,w を空欄にしたとき RC スラブの予測 "
              "(EN 12354-2 附属書 B) に使います。",
              "The structural floor is used to predict an RC slab's value "
              "(EN 12354-2 Annex B) when the bare-floor Ln,w is left empty.");
    I18n::reg("sp_floor_no_ceil",
              "天井の効果は入っていません。天井の低減量は種類だけでは決まらないので、"
              "下の「測定値から求める」の表に、製品の帯域ごとの ΔLd を入れてください。",
              "The effect of the ceiling is not included. It cannot be derived from "
              "the type alone: enter the product's ΔLd per band in the table under "
              "\"From measured levels\" below.");
    I18n::reg("sp_floor_other_src",
              "Ln,w はタッピングマシンで測る量なので、「%1」では求められません。"
              "計算するにはタッピングマシンを選んでください。",
              "Ln,w is defined for the tapping machine and cannot be given for "
              "\"%1\". Select the tapping machine to compute it.");
    I18n::reg("sp_impact_section", "衝撃音発生源", "Impact source");
    I18n::reg("sp_impact_std", "標準源", "Standard source");
    I18n::reg("sp_imp_tap", "タッピングマシン", "Tapping machine");
    I18n::reg("sp_imp_ball", "ゴム球 (中量衝撃)", "Rubber ball (heavy-soft)");
    I18n::reg("sp_imp_tire", "自動車タイヤ", "Car tire");
    I18n::reg("sp_imp_step", "歩行音", "Footsteps");
    I18n::reg("sp_imp_drop", "物落下", "Object drop");
    I18n::reg("sp_floor_result", "結果", "Impact sound level");
    I18n::reg("sp_floor_lnw_fmt", "Ln,w = %1 dB", "Ln,w = %1 dB");
    I18n::reg("sp_floor_lnw_none", "Ln,w = — (未計算)", "Ln,w = — (not computed)");
    I18n::reg("sp_floor_calc_fmt",
              "Ln,w = 素床 %1 dB − ΔLw %2 dB (ISO 717-2 / ISO 12354-2 の "
              "床仕上げによる低減量)。",
              "Ln,w = bare floor %1 dB − ΔLw %2 dB (reduction of impact sound "
              "by the floor covering, ISO 717-2 / ISO 12354-2).");
    I18n::reg("sp_floor_need",
              "木造床は EN 12354-2 附属書 B の式 (均質な重い床、面密度 100〜600 "
              "kg/m²) の対象外なので、素床の Ln,w を入力してください。床仕上げの "
              "ΔLw を差し引いた Ln,w を計算します。",
              "A timber floor is outside the EN 12354-2 Annex B formula "
              "(homogeneous heavy floors, 100-600 kg/m²), so enter the "
              "bare-floor Ln,w. The covering's ΔLw is then subtracted to give "
              "Ln,w.");
    I18n::reg("sp_floor_pred_fmt",
              "Ln,w = 素床の予測 %1 dB − ΔLw %2 dB。素床は EN 12354-2 附属書 B の "
              "Ln,eq,0,w = 164 − 35 log10 m' (m' = %3 kg/m²、コンクリート密度 "
              "2300 kg/m³ と仮定)。側路の分は含みません (現場の L'n,w は"
              "側壁の面密度に応じて数 dB 大きくなり得ます。下の欄に補正 K を入れると求めます)。",
              "Ln,w = predicted bare floor %1 dB − ΔLw %2 dB. The bare floor "
              "uses EN 12354-2 Annex B, Ln,eq,0,w = 164 − 35 log10 m' "
              "(m' = %3 kg/m², assuming concrete at 2300 kg/m³). The flanking "
              "correction K is not included (the field L'n,w can be a few dB "
              "higher depending on the flanking walls' mass; enter K below to get it).");
    I18n::reg("sp_floor_k", "側路の補正 K", "Flanking correction K");
    I18n::reg("sp_floor_k_u", "dB — EN 12354-2 の表の値 (空欄可)", "dB — from the table of EN 12354-2 (may be left empty)");
    I18n::reg("sp_floor_vol", "受音室の容積", "Receiving room volume");
    I18n::reg("sp_floor_vol_u", "m³ (空欄可)", "m³ (may be left empty)");
    I18n::reg("sp_floor_site_hint",
              "壁を伝わる分を足した、現場の値を求めます。K は床と側壁の面密度で決まる 0 以上の値で、"
              "規格の表から読んで入れてください (このソフトは表を持っていません)。",
              "Gives the level on site, including the sound that travels through the walls. K is 0 or more and depends on "
              "the mass per area of the floor and the walls: read it from the table of the standard (not included here).");
    I18n::reg("sp_floor_site", "現場: L'n,w = %1 dB", "On site: L'n,w = %1 dB");
    I18n::reg("sp_floor_site_t", "　L'nT,w = %1 dB (残響時間 0.5 秒に基準化、%2 m³)",
              "   L'nT,w = %1 dB (standardised to a reverberation time of 0.5 s, %2 m³)");
    I18n::reg("sp_floor_site_need_k", "現場の値は未計算 — 側路の補正 K を入れてください。",
              "Level on site not computed — enter the flanking correction K.");
    I18n::reg("sp_floor_site_bad_k", "側路の補正 K には、0 以上の数を入れてください。", "Enter 0 or more for the flanking correction K.");
    I18n::reg("sp_floor_site_bad_v", "受音室の容積には、0 より大きい数を入れてください。", "Enter a receiving room volume greater than 0.");
    I18n::reg("sp_floor_iic_none",
              "仕上げを替えたあとの IIC と JIS A 1419-2 の等級は、単一数値からは"
              "決められません。帯域ごとの測定値と低減量があれば、下の欄で施工した後の "
              "Ln,w・CI・IIC を求められます (JIS の等級は未計算)。",
              "The IIC and the JIS A 1419-2 grade with another covering cannot be "
              "derived from a single number. With the measured levels and the "
              "reductions per band, the section below gives Ln,w, CI and IIC after "
              "fitting (the JIS grade is not computed).");
    I18n::reg("sp_impact_measured", "測定値から求める", "From measured levels");
    I18n::reg("sp_jis_grade", "JIS 等級:", "JIS grade:");
    // 側路伝搬
    I18n::reg("sp_flank_section", "伝達経路", "Transmission paths");
    I18n::reg("sp_flank_hint",
              "「直接透過 Dd」だけでなく「側路 Ff/Df/Fd」も含めて評価。\n"
              "実測 R' は実験室 R より 5〜10 dB 悪化することが多い。",
              "Includes flanking paths Ff/Df/Fd in addition to direct "
              "transmission Dd.\nField R' is often 5-10 dB worse than "
              "laboratory R.");
    I18n::reg("sp_h_path", "経路", "Path");
    I18n::reg("sp_h_desc", "説明", "Description");
    I18n::reg("sp_p_ff_floor", "Ff (床)", "Ff (floor)");
    I18n::reg("sp_p_df_floor", "Df (床)", "Df (floor)");
    I18n::reg("sp_p_fd_ceil", "Fd (天井)", "Fd (ceiling)");
    I18n::reg("sp_p_ff_col", "Ff (柱)", "Ff (column)");
    I18n::reg("sp_d_dd", "仕切壁直接透過", "Direct through partition");
    I18n::reg("sp_d_ff", "床→床 (側路)", "Floor→floor (flanking)");
    I18n::reg("sp_d_df", "壁→床→壁", "Wall→floor→wall");
    I18n::reg("sp_d_fd", "天井→天井", "Ceiling→ceiling");
    I18n::reg("sp_d_col", "柱経由", "Via columns");
    I18n::reg("sp_flank_total_fmt", "合成 R'w = %1 dB", "Combined R'w = %1 dB");
    I18n::reg("sp_flank_note_fmt", "(直接 %1 dB から %2 dB 悪化)",
              "(%2 dB worse than direct %1 dB)");
    I18n::reg("sp_flank_pred_note",
              "経路別 R [dB] は入力値 (チェック・編集可) — EN 12354-1 (Kij) に"
              "よる経路別 R の予測は未実装。合成 R'w のみ入力から計算します。",
              "Per-path R [dB] values are editable inputs — per-path "
              "prediction to EN 12354-1 (Kij) is not implemented; only the "
              "combined R'w is computed from the inputs.");
    I18n::reg("sp_improve_section", "改善案", "Improvements");
    I18n::reg("sp_impr_float", "床: 浮き床で Ff 改善 (+8 dB)",
              "Floor: floating floor (vibration break), Ff +8 dB");
    I18n::reg("sp_impr_hanger", "天井:防振吊金具で Fd 改善 (+6 dB)",
              "Ceiling: isolation hangers, Fd +6 dB");
    I18n::reg("sp_impr_tape", "柱:制振テープ巻き (+3 dB)",
              "Columns: damping tape (+3 dB)");
    I18n::reg("sp_impr_elastic", "梁:エラスティック分離 (+5 dB)",
              "Beams: elastic separation (+5 dB)");
    I18n::reg("sp_recalc_btn", "▶ 改善後の R' を再計算",
              "▶ Recompute R' with improvements");
    // ダクト
    I18n::reg("sp_duct_section", "ダクト経路", "Duct path");
    I18n::reg("sp_duct_shape", "ダクト形状", "Duct shape");
    I18n::reg("sp_duct_round", "円形", "Round");
    I18n::reg("sp_duct_rect", "角形", "Rectangular");
    I18n::reg("sp_duct_flex", "フレキ", "Flexible");
    I18n::reg("sp_duct_sect", "ダクト断面", "Duct cross-section");
    I18n::reg("sp_duct_sect_hint", "角形は「幅 × 高さ mm」、円形は「直径 mm」",
              "Rectangular: \"width × height mm\"; round: \"diameter mm\"");
    I18n::reg("sp_duct_len", "ダクト全長", "Total duct length");
    I18n::reg("sp_duct_elbow", "エルボ", "Elbows");
    I18n::reg("sp_duct_elbow_u", "箇所", "count");
    I18n::reg("sp_duct_branch", "分岐 (断面積比 A_分岐/A_主管)",
              "Branch (area ratio A_branch/A_main)");
    I18n::reg("sp_duct_branch_u", "(1.0 = 分岐なし)", "(1.0 = no branch)");
    I18n::reg("sp_duct_damper", "ダンパー / VAV", "Dampers / VAV");
    I18n::reg("sp_duct_damper_note", "(自己発生騒音は未計算)",
              "(self-generated noise is not computed)");
    I18n::reg("sp_atten_section", "減衰要素", "Attenuation elements");
    I18n::reg("sp_att_silencer", "消音器 (スプライサー) 挿入損失",
              "Silencer (splitter) insertion loss");
    I18n::reg("sp_att_lining", "内貼り吸音材 (Sabine の式で減衰を計算)",
              "Acoustic lining (attenuation from the Sabine equation)");
    I18n::reg("sp_att_alpha_note",
              "内貼りの吸音率 α は下の帯域表で帯域ごとに入力します "
              "(既定値 = 50mm グラスウール 32K の公表吸音率の代表値)。",
              "The lining's absorption coefficient α is entered per band in "
              "the table below (defaults = typical published values for 50 mm "
              "32 kg/m³ glass wool).");
    I18n::reg("sp_h_alpha", "内貼り α", "Lining α");
    I18n::reg("sp_att_isolator", "ファン振動アイソレータ",
              "Fan vibration isolators");
    I18n::reg("sp_att_isolator_note", "(固体伝搬経路は未計算)",
              "(the structure-borne path is not computed)");
    I18n::reg("sp_duct_room", "受音室", "Receiving room");
    I18n::reg("sp_duct_indoor", "室内到達音", "Indoor level");
    I18n::reg("sp_h_band", "帯域 [Hz]", "Band [Hz]");
    I18n::reg("sp_h_pwl", "ファン PWL [dB]", "Fan PWL [dB]");
    I18n::reg("sp_h_atten", "減衰 [dB]", "Attenuation [dB]");
    I18n::reg("sp_h_lp", "室内 Lp [dB]", "Indoor Lp [dB]");
    I18n::reg("sp_duct_lpa_fmt", "室内 SPL = %1 dB(A)",
              "Indoor SPL = %1 dB(A)");
    I18n::reg("sp_duct_nc_fmt", "NC-%1", "NC-%1");
    I18n::reg("sp_duct_need",
              "室内 SPL / NC 未計算 — ファン PWL のオクターブバンド値 (63〜4k Hz "
              "の 7 帯域すべて) と受音室 V / T を入力してください。",
              "Indoor SPL / NC not computed — enter the fan PWL for all seven "
              "octave bands (63-4k Hz) and the receiving-room V / T.");
    I18n::reg("sp_duct_note",
              "減衰は ASHRAE Handbook (HVAC Applications, Sound and Vibration "
              "Control) の式: 内貼り = Sabine の式 1.05·α^1.4·P/A [dB/m] "
              "(α≳0.2・1 kHz 以下で妥当、合計 40 dB で頭打ち)、エルボ = f·w 表 [kHz·mm] "
              "(角形は羽根なし直角、円形は曲がり)、"
              "分岐 = 10log10(ΣA/A)、開口端反射 = 10log10(1 + 1/(2(ka)²)) "
              "(壁面納まり、a = 等価半径)。室内は拡散音場 Lp = LW + 10log10(4/A)。"
              "⚠ Sabine の式は吸音率の高い内貼り (α ≳ 0.4) と 1 kHz 超で"
              "過大評価します — 設計値には製造者の実測挿入損失を使ってください。"
              "ファンの自己発生騒音・ダクト壁からの再放射は含みません。",
              "Attenuation follows the ASHRAE Handbook (HVAC Applications, "
              "Sound and Vibration Control): lining = Sabine's equation "
              "1.05·α^1.4·P/A [dB/m] (valid for α≳0.2 below 1 kHz, capped at "
              "40 dB), elbows = the f·w table [kHz·mm] (square: mitred "
              "without vanes, round: bends), branch = 10log10(ΣA/A), end "
              "reflection = 10log10(1 + 1/(2(ka)²)) (flush with a wall, a = "
              "equivalent radius). The room is treated as a diffuse "
              "field, Lp = LW + 10log10(4/A). WARNING: the Sabine equation "
              "over-predicts for highly absorptive linings (α > ~0.4) and "
              "above ~1 kHz — use the manufacturer's measured insertion loss "
              "for design. Fan self-noise and breakout through the duct wall "
              "are not included.");
    // 設備機器囲い
    I18n::reg("sp_mach_section", "機器囲い", "Machinery enclosure");
    I18n::reg("sp_mach_dev", "機器", "Machine");
    I18n::reg("sp_dev_ac", "エアコン室外機", "A/C outdoor unit");
    I18n::reg("sp_dev_gen", "発電機", "Generator");
    I18n::reg("sp_dev_comp", "コンプレッサー", "Compressor");
    I18n::reg("sp_dev_hp", "ヒートポンプ", "Heat pump");
    I18n::reg("sp_dev_custom", "カスタム", "Custom");
    I18n::reg("sp_mach_level", "機器音源レベル", "Source level");
    I18n::reg("sp_mach_size", "囲い形状", "Enclosure size");
    I18n::reg("sp_mach_wall", "壁構造", "Wall build-up");
    I18n::reg("sp_mwall1", "鉄板 1.6mm + 制振材 + グラスウール50mm + 吸音材",
              "Steel 1.6 mm + damping + glass wool 50 mm + absorber");
    I18n::reg("sp_mwall2", "鉄板 2.3mm + ダンパー塗布",
              "Steel 2.3 mm + damping compound");
    I18n::reg("sp_mach_alpha", "内部吸音率 ᾱ", "Interior absorption ᾱ");
    I18n::reg("sp_mach_open", "開口部 (吸気・排気)", "Openings (intake/exhaust)");
    I18n::reg("sp_mach_open_u", "m² (要消音)", "m² (needs silencing)");
    I18n::reg("sp_il_section", "挿入損失 IL", "Insertion loss IL");
    I18n::reg("sp_il_badge_fmt", "IL(500 Hz) = %1 dB", "IL(500 Hz) = %1 dB");
    I18n::reg("sp_il_none", "IL = — (囲い寸法・壁構造を入力してください)",
              "IL = — (enter the enclosure size and wall build-up)");
    I18n::reg("sp_il_geom_fmt",
              "囲い表面積 S = %1 m²、開口 %2 m² (開口率 %3 %)、"
              "壁の面密度 %4 kg/m²",
              "Enclosure surface S = %1 m², openings %2 m² (%3 %), wall "
              "surface mass %4 kg/m²");
    I18n::reg("sp_il_note",
              "IL = R_eff − 10·log10(S/A_in) (ISO 11546-1 / Bies & Hansen)。"
              "R_eff は開口 (τ=1) を含む面積加重の τ 平均、A_in = S·ᾱ。"
              "内部が拡散音場で、構造伝搬・気密不良・開口の消音が無い理想状態"
              "の上限値です。開口を消音しない限り IL は開口率で頭打ちになります。",
              "IL = R_eff − 10·log10(S/A_in) (ISO 11546-1 / Bies & Hansen). "
              "R_eff is the area-weighted τ average including the openings "
              "(τ = 1) and A_in = S·ᾱ. An upper bound assuming a diffuse "
              "interior field with no structure-borne path, no leakage and no "
              "silencing of the openings — without silencers the IL saturates "
              "at the opening ratio.");
    I18n::reg("sp_il_srcnote_fmt",
              "機器音 %1 dB(A) @1m − IL(500 Hz) %2 dB = %3 dB(A) @1m "
              "(参考値。IL は帯域量、機器音は A 特性の総合値なので厳密には"
              "一致しません)。",
              "Source %1 dB(A) @1 m − IL(500 Hz) %2 dB = %3 dB(A) @1 m "
              "(indicative only: IL is a band quantity while the source level "
              "is an A-weighted overall level).");
    // 室内残響対策
    I18n::reg("sp_rev_section", "室内残響対策", "Room reverberation control");
    I18n::reg("sp_rev_room", "部屋", "Room");
    I18n::reg("sp_room_office", "オフィス (オープンプラン)", "Office (open plan)");
    I18n::reg("sp_room_gym", "体育館", "Gymnasium");
    I18n::reg("sp_room_cafe", "食堂", "Cafeteria");
    I18n::reg("sp_room_class", "教室", "Classroom");
    I18n::reg("sp_room_rest", "レストラン", "Restaurant");
    I18n::reg("sp_rev_size", "サイズ", "Size");
    I18n::reg("sp_rev_size_def", "20 × 15 × 3.5 m", "20 × 15 × 3.5 m");
    I18n::reg("sp_rev_vol_fmt", "(体積 %1 m³)", "(volume %1 m³)");
    I18n::reg("sp_rev_target", "目標 RT60", "Target RT60");
    I18n::reg("sp_rev_target_u", "s (オフィス推奨)", "s (office recommendation)");
    I18n::reg("sp_abs_section", "吸音材配置", "Absorber placement");
    I18n::reg("sp_h_surface", "面", "Surface");
    I18n::reg("sp_h_area", "面積", "Area");
    I18n::reg("sp_h_mat", "材料", "Material");
    I18n::reg("sp_s_ceiling", "天井", "Ceiling");
    I18n::reg("sp_s_wall_up", "壁 (上半)", "Wall (upper)");
    I18n::reg("sp_s_wall_low", "壁 (下半)", "Wall (lower)");
    I18n::reg("sp_s_floor", "床", "Floor");
    I18n::reg("sp_mat_t15", "音響パネル T15", "Acoustic panel T15");
    I18n::reg("sp_mat_abs", "吸音パネル", "Absorber panel");
    I18n::reg("sp_mat_wood", "木質パネル", "Wood panel");
    I18n::reg("sp_mat_carpet", "カーペット", "Carpet");
    I18n::reg("sp_rev_result", "評価", "Result");
    I18n::reg("sp_rev_ok", "目標達成", "Target met");
    I18n::reg("sp_rev_ng", "目標未達", "Target not met");
    I18n::reg("sp_rev_rt_fmt", "RT60 = %1 s @ 1kHz", "RT60 = %1 s @ 1kHz");
    I18n::reg("sp_rev_note_fmt",
              "Sabine: RT = 0.161 × V / A — V = %1 m³, A = %2 m²·Sabin "
              "(チェック ON 行の Σ 面積 × α@1kHz)",
              "Sabine: RT = 0.161 × V / A — V = %1 m³, A = %2 m²·Sabin "
              "(Σ area × α@1kHz over checked rows)");
    // 会話プライバシー
    I18n::reg("sp_speech_section", "会話プライバシー", "Speech privacy");
    I18n::reg("sp_speech_hint",
              "執務空間の会話漏れ評価。受聴点の S/N と残響時間から "
              "IEC 60268-16 の MTF 法で STI を求めます。",
              "Evaluates speech leakage in workspaces. STI is computed from "
              "the S/N at the listener and the reverberation time using the "
              "MTF method of IEC 60268-16.");
    I18n::reg("sp_speech_scenario", "シナリオ", "Scenario");
    I18n::reg("sp_spc_open", "オープンオフィス", "Open office");
    I18n::reg("sp_spc_closed", "個室間", "Between private rooms");
    I18n::reg("sp_spc_meeting", "会議室漏れ", "Meeting-room leakage");
    I18n::reg("sp_speech_scen_note",
              "オープンオフィスは、同じ部屋で距離だけ離れた直接音です。個室間と会議室漏れは、「間仕切壁」の画面の壁・"
              "部屋の寸法・壁の面積を使い、壁を通った音で計算します (この 2 つの計算は同じです)。",
              "Open office: the direct sound at a distance in the same room. Between private rooms and meeting-room leakage: "
              "the sound through the wall of the Partition page, with its rooms and wall area (these two use the same calculation).");
    I18n::reg("sp_speech_src_rt", "話者の部屋の残響時間", "Reverberation time of the talker's room");
    I18n::reg("sp_speech_no_wall", "STI = — (「間仕切壁」の画面で、壁の層・2 部屋の寸法・壁の面積を入れてください)",
              "STI = — (enter the wall layers, both room sizes and the wall area on the Partition page)");
    I18n::reg("sp_speech_wall_fmt",
              "話者の部屋の平均 %1 dB(A) (1 m では %2)。壁を通った後の S/N (暗騒音 %3 dB(A)、受聴室 RT60 = %4 s): %5",
              "Mean level in the talker's room %1 dB(A) (%2 at 1 m). S/N behind the wall (background %3 dB(A), "
              "listening room RT60 = %4 s): %5");
    I18n::reg("sp_speech_wall_note",
              "「間仕切壁」に入れた壁・扉・隙間を通る音の計算です。天井裏や側路から漏れると、実際の STI はこれより高くなります。暗騒音は、"
              "話し声と同じ帯域分布と仮定しています。8 kHz の壁の値は 5 kHz のものを使います。",
              "Only the sound through the wall, door and gaps of the Partition page is counted: leakage above the ceiling or by flanking makes the real STI "
              "higher. The background noise is assumed to have the same band distribution as speech. At 8 kHz the 5 kHz value of the "
              "wall is used.");
    I18n::reg("sp_speech_level", "話者の音圧レベル @1m",
              "Talker level @1 m");
    I18n::reg("sp_speech_level_u", "dB(A) (通常発声 ≈ 60)",
              "dB(A) (normal vocal effort ≈ 60)");
    I18n::reg("sp_speech_dist", "話者-受聴者距離", "Talker-listener distance");
    I18n::reg("sp_speech_rt", "受聴室 残響時間 RT60", "Listening room RT60");
    I18n::reg("sp_speech_bg", "バックグラウンドノイズ (HVAC等)",
              "Background noise (HVAC etc.)");
    I18n::reg("sp_speech_bg_u", "dB(A) → マスキング有利", "dB(A) → aids masking");
    I18n::reg("sp_speech_mask", "サウンドマスキングシステム導入",
              "Install sound-masking system");
    I18n::reg("sp_speech_mask_u", "dB(A) (暗騒音とエネルギー合成)",
              "dB(A) (energy-summed with the background)");
    I18n::reg("sp_metrics_section", "評価指標", "Metrics");
    I18n::reg("sp_sti_fmt", "STI = %1", "STI = %1");
    I18n::reg("sp_sti_none", "STI = — (入力不足)", "STI = — (missing input)");
    I18n::reg("sp_sti_snr_fmt",
              "受聴点 S/N = %1 dB (話者 %2 dB(A) @1m を自由音場で %3 m 減衰、"
              "暗騒音 %4 dB(A))、RT60 = %5 s",
              "S/N at the listener = %1 dB (talker %2 dB(A) @1 m attenuated "
              "over %3 m in a free field, background %4 dB(A)), RT60 = %5 s");
    I18n::reg("sp_sti_note",
              "IEC 60268-16 の MTF 法 (男声の α/β 重み、変調周波数 0.63〜12.5 Hz "
              "の 14 点)。全帯域で同一の RT60 と、(壁を通る前は) 同一の S/N を仮定した簡易版で、"
              "帯域別の暗騒音スペクトルとマスキング効果は含みません。"
              "オープンオフィスの直接音は自由音場 (−20log10 r) として扱っています。",
              "The MTF method of IEC 60268-16 (male α/β weights, 14 modulation "
              "frequencies from 0.63 to 12.5 Hz). A simplified form assuming "
              "the same RT60 in every band and the same S/N before the wall; band-wise background "
              "spectra and auditory masking are not included. The direct sound of the open office "
              "is treated as free-field (−20log10 r).");
    I18n::reg("sp_speech_ok", "プライバシー良好", "Good privacy");
    I18n::reg("sp_speech_ng", "プライバシー不十分", "Insufficient privacy");
    I18n::reg("sp_h_intel", "明瞭度", "Intelligibility");
    I18n::reg("sp_h_priv", "プライバシー", "Privacy");
    I18n::reg("sp_v_exc", "優", "Excellent");
    I18n::reg("sp_v_none", "なし", "None");
    I18n::reg("sp_v_normal", "普通", "Fair");
    I18n::reg("sp_v_insuf", "不十分", "Insufficient");
    I18n::reg("sp_v_good", "良好", "Good");
    I18n::reg("sp_v_bad", "不可", "Bad");
    I18n::reg("sp_v_conf", "機密保持", "Confidential");
    // 出力
    I18n::reg("sp_export_section", "出力", "Export");
    I18n::reg("sp_rep_title", "遮音設計の計算書",
              "Soundproofing calculation sheet");
    I18n::reg("sp_rep_tip",
              "表示中のシナリオの入力・計算結果・図を PDF または HTML に書き出します",
              "Writes the inputs, results and plots of the scenario on screen to "
              "PDF or HTML");
    I18n::reg("sp_exp_report", "📄 遮音設計の計算書",
              "📄 Soundproofing calculation sheet");
    // シナリオによって出る量が違う (間仕切壁は R、機器囲いは IL) ので
    // 「R(f)」と言い切らない
    I18n::reg("sp_exp_csv", "📊 帯域スペクトル (CSV)", "📊 Band spectrum (CSV)");
    I18n::reg("sp_exp_csv_tip",
              "表示中のシナリオの帯域スペクトル (図と同じ値) を CSV で"
              "書き出します。間仕切壁は R(f)、設備機器囲いは IL(f)。",
              "Writes the band spectrum of the current scenario (the same "
              "values as the plot) as CSV. Partition gives R(f), machinery "
              "enclosure gives IL(f).");
    I18n::reg("sp_exp_csv_none",
              "このシナリオには帯域スペクトルがありません。R(f) は「間仕切壁」と「外壁・窓」(周波数ごとの計算)、"
              "IL(f) は「設備機器囲い」で計算されます。",
              "This scenario has no band spectrum. R(f) comes from “Partition” and “Facade” (per band) "
              "and IL(f) from “Machinery enclosure”.");
    I18n::reg("sp_exp_csv_empty",
              "まだ計算されていません。入力を埋めて曲線が出てから書き出して"
              "ください。",
              "Nothing has been computed yet. Fill in the inputs until the "
              "curve appears, then export.");
    I18n::reg("sp_exp_csv_title", "帯域スペクトルの書出", "Export band spectrum");
    I18n::reg("sp_exp_csv_ok",
              "書き出しました: %1\n%2 の %3(f) を %4 帯域 (%5 〜 %6 Hz)。"
              "図に出ている値そのものです。",
              "Written: %1\n%3(f) of %2 over %4 bands (%5 to %6 Hz). "
              "These are exactly the values shown in the plot.");
    I18n::reg("sp_drop_dnt", "間仕切壁: 送信室と受信室のレベル差 DnT (受信室の残響時間 0.5 秒)",
              "Partition: level difference DnT between the rooms (0.5 s reverberation in the receiving room)");
    I18n::reg("sp_drop_il", "設備機器囲い: 囲いの挿入損失 IL (囲いが無いときとの差)",
              "Machine enclosure: insertion loss IL (against no enclosure)");
    I18n::reg("sp_drop_duct", "ダクト: ファンから吹出口までの減衰 (音響パワーの差。部屋の影響は入りません)",
              "Duct: attenuation from the fan to the outlet (sound power; the room is not included)");
    I18n::reg("sp_drop_open", "オープンオフィス: 話者から 1 m の音と、受聴点の直接音との差",
              "Open office: direct sound at the listener against the sound 1 m from the talker");
    I18n::reg("sp_drop_speech", "会話の漏れ: 話者から 1 m の音と、壁を通った受聴室の音との差 (受聴室の残響時間 %1 秒)",
              "Speech leakage: sound behind the wall against the sound 1 m from the talker (%1 s reverberation in the listening room)");
    I18n::reg("sp_exp_aural", "🎧 可聴化 (受音側で試聴)",
              "🎧 Auralization (listen at receiver)");
    I18n::reg("sp_exp_std", "📑 規格対応書式 (ISO/ASTM)",
              "📑 Standard forms (ISO/ASTM)");
    I18n::reg("sp_impr_after_fmt", "改善後 R'w = %1 dB  (+%2 dB)",
              "R'w with improvements = %1 dB  (+%2 dB)");
    I18n::reg("sp_impr_none", "改善案を選ぶと合成 R'w への効果が出ます",
              "Select an improvement to see its effect on the combined R'w");
    I18n::reg("sp_impr_weakest_fmt",
              "▸ 合成は最も弱い経路で頭打ちになります。改善後に最も弱いのは"
              "「%1」(%2 dB) — ここを直さない限り全体はこれ以上良くなりません。",
              "▸ The combination is capped by the weakest path. After the "
              "improvements the weakest is “%1” (%2 dB); nothing else helps "
              "until that one is fixed.");
    I18n::reg("sp_impr_note",
              "▸ 改善量は各項目に書いてある値を、対応する経路の R に足して"
              "合成し直したものです (表の入力値そのものは書き換えません)。"
              "梁の弾性分離は接合部の経路として Df (壁→床→壁) に計上します。",
              "▸ Each improvement adds the stated amount to its path's R and "
              "the combination is recomputed (the values in the table itself "
              "are left alone). Elastic separation of the beams is counted "
              "against Df (wall-floor-wall) as the junction path.");
    I18n::reg("sp_uw_flank_kij",
              "経路別 R の予測 (EN 12354-1 の振動低減指数 Kij)",
              "per-path prediction of R (the EN 12354-1 vibration reduction "
              "index Kij)");
    I18n::reg("sp_uw_flank_ok",
              "経路の R と改善案 — 合成 R'w = −10log10(Σ10^(−R/10)) の入力に"
              "なります",
              "the path R values and the improvements, which feed the "
              "combination R'w = -10log10(sum 10^(-R/10))");
    return true;
}();

// ── 小物ヘルパー (mock の badge / muted / q-num 相当) ───────────────────────
const char kAcc[]  = "#0078D4";   // badge acc
const char kOk[]   = "#2E8B57";   // badge ok
const char kWarn[] = "#B45309";   // badge warn
const char kAccAcoustic[] = "#2E8B57";   // var(--acc-acoustic)

// バッジの枠色スタイルを適用する (判定バッジの OK/警告 色替えにも使う)
void styleBadge(QLabel *l, const char *color, bool big = false)
{
    l->setStyleSheet(QString("color:%1; border:1px solid %1; border-radius:3px;"
                             " padding:%2; font-weight:600;%3")
                         .arg(color, big ? "3px 10px" : "1px 6px",
                              big ? " font-size:13px;" : ""));
}

QLabel *makeBadge(const QString &text, const char *color, QWidget *parent,
                  bool big = false)
{
    auto *l = new QLabel(text, parent);
    styleBadge(l, color, big);
    return l;
}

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

QHBoxLayout *unitRow(QWidget *w, const QString &unit, QWidget *parent)
{
    auto *h = new QHBoxLayout();
    h->addWidget(w);
    h->addWidget(new QLabel(unit, parent));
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

QTableWidgetItem *checkItem(bool on)
{
    auto *it = new QTableWidgetItem;
    it->setCheckState(on ? Qt::Checked : Qt::Unchecked);
    it->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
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

// 入力テーブルの編集を有効化する (編集させたくないセルは lockItem で落とす)
void enableTableEdit(QTableWidget *t)
{
    t->setEditTriggers(QAbstractItemView::DoubleClicked |
                       QAbstractItemView::SelectedClicked |
                       QAbstractItemView::EditKeyPressed);
}

// セルを編集不可にする (textItem/numItem の既定フラグは編集可)
QTableWidgetItem *lockItem(QTableWidgetItem *it)
{
    it->setFlags(it->flags() & ~Qt::ItemIsEditable);
    return it;
}

// セルの数値を取り出す ("—" や空欄・未設定は ok=false)
double cellNum(const QTableWidget *t, int row, int col, bool *ok)
{
    const QTableWidgetItem *it = t->item(row, col);
    if (!it) { *ok = false; return 0; }
    return it->text().toDouble(ok);
}

// テキスト中の数値を先頭から最大 n 個取り出す (寸法入力の解釈に使う)
int parseNumbers(const QString &text, double *out, int n)
{
    static const QRegularExpression kNumRe(
        QStringLiteral("[0-9]+(?:[.][0-9]+)?"));
    int found = 0;
    auto mi = kNumRe.globalMatch(text);
    while (mi.hasNext() && found < n)
        out[found++] = mi.next().captured().toDouble();
    return found;
}

// 区切られた数値の列 (負の数も可)。数値でないものが混ざれば空
std::vector<double> parseList(const QString &text)
{
    std::vector<double> out;
    for (const QString &s : text.split(QRegularExpression(QStringLiteral("[,;\\s、]+")), Qt::SkipEmptyParts)) {
        bool ok = false;
        out.push_back(s.toDouble(&ok));
        if (!ok || !std::isfinite(out.back())) return {};
    }
    return out;
}

// 「L × W × H」形式から体積を返す (3 数値が揃わなければ 0)
double parseVolume(const QString &text)
{
    double d[3] = { 0, 0, 0 };
    if (parseNumbers(text, d, 3) != 3) return 0;
    if (d[0] <= 0 || d[1] <= 0 || d[2] <= 0) return 0;
    return d[0] * d[1] * d[2];
}

// ── 標準工法プリセット (間仕切壁の層構成) ───────────────────────────────────
// 層データの出所 (いずれも公表値):
//   石膏ボード GB-R : 12.5 mm の面密度 約 9.0 kg/m² (JIS A 6901) → 720 kg/m³、
//                     E ≈ 2.5 GPa、内部損失 η_int ≈ 0.015
//   グラスウール 32K: 32 kg/m³ (充填吸音材 = 空隙扱い)
//   普通コンクリート: 2400 kg/m³ (JASS 5)、E ≈ 30 GPa、η_int ≈ 0.006
//   ALC パネル      : 約 600 kg/m³ (JIS A 5416)、E ≈ 1.7 GPa、η_int ≈ 0.01
//   鋼板            : 7850 kg/m³、E = 210 GPa。制振材塗布時 η_int ≈ 0.05
// 内部損失 η_int の代表値は EN 12354-1:2000 附属書 C による。境界への振動流出
// (η_tot = η_int + m'/(485√f)) は SoundInsulation 側で加算する。
// メニュー名と「参考値」の Rw は日本建築学会「建築物の遮音性能基準と設計指針」
// 等で公表されている同種構造の代表値 — 計算値とは独立の参照値として表示する。
struct PresetLayer {
    const char *mat;
    double th;     // 厚さ [mm]
    double rho;    // 密度 [kg/m³] (<=0 → 空気層)
    double eGPa;   // ヤング率 [GPa] (<=0 → 空隙層 = 葉を分離する)
    double eta;    // 内部損失係数
};
struct WallPreset {
    const char *name;
    int  rw;           // 公表値 (参考表示のみ)
    bool decoupled;    // 葉が構造的に分離しているか (二重壁チェックの初期値)
    int  n;
    PresetLayer layers[6];
};

const WallPreset kWallPresets[] = {
    { "sp_ps_gb2gw", 50, true, 6,
      { { "sp_gypsum", 12.5, 720, 2.5, 0.015 },
        { "sp_gypsum", 12.5, 720, 2.5, 0.015 },
        { "sp_glasswool", 50, 32, 0, 0 },
        { "sp_airgap", 15, 0, 0, 0 },
        { "sp_gypsum", 12.5, 720, 2.5, 0.015 },
        { "sp_gypsum", 12.5, 720, 2.5, 0.015 } } },
    // 軽鉄間仕切はスタッドで両面が結合しているため decoupled = false
    { "sp_ps_gb1", 33, false, 3,
      { { "sp_gypsum", 12.5, 720, 2.5, 0.015 },
        { "sp_airgap", 65, 0, 0, 0 },
        { "sp_gypsum", 12.5, 720, 2.5, 0.015 } } },
    { "sp_ps_rc150", 53, true, 1, { { "sp_rc", 150, 2400, 30, 0.006 } } },
    { "sp_ps_rc200", 56, true, 1, { { "sp_rc", 200, 2400, 30, 0.006 } } },
    { "sp_ps_alc100", 40, true, 1, { { "sp_alc", 100, 600, 1.7, 0.01 } } },
};

// 既定の層構成 (mock soundproof.jsx の初期値と同一)
const PresetLayer kDefaultLayers[5] = {
    { "sp_gypsum", 12.5, 720, 2.5, 0.015 },
    { "sp_glasswool", 50, 32, 0, 0 },
    { "sp_airgap", 25, 0, 0, 0 },
    { "sp_glasswool", 50, 32, 0, 0 },
    { "sp_gypsum", 12.5, 720, 2.5, 0.015 },
};

// 層テーブルの列
enum LayerCol { LcCheck = 0, LcIndex, LcMat, LcThick, LcRho, LcSurf,
                LcYoung, LcEta, LcCount };

// 層テーブルの合計行 (一番下) を算術更新する。面密度列は
// 厚さ × 密度から再計算する (密度が数値でない層 = 空気層は質量 0)。
// 合計はチェック ON の層のみ。
void recomputeLayerTotals(QTableWidget *t)
{
    QSignalBlocker block(t);   // 計算セルの書込で itemChanged を再発火させない
    const int nLayers = t->rowCount() - 1;   // 末尾は合計
    double sumTh = 0, sumSd = 0;
    for (int r = 0; r < nLayers; ++r) {
        bool okTh = false, okRho = false;
        const double th  = cellNum(t, r, LcThick, &okTh);
        const double rho = cellNum(t, r, LcRho, &okRho);
        const bool hasSd = okTh && okRho;
        const double sd = hasSd ? th / 1000.0 * rho : 0;
        if (auto *it = t->item(r, LcSurf))
            it->setText(hasSd ? QString::number(sd, 'f', 1) : QString("—"));
        const QTableWidgetItem *chk = t->item(r, LcCheck);
        if (!chk || chk->checkState() != Qt::Checked) continue;
        if (okTh) sumTh += th;
        sumSd += sd;
    }
    if (auto *it = t->item(nLayers, LcThick))
        it->setText(QString::number(sumTh, 'g', 6));
    if (auto *it = t->item(nLayers, LcSurf))
        it->setText(QString::number(sumSd, 'f', 1));
}

// 層テーブル (チェック ON 行) から計算用の層構成を作る。
// E 欄が数値でない層は空隙 (空気層 / 充填吸音材) として扱う。
std::vector<ins::Layer> layersFromTable(const QTableWidget *t)
{
    std::vector<ins::Layer> out;
    const int nLayers = t->rowCount() - 1;
    for (int r = 0; r < nLayers; ++r) {
        const QTableWidgetItem *chk = t->item(r, LcCheck);
        if (!chk || chk->checkState() != Qt::Checked) continue;
        bool okTh = false, okRho = false, okE = false, okEta = false;
        const double th  = cellNum(t, r, LcThick, &okTh);
        const double rho = cellNum(t, r, LcRho, &okRho);
        const double e   = cellNum(t, r, LcYoung, &okE);
        const double eta = cellNum(t, r, LcEta, &okEta);
        if (!okTh || th <= 0) continue;
        ins::Layer L;
        L.thicknessM  = th / 1000.0;
        L.densityKgM3 = (okRho && rho > 0) ? rho : 0.0;
        L.cavity      = !(okE && e > 0 && L.densityKgM3 > 0);
        L.porousFill  = L.cavity && L.densityKgM3 > 0;
        L.youngsPa    = L.cavity ? 0.0 : e * 1e9;
        L.lossFactor  = (okEta && eta > 0) ? eta : 0.01;
        out.push_back(L);
    }
    return out;
}

// 層テーブルの 1 行 (欄の文字のまま)
struct LayerRow {
    bool on = true;
    QString mat, th, rho, young, eta;
};

QVector<LayerRow> presetRows(const PresetLayer *layers, int n)
{
    auto num = [](bool has, double v) {
        return has ? QString::number(v, 'g', 6) : QStringLiteral("—");
    };
    QVector<LayerRow> rows;
    for (int i = 0; i < n; ++i) {
        const PresetLayer &p = layers[i];
        rows.push_back({ true, I18n::tr(p.mat), num(true, p.th), num(p.rho > 0, p.rho),
                         num(p.eGPa > 0, p.eGPa), num(p.eGPa > 0, p.eta) });
    }
    return rows;
}

// 層テーブルを層構成で埋め直し、末尾に合計行を付ける
void populateLayerTable(QTableWidget *t, const QVector<LayerRow> &rows)
{
    const int n = int(rows.size());
    QSignalBlocker block(t);
    t->clearSpans();
    t->clearContents();
    t->setRowCount(n + 1);
    for (int i = 0; i < n; ++i) {
        t->setItem(i, LcCheck, checkItem(rows[i].on));
        t->setItem(i, LcIndex, lockItem(numItem(QString::number(i + 1))));
        t->setItem(i, LcMat, textItem(rows[i].mat));
        t->setItem(i, LcThick, numItem(rows[i].th));
        t->setItem(i, LcRho, numItem(rows[i].rho));
        t->setItem(i, LcSurf, lockItem(numItem("")));  // 面密度 = 厚さ×密度
        t->setItem(i, LcYoung, numItem(rows[i].young));
        t->setItem(i, LcEta, numItem(rows[i].eta));
    }
    // 合計行 (太字, recomputeLayerTotals が算術更新)
    t->setSpan(n, 0, 1, 3);
    auto *tot = lockItem(textItem(I18n::tr("sp_total")));
    QFont bf = tot->font();
    bf.setBold(true);
    tot->setFont(bf);
    t->setItem(n, LcCheck, tot);
    auto *tth = lockItem(numItem("")); tth->setFont(bf);
    t->setItem(n, LcThick, tth);
    t->setItem(n, LcRho, lockItem(textItem("—")));
    auto *tsd = lockItem(numItem("")); tsd->setFont(bf);
    t->setItem(n, LcSurf, tsd);
    t->setItem(n, LcYoung, lockItem(textItem("—")));
    t->setItem(n, LcEta, lockItem(textItem("—")));
    recomputeLayerTotals(t);
}

// 表のいまの層
QVector<LayerRow> layerRows(const QTableWidget *t)
{
    QVector<LayerRow> rows;
    for (int r = 0; r < t->rowCount() - 1; ++r)
        rows.push_back({ t->item(r, LcCheck)->checkState() == Qt::Checked,
                         t->item(r, LcMat)->text(), t->item(r, LcThick)->text(),
                         t->item(r, LcRho)->text(), t->item(r, LcYoung)->text(),
                         t->item(r, LcEta)->text() });
    return rows;
}

// 「層を追加」で入れる層 (標準工法プリセットと同じ値)
const PresetLayer kNewLayers[] = {
    { "sp_gypsum", 12.5, 720, 2.5, 0.015 },
    { "sp_glasswool", 50, 32, 0, 0 },
    { "sp_airgap", 25, 0, 0, 0 },
    { "sp_rc", 150, 2400, 30, 0.006 },
    { "sp_alc", 100, 600, 1.7, 0.01 },
};

// 材質名は画面の言語で変わるので、用意してある材質は符号で書く
const char *const kLayerMaterials[] = { "gypsum", "glasswool", "airgap", "rc", "alc" };

QJsonArray layersToJson(const QVector<LayerRow> &rows)
{
    QJsonArray a;
    for (const LayerRow &row : rows) {
        QJsonObject o{ { "on", row.on }, { "thickness_mm", row.th }, { "density", row.rho },
                       { "young_GPa", row.young }, { "eta", row.eta } };
        for (const char *m : kLayerMaterials)
            if (row.mat == I18n::tr(QByteArray("sp_") + m)) o["material"] = QLatin1String(m);
        if (!o.contains("material")) o["name"] = row.mat;
        a.append(o);
    }
    return a;
}

// 読めなければ空
QVector<LayerRow> layersFromJson(const QJsonValue &v)
{
    QVector<LayerRow> rows;
    const QJsonArray a = v.toArray();
    if (a.size() > 100) return {};
    for (const QJsonValue &x : a) {
        const QJsonObject o = x.toObject();
        LayerRow row;
        row.on = o.value("on").toBool(true);
        row.mat = o.value("name").toString();
        const QString code = o.value("material").toString();
        for (const char *m : kLayerMaterials)
            if (code == QLatin1String(m)) row.mat = I18n::tr(QByteArray("sp_") + m);
        if (row.mat.isEmpty()) row.mat = code;      // 新しい版の材質
        const struct { const char *key; QString *to; } cells[] = {
            { "thickness_mm", &row.th }, { "density", &row.rho },
            { "young_GPa", &row.young }, { "eta", &row.eta } };
        for (const auto &c : cells) {
            if (!o.value(QLatin1String(c.key)).isString()) return {};
            *c.to = o.value(QLatin1String(c.key)).toString();
        }
        rows.push_back(row);
    }
    return rows;
}

// ── ダクト用 ────────────────────────────────────────────────────────────────
// オクターブ帯域 63〜4000 Hz (NC 評価と同じ 7 帯域)
const double kOctHz[7] = { 63, 125, 250, 500, 1000, 2000, 4000 };
// A 特性の補正値 [dB] (IEC 61672-1)
const double kAWeight[7] = { -26.2, -16.1, -8.6, -3.2, 0.0, 1.2, 1.0 };
// ダクト内貼りの既定吸音率: 50 mm グラスウール 32K (剛壁裏打ち) の
// 公表ランダム入射吸音率の代表値。編集可の入力として表に流し込む。
const double kLiningAlpha[7] = { 0.10, 0.25, 0.65, 0.90, 0.98, 0.99, 0.99 };
} // namespace

// ── SoundproofTab ───────────────────────────────────────────────────────────
SoundproofTab::SoundproofTab(Project *project, QWidget *parent)
    : QScrollArea(parent), m_p(project)
{
    auto *body = new QWidget(this);
    auto *v = new QVBoxLayout(body);
    v->setContentsMargins(8, 8, 8, 8);
    v->setSpacing(8);

    // 解析シナリオ (カード式セレクタ)
    auto *ss = new SectionBox(I18n::tr("sp_scenario_section"), body);
    ss->vbox()->addWidget(makeHint(I18n::tr("sp_scenario_hint"), ss));
    auto *grid = new QGridLayout();
    grid->setSpacing(6);
    m_scenarioGroup = new QButtonGroup(this);
    m_scenarioGroup->setExclusive(true);
    struct Sc { const char *icon; const char *name; const char *desc;
                const char *std; };
    static const Sc kSc[8] = {
        { "▥", "sp_sc_partition", "sp_sc_partition_d", "ASTM E90 / ISO 10140-2" },
        { "▤", "sp_sc_facade",    "sp_sc_facade_d",  "ISO 717-1 (C_tr) / EN 12354-3" },
        { "▭", "sp_sc_floor",     "sp_sc_floor_d",     "ISO 10140-3 / ASTM E492" },
        { "⌐", "sp_sc_flank",     "sp_sc_flank_d",     "EN 12354-1" },
        { "⫼", "sp_sc_duct",      "sp_sc_duct_d",      "VDI 2081 / ASHRAE" },
        { "⚙", "sp_sc_machine",   "sp_sc_machine_d",   "ISO 11546" },
        { "♻", "sp_sc_reverb",    "sp_sc_reverb_d",    "ISO 3382-2 / JIS A 1417" },
        { "🗣", "sp_sc_speech",    "sp_sc_speech_d",    "ASTM E1130 / ANSI S3.5" },
    };
    for (int i = 0; i < 8; ++i) {
        auto *b = new QPushButton(
            QString::fromUtf8(kSc[i].icon) + " " + I18n::tr(kSc[i].name) + "\n"
                + I18n::tr(kSc[i].desc) + "\n" + QString::fromUtf8(kSc[i].std),
            ss);
        b->setCheckable(true);
        b->setStyleSheet("text-align:left; padding:6px 10px;");
        m_scenarioGroup->addButton(b, i);
        grid->addWidget(b, i / 2, i % 2);
    }
    ss->vbox()->addLayout(grid);
    v->addWidget(ss);

    // 入力の控え。ページを作りながら登録し、そのときの値を既定とする。
    // ほかの画面はこの入力を使わないので、1 文字ごとに touch() で全部の画面を
    // 描き直さず、未保存の印だけを付ける
    m_saved.reset(new SavedInputs([this] {
        QJsonObject &saved = m_p->acoustic().soundproof;
        const QJsonObject now = m_saved->collect(saved);
        if (now == saved) return;
        saved = now;
        m_p->setModified(true);
    }));
    // シナリオ別ページ
    m_stack = new QStackedWidget(body);
    // シナリオ毎の控え (ページ数と同じ長さ。ページを足したらここも足す)
    m_spectra.resize(8);
    m_drops.resize(8);
    m_stack->addWidget(buildPartitionPage());   // 0 partition
    m_stack->addWidget(buildFacadePage());      // 1 facade
    m_stack->addWidget(buildFloorPage());       // 2 floor
    m_stack->addWidget(buildFlankingPage());    // 3 flanking
    m_stack->addWidget(buildDuctPage());        // 4 duct
    m_stack->addWidget(buildMachinePage());     // 5 machine
    m_stack->addWidget(buildReverbPage());      // 6 reverb
    m_stack->addWidget(buildSpeechPage());      // 7 speech
    v->addWidget(m_stack);

    // 出力 (全シナリオ共通)。**押せない理由は 2 つとも別**なので、まとめて
    // 同じ理由にしない (「同梱データが無い」で括ると、実際には帯域スペクトル
    // という出せるものがあることが見えなくなる)
    auto *se = new SectionBox(I18n::tr("sp_export_section"), body);
    auto *he = new QHBoxLayout();
    auto *repBtn   = new QPushButton(I18n::tr("sp_exp_report"), se);
    auto *csvBtn   = new QPushButton(I18n::tr("sp_exp_csv"), se);
    auto *stdBtn   = new QPushButton(I18n::tr("sp_exp_std"), se);
    repBtn->setToolTip(I18n::tr("sp_rep_tip"));
    connect(repBtn, &QPushButton::clicked, this, [this] {
        tabreport::exportTab(this, *m_p, I18n::tr("sp_rep_title"),
                             QStringLiteral("soundproof"));
    });
    // ISO/ASTM の報告書式は有償規格の書式そのもので、参照できる公開仕様が無い
    tabhelp::markNotImplemented(stdBtn, I18n::tr(tabhelp::notimpl::kFormat));
    csvBtn->setToolTip(I18n::tr("sp_exp_csv_tip"));
    connect(csvBtn, &QPushButton::clicked, this,
            &SoundproofTab::exportSpectrumCsv);
    for (QPushButton *b : { repBtn, csvBtn, stdBtn })
        he->addWidget(b);
    he->addStretch(1);
    se->vbox()->addLayout(he);
    auto *sl = new SectionBox(I18n::tr("sp_exp_aural"), body);
    sl->vbox()->addWidget(new ReceivedSoundPanel(m_p, [this] {
        const int page = m_stack->currentIndex();
        return page >= 0 && page < m_drops.size() ? m_drops[page] : SoundDrop();
    }, sl));
    v->addWidget(sl);
    v->addWidget(se);

    v->addStretch(1);
    setWidget(body);
    setWidgetResizable(true);
    setFrameShape(QFrame::NoFrame);

    connect(m_scenarioGroup, &QButtonGroup::idClicked, this, [this](int id) {
        showScenario(id);
        m_saved->edited(QStringLiteral("scenario"));
    });
    static const QStringList kPages = { "partition", "facade", "floor", "flanking",
                                        "duct", "machine", "reverb", "speech" };
    m_saved->add("scenario", [this] { return QJsonValue(kPages.value(m_scenario)); },
                 [this](const QJsonValue &j) {
        const int id = int(kPages.indexOf(j.toString()));
        if (id < 0) return false;
        showScenario(id);
        return true;
    });

    connect(project, &Project::loaded, this, &SoundproofTab::refresh);
    refresh();
}

SoundproofTab::~SoundproofTab() = default;

void SoundproofTab::refresh()
{
    m_saved->restore(m_p->acoustic().soundproof);
    showScenario(m_scenario);
}

void SoundproofTab::showScenario(int id)
{
    m_scenario = id;
    if (auto *b = m_scenarioGroup->button(id))
        b->setChecked(true);
    m_stack->setCurrentIndex(id);
}

// ── 間仕切壁 (Airborne) ─────────────────────────────────────────────────────


// ── .dxf から仕切壁面積 S を読む ──────────────────────────────────────────
// 読み取りは io/DxfOutline (ENTITIES の LINE / LWPOLYLINE だけ)。ここは
// 単位と輪郭の選択を利用者に決めてもらい、結果と**読まなかったもの**を
// 画面に出すだけにする。図面を全部理解したように見せない。
// 表示中のシナリオの帯域スペクトルを CSV で書き出す。
// **図を描いたときに控えた値をそのまま書く** (書出のために計算し直さないので、
// 図と CSV が食い違うことがない)。
void SoundproofTab::exportSpectrumCsv()
{
    const int page = m_stack ? m_stack->currentIndex() : -1;
    const bool hasSpectrum = (page == 0 || page == 1 || page == 5);   // 間仕切壁 / 外壁・窓 / 機器囲い
    if (!hasSpectrum) {
        // どのシナリオなら出せるのかまで書く (押せない理由を残さない)
        QMessageBox::information(this, I18n::tr("sp_exp_csv_title"),
                                 I18n::tr("sp_exp_csv_none"));
        return;
    }
    const io::BandSpectrum spec =
        (page >= 0 && page < m_spectra.size()) ? m_spectra[page]
                                               : io::BandSpectrum();
    const QString csv = io::buildBandSpectrumCsv(spec);
    if (csv.isEmpty()) {
        // 曲線が出ていない = 入力が足りない。空のファイルを作らない
        QMessageBox::information(this, I18n::tr("sp_exp_csv_title"),
                                 I18n::tr("sp_exp_csv_empty"));
        return;
    }
    const QString path = tabhelp::saveTextFile(
        this, I18n::tr("sp_exp_csv_title"), QStringLiteral("spectrum.csv"),
        QStringLiteral("CSV (*.csv);;") + I18n::tr("flt_all"), csv);
    if (path.isEmpty()) return;      // 取り消し / 失敗 — 成功を名乗らない
    QMessageBox::information(
        this, I18n::tr("sp_exp_csv_title"),
        I18n::tr("sp_exp_csv_ok")
            .arg(QFileInfo(path).fileName(), spec.scenario, spec.quantity,
                 QString::number(spec.freqHz.size()),
                 QString::number(spec.freqHz.first(), 'g', 4),
                 QString::number(spec.freqHz.last(), 'g', 4)));
}

void SoundproofTab::importDxfArea(QLineEdit *areaEdit, QLabel *status)
{
    if (!areaEdit || !status) return;
    // 自動実行 (--screenshot) では**モーダルを一切出さない**。押す人が居ない
    // ので、開けば待ち続けて CI が診断なしにタイムアウトする (過去に
    // 読み込み失敗の QMessageBox で 6 分 40 秒ハングした前例がある)。
    // 取込は単位と輪郭の選択に対話が要るので、自動実行では行わない
    if (MainWindow::automation()) {
        status->setVisible(true);
        status->setText(I18n::tr("sp_dxf_auto"));
        return;
    }
    const QString path = QFileDialog::getOpenFileName(
        this, I18n::tr("sp_dxf_title"), QString(), I18n::tr("sp_dxf_filter"));
    if (path.isEmpty()) return;

    ofd::DxfOutline dxf;
    QString err;
    if (!ofd::loadDxfOutline(path, &dxf, &err)) {
        status->setVisible(true);
        status->setText(I18n::tr("sp_dxf_fail").arg(err));
        return;
    }
    if (dxf.loops.isEmpty()) {
        status->setVisible(true);
        status->setText(I18n::tr("sp_dxf_noloop")
                            .arg(dxf.lineSegments)
                            .arg(dxf.openPolylines)
                            .arg(dxf.skippedEntities));
        return;
    }

    // 単位。$INSUNITS があればそれを使い、無ければ選ばせる
    // (推測で m とみなすと面積が 10^6 倍ずれる)
    ofd::DxfUnit unit = dxf.unit;
    if (unit == ofd::DxfUnit::Unknown) {
        const QStringList names{ "mm", "cm", "m", "inch", "ft" };
        bool ok = false;
        const QString pick = QInputDialog::getItem(
            this, I18n::tr("sp_dxf_title"), I18n::tr("sp_dxf_unit_ask"),
            names, 0, false, &ok);
        if (!ok) return;
        const int idx = names.indexOf(pick);
        static const ofd::DxfUnit kUnits[5] = {
            ofd::DxfUnit::Millimeter, ofd::DxfUnit::Centimeter,
            ofd::DxfUnit::Meter, ofd::DxfUnit::Inch, ofd::DxfUnit::Foot };
        unit = kUnits[qBound(0, idx, 4)];
    }
    const double k = ofd::dxfUnitToMeter(unit);
    if (k <= 0.0) return;

    // 輪郭が複数あるならどれが仕切壁かは図面からは決まらないので選ばせる
    int sel = 0;
    if (dxf.loops.size() > 1) {
        QStringList items;
        for (int i = 0; i < dxf.loops.size(); ++i)
            items << I18n::tr("sp_dxf_loop_item")
                         .arg(i + 1)
                         .arg(QString::number(dxf.loops[i].area * k * k,
                                              'f', 3))
                         .arg(dxf.loops[i].x.size());
        bool ok = false;
        const QString pick = QInputDialog::getItem(
            this, I18n::tr("sp_dxf_title"), I18n::tr("sp_dxf_pick"),
            items, 0, false, &ok);
        if (!ok) return;
        sel = qMax(0, items.indexOf(pick));
    }

    const ofd::DxfLoop &lp = dxf.loops[sel];
    const double area = lp.area * k * k;      // 図面単位² → m²
    status->setVisible(true);
    if (!(area > 0.0)) {
        status->setText(I18n::tr("sp_dxf_zero"));
        return;
    }
    areaEdit->setText(QString::number(area, 'f', 3));

    QString msg = I18n::tr("sp_dxf_done")
                      .arg(QString::number(area, 'f', 3),
                           QLatin1String(ofd::dxfUnitName(unit)))
                      .arg(sel + 1)
                      .arg(dxf.loops.size());
    if (lp.arcVertices > 0)
        msg += I18n::tr("sp_dxf_arc").arg(lp.arcVertices);
    if (dxf.skippedEntities > 0 || dxf.lineSegments > 0)
        msg += I18n::tr("sp_dxf_rest")
                   .arg(dxf.skippedEntities).arg(dxf.lineSegments);
    status->setText(msg);
    emit areaEdit->editingFinished();     // 評価結果を再計算させる
}

QWidget *SoundproofTab::buildPartitionPage()
{
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(8);

    // 送信室・受信室 (体積は寸法入力から計算する)
    auto *sr = new SectionBox(I18n::tr("sp_rooms_section"), page);
    auto *srcEdit = new QLineEdit(I18n::tr("sp_src_room_def"), sr);
    auto *srcVol = new QLabel(sr);
    auto *h1 = new QHBoxLayout();
    h1->addWidget(srcEdit, 1);
    h1->addWidget(srcVol);
    sr->form()->addRow(I18n::tr("sp_src_room"), h1);
    auto *rcvEdit = new QLineEdit(I18n::tr("sp_rcv_room_def"), sr);
    auto *rcvVol = new QLabel(sr);
    auto *h2 = new QHBoxLayout();
    h2->addWidget(rcvEdit, 1);
    h2->addWidget(rcvVol);
    sr->form()->addRow(I18n::tr("sp_rcv_room"), h2);
    auto *areaEdit = numEdit("12.15", sr);
    sr->form()->addRow(I18n::tr("sp_wall_area"), unitRow(areaEdit, "m²", sr));
    v->addWidget(sr);

    // 壁構造 (層テーブル)
    auto *sb = new SectionBox(I18n::tr("sp_build_section"), page);
    sb->vbox()->addWidget(makeHint(I18n::tr("sp_build_hint"), sb));
    auto *t = makeTable({ "", "#", I18n::tr("sp_h_material"),
                          I18n::tr("sp_h_thick"), I18n::tr("sp_h_density"),
                          I18n::tr("sp_h_surfdens"), I18n::tr("sp_h_young"),
                          I18n::tr("sp_h_eta") }, 0, sb, 230);
    t->setObjectName(QStringLiteral("spLayers"));
    enableTableEdit(t);   // 材質/厚さ/密度/E/η は編集可 (面密度・合計は計算列)
    populateLayerTable(t, presetRows(kDefaultLayers, 5));
    sb->vbox()->addWidget(t);
    auto *hl = new QHBoxLayout();
    auto *addBtn = new QPushButton(I18n::tr("sp_add_layer"), sb);
    addBtn->setToolTip(I18n::tr("sp_add_layer_tip"));
    auto *delBtn = new QPushButton(I18n::tr("sp_del_layer"), sb);
    auto *upBtn = new QPushButton(I18n::tr("sp_layer_up"), sb);
    auto *downBtn = new QPushButton(I18n::tr("sp_layer_down"), sb);
    addBtn->setObjectName(QStringLiteral("spLayerAdd"));
    delBtn->setObjectName(QStringLiteral("spLayerDel"));
    upBtn->setObjectName(QStringLiteral("spLayerUp"));
    downBtn->setObjectName(QStringLiteral("spLayerDown"));
    for (QPushButton *b : { addBtn, delBtn, upBtn, downBtn }) hl->addWidget(b);
    hl->addStretch(1);
    sb->vbox()->addLayout(hl);
    auto *hb = new QHBoxLayout();
    auto *presetBtn = new QPushButton(I18n::tr("sp_preset_btn"), sb);
    hb->addWidget(presetBtn);
    auto *dxfBtn = new QPushButton(I18n::tr("sp_dxf_btn"), sb);
    hb->addWidget(dxfBtn);
    hb->addStretch(1);
    // 参考値 (同種構造の公表 Rw)。計算値は評価結果セクションに出す。
    auto *rwRefLabel = new QLabel(I18n::tr("sp_rw_ref_none"), sb);
    hb->addWidget(rwRefLabel);
    sb->vbox()->addLayout(hb);
    // .dxf 取込の結果 (何をどう読んだか)。読めなかったものも必ず出す
    auto *dxfStatus = new QLabel(sb);
    dxfStatus->setWordWrap(true);
    dxfStatus->setStyleSheet("font-size:11px; color:palette(mid);");
    dxfStatus->setVisible(false);
    sb->vbox()->addWidget(dxfStatus);
    connect(dxfBtn, &QPushButton::clicked, this,
            [this, areaEdit, dxfStatus] { importDxfArea(areaEdit, dxfStatus); });
    v->addWidget(sb);

    // ディテール
    auto *sd = new SectionBox(I18n::tr("sp_detail_section"), page);
    auto *doubleChk = makeCheck(I18n::tr("sp_det_double"), true, sd);
    sd->vbox()->addWidget(doubleChk);
    auto *dampChk = makeCheck(I18n::tr("sp_det_damp"), false, sd);
    sd->vbox()->addWidget(dampChk);
    auto *resilChk = makeCheck(I18n::tr("sp_det_resil"), false, sd);
    sd->vbox()->addWidget(resilChk);
    auto *hSeal = new QHBoxLayout();
    auto *sealChk = makeCheck(I18n::tr("sp_det_seal"), true, sd);
    hSeal->addWidget(sealChk);
    hSeal->addWidget(new QLabel(I18n::tr("sp_det_seal_note"), sd));
    hSeal->addStretch(1);
    sd->vbox()->addLayout(hSeal);
    auto *gapEdit = numEdit("0", sd);
    gapEdit->setObjectName("wallGap");
    sealChk->setObjectName("wallSeal");
    sd->form()->addRow(I18n::tr("sp_det_gap"), unitRow(gapEdit, "cm²", sd));
    auto *doorEdit = numEdit("0", sd);
    doorEdit->setObjectName("wallDoor");
    sd->form()->addRow(I18n::tr("sp_det_door"), unitRow(doorEdit, "m²", sd));
    auto *doorMassEdit = numEdit("", sd);
    doorMassEdit->setObjectName("wallDoorMass");
    sd->form()->addRow(I18n::tr("sp_det_door_mass"), unitRow(doorMassEdit, "kg/m²", sd));
    auto *outletChk = makeCheck(I18n::tr("sp_det_outlet"), false, sd);
    sd->vbox()->addWidget(outletChk);
    auto *hFrame = new QHBoxLayout();
    auto *frameChk = makeCheck(I18n::tr("sp_det_yes"), false, sd);
    hFrame->addWidget(frameChk);
    hFrame->addWidget(new QLabel(I18n::tr("sp_det_frame_note"), sd));
    hFrame->addStretch(1);
    sd->form()->addRow(I18n::tr("sp_det_frame"), hFrame);
    // 計算に効く項目と効かない項目を明示する (絶対規則 5)
    sd->vbox()->addWidget(makeHint(I18n::tr("sp_det_wired_note"), sd));
    v->addWidget(sd);

    // 音響透過損失 R(f) — 層構成からの計算結果
    auto *st = new SectionBox(I18n::tr("sp_tl_section"), page);
    auto *plot = new MiniPlot(st);
    plot->setLabels(I18n::tr("ax_freq_log"), "R [dB]");
    plot->setXTickPow10(true);
    plot->setYRange(0, 90);
    plot->setMinimumHeight(120);
    st->vbox()->addWidget(plot);
    auto *modelLbl = makeHint(QString(), st);
    modelLbl->setObjectName("wallModel");
    st->vbox()->addWidget(modelLbl);
    auto *warnLbl = makeHint(QString(), st);
    warnLbl->setStyleSheet(QString("color:%1;").arg(kWarn));
    st->vbox()->addWidget(warnLbl);
    st->vbox()->addWidget(makeHint(I18n::tr("sp_tl_scope"), st));
    v->addWidget(st);

    // シングルナンバー評価
    auto *sg = new SectionBox(I18n::tr("sp_rating_section"), page);
    auto *hBadge = new QHBoxLayout();
    auto *rwBadge = makeBadge(QString(), kAcc, sg, true);
    auto *stcBadge = makeBadge(QString(), kAcc, sg, true);
    rwBadge->setObjectName("wallRw");
    hBadge->addWidget(rwBadge);
    hBadge->addWidget(stcBadge);
    hBadge->addStretch(1);
    sg->vbox()->addLayout(hBadge);
    auto *rt = makeTable({ I18n::tr("sp_h_metric"), I18n::tr("sp_h_value"),
                           I18n::tr("sp_h_meaning") }, 6, sg, 200);
    struct Rating { const char *metric; bool trMetric; const char *meaning; };
    static const Rating kRatings[6] = {
        { "Rw",       false, "sp_m_rw"    },
        { "STC",      false, "sp_m_stc"   },
        { "sp_r_c",   true,  "sp_m_c"     },
        { "sp_r_ctr", true,  "sp_m_ctr"   },
        { "Rw+Ctr",   false, "sp_m_rwctr" },
        { "DnT,w",    false, "sp_m_dntw"  },
    };
    for (int i = 0; i < 6; ++i) {
        rt->setItem(i, 0, textItem(kRatings[i].trMetric
                                       ? I18n::tr(kRatings[i].metric)
                                       : QString::fromUtf8(kRatings[i].metric)));
        rt->setItem(i, 1, numItem("—"));
        rt->setItem(i, 2, textItem(I18n::tr(kRatings[i].meaning)));
    }
    sg->vbox()->addWidget(rt);
    sg->vbox()->addWidget(makeHint(I18n::tr("sp_rating_note"), sg));
    auto *hu = new QHBoxLayout();
    hu->addWidget(new QLabel(I18n::tr("sp_use_hint"), sg));
    hu->addWidget(makeBadge(I18n::tr("sp_use_hosp"), kOk, sg));
    hu->addWidget(makeBadge(I18n::tr("sp_use_dwell"), kOk, sg));
    hu->addWidget(makeBadge(I18n::tr("sp_use_office"), kWarn, sg));
    hu->addStretch(1);
    sg->vbox()->addLayout(hu);
    v->addWidget(sg);

    // ── 再計算 (層構成 → R(f) → Rw/STC/C/Ctr/DnT,w) ──────────────────────
    auto rate = [this, t, doubleChk, plot, modelLbl, warnLbl, rwBadge, stcBadge,
                      rt, srcEdit, srcVol, rcvEdit, rcvVol, areaEdit, sealChk, gapEdit, doorEdit, doorMassEdit]() {
        gapEdit->setEnabled(!sealChk->isChecked());
        // 室容積 (寸法テキストの先頭 3 数値を L×W×H [m] とみなす)
        const double vSrc = parseVolume(srcEdit->text());
        const double vRcv = parseVolume(rcvEdit->text());
        m_talkerVolume = vSrc;
        srcVol->setText(vSrc > 0 ? I18n::tr("sp_vol_fmt")
                                       .arg(QString::number(vSrc, 'f', 1))
                                 : QString("—"));
        rcvVol->setText(vRcv > 0 ? I18n::tr("sp_vol_fmt")
                                       .arg(QString::number(vRcv, 'f', 1))
                                 : QString("—"));

        const std::vector<ins::Layer> layers = layersFromTable(t);
        ins::TlResult tl =
            ins::transmissionLoss(layers, doubleChk->isChecked());

        auto clearAll = [&](const char *why = "sp_tl_none") {
            plot->setSeries({});
            m_spectra[0] = io::BandSpectrum();
            m_drops[0] = SoundDrop();
            modelLbl->setText(I18n::tr(why));
            warnLbl->clear();
            rwBadge->setText("Rw = —");
            stcBadge->setText("STC —");
            for (int i = 0; i < 6; ++i)
                if (auto *it = rt->item(i, 1)) it->setText("—");
        };
        if (!tl.valid) { clearAll(); return; }

        // 扉と隙間 (壁の面積の一部)。足りない入力は、無いことにせず未計算にする
        bool okGap = true, okDoor = false, okMass = false, okWall = false;
        const double gap = sealChk->isChecked() ? 0.0 : gapEdit->text().toDouble(&okGap) * 1e-4;
        const double door = doorEdit->text().toDouble(&okDoor);
        const double doorMass = doorMassEdit->text().toDouble(&okMass);
        const double wallArea = areaEdit->text().toDouble(&okWall);
        if (!okGap || !(gap >= 0.0)) { clearAll("sp_weak_need_gap"); return; }
        if (!okDoor || !(door >= 0.0) || (door > 0.0 && !(okMass && doorMass > 0.0))) { clearAll("sp_weak_need_door"); return; }
        const bool weak = gap > 0.0 || door > 0.0;
        if (weak && !(okWall && wallArea > gap + door)) { clearAll("sp_weak_need_area"); return; }
        MiniSeries bare;                                   // 壁だけの曲線
        QString weakText;
        if (weak) {
            bare.color = QColor("#888888");
            bare.dashed = true;
            weakText = QLatin1Char('\n') + I18n::tr("sp_weak_fmt").arg(door).arg(gap * 1e4)
                                               .arg(ins::weightedReduction(tl.R).value);
            for (int i = 0; i < ins::kNumBands; ++i) {
                bare.pts.push_back({ std::log10(ins::kThirdOctaveHz[i]), tl.R[i] });
                const double areas[3] = { wallArea - gap - door, door, gap };
                const double R[3] = { tl.R[i], ins::fieldIncidenceMassLaw(ins::kThirdOctaveHz[i], doorMass), 0.0 };
                tl.R[i] = ins::compositeReduction(areas, R, 3);
            }
        }

        MiniSeries s;
        s.color = QColor(kAccAcoustic);
        io::BandSpectrum spec;
        spec.scenario = I18n::tr("sp_sc_partition");
        spec.quantity = QStringLiteral("R");
        for (int i = 0; i < ins::kNumBands; ++i) {
            s.pts.push_back({ std::log10(ins::kThirdOctaveHz[i]), tl.R[i] });
            // 図と同じ値をそのまま控える (書出のために計算し直さない)
            spec.freqHz.push_back(ins::kThirdOctaveHz[i]);
            spec.value.push_back(tl.R[i]);
        }
        if (weak) plot->setSeries({ bare, s });
        else plot->setSeries({ s });
        m_spectra[0] = spec;

        if (tl.model == ins::ModelDoubleLeaf) {
            modelLbl->setText(
                I18n::tr("sp_tl_model_double")
                    .arg(QString::number(tl.leafMass[0], 'f', 1),
                         QString::number(tl.leafMass[1], 'f', 1),
                         QString::number(tl.cavityDepthM * 1000.0, 'f', 0),
                         QString::number(tl.massAirMassHz, 'f', 0),
                         QString::number(tl.limitingHz, 'f', 0)));
        } else {
            modelLbl->setText(
                tl.leafCriticalHz[0] > 0
                    ? I18n::tr("sp_tl_model_single")
                          .arg(QString::number(tl.surfaceMass, 'f', 1),
                               QString::number(tl.leafCriticalHz[0], 'f', 0),
                               QString::number(tl.lossFactor500, 'f', 3))
                    : I18n::tr("sp_tl_fc_none"));
        }
        if (weak) modelLbl->setText(modelLbl->text() + weakText);
        QStringList warn;
        if (tl.model == ins::ModelDoubleLeaf) {
            warn << I18n::tr("sp_tl_scope_double");
            if (!tl.cavityAbsorbed) warn << I18n::tr("sp_tl_no_fill");
        }
        if (tl.reducedToTwoLeaves) warn << I18n::tr("sp_tl_reduced");
        warnLbl->setText(warn.join("\n"));

        const ins::RatingResult rw  = ins::weightedReduction(tl.R);
        const ins::RatingResult stc = ins::soundTransmissionClass(tl.R);
        rwBadge->setText(rw.valid ? QString("Rw = %1 dB").arg(rw.value)
                                  : QString("Rw = —"));
        stcBadge->setText(stc.valid ? QString("STC %1").arg(stc.value)
                                    : QString("STC —"));
        bool okC = false, okCtr = false;
        const int C   = rw.valid ? ins::spectrumAdaptation(tl.R, ins::SpectrumPink,
                                                           rw.value, &okC) : 0;
        const int Ctr = rw.valid ? ins::spectrumAdaptation(tl.R,
                                                           ins::SpectrumTraffic,
                                                           rw.value, &okCtr) : 0;
        bool okArea = false;
        const double S = areaEdit->text().toDouble(&okArea);
        const bool okDnT = rw.valid && okArea && S > 0 && vRcv > 0;
        const double dnt = okDnT
            ? ins::standardizedLevelDifference(rw.value, vRcv, S) : 0;
        // 試聴に使う、2 室のレベル差 (残響 0.5 秒の受音室)。DnT,w と同じ式を帯域ごとに使う
        m_drops[0] = SoundDrop();
        if (okArea && S > 0 && vRcv > 0) {
            m_drops[0].what = I18n::tr("sp_drop_dnt");
            m_drops[0].reverb_s = 0.5;
            for (int i = 0; i < ins::kNumBands; ++i) {
                m_drops[0].bandHz.push_back(ins::kThirdOctaveHz[i]);
                m_drops[0].drop_dB.push_back(ins::standardizedLevelDifference(tl.R[i], vRcv, S));
            }
        }

        const QString vals[6] = {
            rw.valid  ? QString("%1 dB").arg(rw.value)  : QString("—"),
            stc.valid ? QString::number(stc.value)      : QString("—"),
            okC       ? QString::number(C)              : QString("—"),
            okCtr     ? QString::number(Ctr)            : QString("—"),
            (rw.valid && okCtr) ? QString("%1 dB").arg(rw.value + Ctr)
                                : QString("—"),
            okDnT ? QString("%1 dB").arg(QString::number(dnt, 'f', 1))
                  : QString("—"),
        };
        for (int i = 0; i < 6; ++i)
            if (auto *it = rt->item(i, 1)) it->setText(vals[i]);
    };
    auto recompute = [this, rate] {
        rate();
        if (m_wallChanged) m_wallChanged();
    };

    // 層構成を入れ替える。標準工法のままなら、その公表値も出す
    auto setRows = [t, rwRefLabel, recompute](const QVector<LayerRow> &rows) {
        populateLayerTable(t, rows);
        rwRefLabel->setText(I18n::tr("sp_rw_ref_none"));
        const QJsonArray now = layersToJson(rows);
        for (const WallPreset &p : kWallPresets)
            if (layersToJson(presetRows(p.layers, p.n)) == now)
                rwRefLabel->setText(I18n::tr("sp_rw_ref_fmt").arg(p.rw));
        recompute();
    };

    // 標準工法プリセット: 層構成を書込み、二重壁チェックも切替える
    auto *presetMenu = new QMenu(presetBtn);
    for (const WallPreset &preset : kWallPresets) {
        const WallPreset *p = &preset;   // 静的配列要素 → ポインタで値キャプチャ
        presetMenu->addAction(I18n::tr(p->name), this, [this, doubleChk, setRows, p]() {
            setRows(presetRows(p->layers, p->n));
            doubleChk->setChecked(p->decoupled);
            m_saved->edited(QStringLiteral("partition.layers"));
        });
    }
    presetBtn->setMenu(presetMenu);
    connect(t, &QTableWidget::itemChanged, this,
            [t, rwRefLabel, recompute](QTableWidgetItem *) {
                recomputeLayerTotals(t);
                // 手動編集後はプリセットの公表値と一致しなくなる
                rwRefLabel->setText(I18n::tr("sp_rw_ref_none"));
                recompute();
            });
    for (QCheckBox *c : { doubleChk, sealChk })
        connect(c, &QCheckBox::toggled, this, [recompute](bool) { recompute(); });
    for (QLineEdit *e : { srcEdit, rcvEdit, areaEdit, gapEdit, doorEdit, doorMassEdit })
        connect(e, &QLineEdit::textChanged, this,
                [recompute](const QString &) { recompute(); });
    recompute();

    // 層の追加・削除・並べ替え
    auto updateButtons = [t, delBtn, upBtn, downBtn] {
        const int n = t->rowCount() - 1, r = t->currentRow();
        const bool layer = r >= 0 && r < n;
        delBtn->setEnabled(layer && n > 1);      // 層の無い壁は計算できない
        upBtn->setEnabled(layer && r > 0);
        downBtn->setEnabled(layer && r < n - 1);
    };
    auto change = [this, t, setRows, updateButtons](const QVector<LayerRow> &rows, int select) {
        setRows(rows);
        t->setCurrentCell(select, LcMat);
        updateButtons();
        m_saved->edited(QStringLiteral("partition.layers"));
    };
    auto *addMenu = new QMenu(addBtn);
    for (const PresetLayer &layer : kNewLayers) {
        const PresetLayer *p = &layer;
        addMenu->addAction(I18n::tr(p->mat), this, [t, change, p] {
            QVector<LayerRow> rows = layerRows(t);
            const int r = t->currentRow();
            const int at = r >= 0 && r < rows.size() ? r + 1 : int(rows.size());
            rows.insert(at, presetRows(p, 1).first());
            change(rows, at);
        });
    }
    addBtn->setMenu(addMenu);
    connect(delBtn, &QPushButton::clicked, this, [t, change] {
        QVector<LayerRow> rows = layerRows(t);
        const int r = t->currentRow();
        rows.removeAt(r);
        change(rows, std::min(r, int(rows.size()) - 1));
    });
    for (QPushButton *b : { upBtn, downBtn }) {
        const int step = b == upBtn ? -1 : 1;
        connect(b, &QPushButton::clicked, this, [t, change, step] {
            QVector<LayerRow> rows = layerRows(t);
            const int r = t->currentRow();
            rows.swapItemsAt(r, r + step);
            change(rows, r + step);
        });
    }
    connect(t, &QTableWidget::currentCellChanged, this, updateButtons);
    updateButtons();

    m_saved->add("partition.source_room", srcEdit);
    m_saved->add("partition.receiving_room", rcvEdit);
    m_saved->add("partition.area_m2", areaEdit);
    m_saved->add("partition.layers", [t] { return QJsonValue(layersToJson(layerRows(t))); },
                 [setRows, updateButtons](const QJsonValue &j) {
        const QVector<LayerRow> rows = layersFromJson(j);
        if (rows.isEmpty()) return false;
        setRows(rows);
        updateButtons();
        return true;
    });
    connect(t, &QTableWidget::itemChanged, this,
            [this](QTableWidgetItem *) { m_saved->edited(QStringLiteral("partition.layers")); });
    m_saved->add("partition.double_leaf", doubleChk);
    m_saved->add("partition.damping_layer", dampChk);
    m_saved->add("partition.resilient_channel", resilChk);
    m_saved->add("partition.perimeter_seal", sealChk);
    m_saved->add("partition.gap_area_cm2", gapEdit);
    m_saved->add("partition.door_area_m2", doorEdit);
    m_saved->add("partition.door_mass_kg_m2", doorMassEdit);
    m_saved->add("partition.outlets", outletChk);
    m_saved->add("partition.frame", frameChk);

    v->addStretch(1);
    return page;
}

// ── 外壁・窓 (Facade) ───────────────────────────────────────────────────────
QWidget *SoundproofTab::buildFacadePage()
{
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(8);

    auto *se = new SectionBox(I18n::tr("sp_ext_section"), page);
    auto *type = new QComboBox(se);
    type->addItems({ I18n::tr("sp_ext_road"), I18n::tr("sp_ext_rail"),
                     I18n::tr("sp_ext_air"), I18n::tr("sp_ext_constr"),
                     I18n::tr("sp_ext_custom") });
    se->form()->addRow(I18n::tr("sp_ext_type"), type);
    auto *lpEdit = numEdit("75", se);
    se->form()->addRow(I18n::tr("sp_ext_level"),
                       unitRow(lpEdit, I18n::tr("sp_ext_level_u"), se));
    auto *refSel = new QComboBox(se);
    refSel->addItems({ I18n::tr("sp_ext_ref_wall"), I18n::tr("sp_ext_ref_free") });
    refSel->setObjectName("facadeRef");
    refSel->setToolTip(I18n::tr("sp_ext_ref_hint"));
    lpEdit->setObjectName("facadeLevel");
    se->form()->addRow(I18n::tr("sp_ext_ref"), refSel);
    auto *takeBtn = new QPushButton(I18n::tr("sp_ext_take"), se);
    takeBtn->setObjectName("facadeTake");
    se->form()->addRow(QString(), takeBtn);
    se->vbox()->addWidget(makeHint(I18n::tr("sp_ext_ref_hint"), se));
    auto *tookLbl = makeHint(QString(), se);
    tookLbl->setObjectName("facadeTook");
    tookLbl->setVisible(false);
    se->vbox()->addWidget(tookLbl);
    auto *adaptEdit = numEdit("0", se);
    se->form()->addRow(I18n::tr("sp_ext_adapt"),
                       unitRow(adaptEdit, I18n::tr("sp_ext_adapt_u"), se));
    auto *adaptHint = makeHint(QString(), se);
    se->vbox()->addWidget(adaptHint);
    auto *angleEdit = numEdit("45", se);
    se->form()->addRow(I18n::tr("sp_ext_angle"),
                       unitRow(angleEdit, I18n::tr("sp_ext_angle_u"), se));
    auto *diffuseChk = makeCheck(I18n::tr("sp_ext_diffuse"), true, se);
    se->vbox()->addWidget(diffuseChk);
    se->vbox()->addWidget(makeHint(I18n::tr("sp_ext_unused"), se));
    v->addWidget(se);

    auto *sf = new SectionBox(I18n::tr("sp_facade_section"), page);
    auto *wallArea = numEdit("20", sf);
    sf->form()->addRow(I18n::tr("sp_fac_wall_area"), unitRow(wallArea, "m²", sf));
    auto *winArea = numEdit("8", sf);
    sf->form()->addRow(I18n::tr("sp_fac_win_area"), unitRow(winArea, "m²", sf));
    auto *wallRw = numEdit("55", sf);
    sf->form()->addRow(I18n::tr("sp_fac_wall_rw"), unitRow(wallRw, "dB", sf));
    auto *win = new QComboBox(sf);
    win->addItems({ I18n::tr("sp_win1"), I18n::tr("sp_win2"),
                    I18n::tr("sp_win3"), I18n::tr("sp_win4") });
    sf->form()->addRow(I18n::tr("sp_fac_win_type"), win);
    // 窓の Rw はコンボの表示値そのもの (製品の公表代表値)
    static const double kWinRw[4] = { 25, 30, 35, 40 };
    auto *hSash = new QHBoxLayout();
    auto *sashChk = makeCheck(I18n::tr("sp_fac_sash_a4"), true, sf);
    hSash->addWidget(sashChk);
    hSash->addWidget(new QLabel(I18n::tr("sp_fac_sash_note"), sf));
    hSash->addStretch(1);
    sf->form()->addRow(I18n::tr("sp_fac_sash"), hSash);
    auto *ventChk = makeCheck(I18n::tr("sp_fac_vent"), false, sf);
    sf->vbox()->addWidget(ventChk);
    auto *ventArea = numEdit("0.01", sf);
    ventArea->setEnabled(false);
    sf->form()->addRow(I18n::tr("sp_fac_vent_area"), unitRow(ventArea, "m²", sf));
    v->addWidget(sf);

    auto *sn = new SectionBox(I18n::tr("sp_fn_section"), page);
    auto *bandChk = makeCheck(I18n::tr("sp_fn_on"), false, sn);
    bandChk->setObjectName("facadeBands");
    sn->vbox()->addWidget(bandChk);
    sn->vbox()->addWidget(makeHint(I18n::tr("sp_fn_hint"), sn));
    auto *noiseEdit = new QLineEdit(sn), *winEdit = new QLineEdit(sn);
    noiseEdit->setObjectName("facadeNoiseBands");
    winEdit->setObjectName("facadeWindowBands");
    noiseEdit->setPlaceholderText("125, 250, 500, 1k, 2k, 4k");
    winEdit->setPlaceholderText("125, 250, 500, 1k, 2k, 4k");
    sn->form()->addRow(I18n::tr("sp_fn_noise"), unitRow(noiseEdit, I18n::tr("sp_fn_noise_u"), sn));
    sn->form()->addRow(I18n::tr("sp_fn_win"), unitRow(winEdit, I18n::tr("sp_fn_win_u"), sn));
    for (QLineEdit *e : { noiseEdit, winEdit }) { e->setToolTip(I18n::tr("sp_fn_six")); e->setMinimumWidth(240); e->setMaximumWidth(300); }
    sn->vbox()->addWidget(makeHint(I18n::tr("sp_fn_six"), sn));
    auto *bandPlot = new MiniPlot(sn);
    bandPlot->setLabels(I18n::tr("ax_freq_log"), I18n::tr("sp_fn_ax"));
    bandPlot->setXTickPow10(true);
    bandPlot->setMinimumHeight(150);
    sn->vbox()->addWidget(bandPlot);
    v->addWidget(sn);

    auto *si = new SectionBox(I18n::tr("sp_indoor_section"), page);
    auto *rcvV = numEdit("60", si);
    si->form()->addRow(I18n::tr("sp_fac_rcv_v"), unitRow(rcvV, "m³", si));
    auto *rcvT = numEdit("0.5", si);
    si->form()->addRow(I18n::tr("sp_fac_rcv_t"), unitRow(rcvT, "s", si));
    auto *use = new QComboBox(si);
    use->addItems({ I18n::tr("sp_fac_use_dwell"), I18n::tr("sp_fac_use_hosp"),
                    I18n::tr("sp_fac_use_office") });
    si->form()->addRow(I18n::tr("sp_fac_use"), use);
    static const double kUseLimit[3] = { 40, 35, 45 };
    auto *hb = new QHBoxLayout();
    auto *lpBadge = makeBadge(QString(), kAcc, si, true);
    hb->addWidget(lpBadge);
    auto *okBadge = makeBadge(QString(), kOk, si);
    hb->addWidget(okBadge);
    hb->addStretch(1);
    si->vbox()->addLayout(hb);
    auto *detailLbl = makeHint(QString(), si);
    lpBadge->setObjectName("facadeLp");
    detailLbl->setObjectName("facadeDetail");
    si->vbox()->addWidget(detailLbl);
    // 折り返す説明なので、行の高さが足りなくなる form ではなく縦に並べる
    si->vbox()->addWidget(makeHint(I18n::tr("sp_indoor_ref") + QStringLiteral(": ") + I18n::tr("sp_indoor_ref_note"), si));
    auto *indoorNote = makeHint(I18n::tr("sp_indoor_note"), si);
    si->vbox()->addWidget(indoorNote);
    v->addWidget(si);

    auto recompute = [this, type, lpEdit, refSel, adaptEdit, adaptHint, wallArea, winArea,
                      wallRw, win, ventChk, ventArea, rcvV, rcvT, use,
                      bandChk, noiseEdit, winEdit, bandPlot, indoorNote,
                      lpBadge, okBadge, detailLbl]() {
        const bool bands = bandChk->isChecked();
        adaptEdit->setEnabled(!bands);
        adaptHint->setVisible(!bands);
        noiseEdit->setEnabled(bands && type->currentIndex() == 4);
        winEdit->setEnabled(bands);
        bandPlot->setVisible(bands);
        bandPlot->setSeries({});
        indoorNote->setText(I18n::tr(bands ? "sp_fn_note" : "sp_indoor_note"));
        m_spectra[1] = io::BandSpectrum();
        m_drops[1] = SoundDrop();
        // ISO 717-1: 道路交通騒音には Ctr、それ以外には C を適用する
        adaptHint->setText(I18n::tr(type->currentIndex() == 0
                                        ? "sp_ext_adapt_ctr"
                                        : "sp_ext_adapt_c"));
        ventArea->setEnabled(ventChk->isChecked());

        bool okLp = false, okAd = false, okSw = false, okSg = false,
             okRw = false, okV = false, okT = false, okVent = false;
        const double raise = refSel->currentIndex() == 1 ? ins::kFreeFieldToFacade_dB : 0.0;
        const double Lp1  = lpEdit->text().toDouble(&okLp) + raise;
        const double adapt = adaptEdit->text().toDouble(&okAd);
        const double Sw   = wallArea->text().toDouble(&okSw);
        const double Sg   = winArea->text().toDouble(&okSg);
        const double Rw   = wallRw->text().toDouble(&okRw);
        const double V    = rcvV->text().toDouble(&okV);
        const double T    = rcvT->text().toDouble(&okT);
        double Sv = ventArea->text().toDouble(&okVent);
        if (!ventChk->isChecked() || !okVent || Sv < 0) Sv = 0;

        const double Rg = kWinRw[win->currentIndex()];
        const double A = (okV && okT) ? ins::sabineAbsorption(V, T) : 0;
        const bool ready = okLp && okSw && okSg && okRw && Sw > 0 && Sg >= 0
                        && A > 0 && (okAd || bands);
        const auto missing = [&](const char *why) {
            lpBadge->setText(I18n::tr("sp_indoor_lp_fmt").arg("—"));
            okBadge->setVisible(false);
            detailLbl->setText(I18n::tr(why));
        };
        if (!ready) { missing("sp_indoor_need"); return; }
        const auto show = [&](double Lp2) {
            lpBadge->setText(I18n::tr("sp_indoor_lp_fmt")
                                 .arg(QString::number(Lp2, 'f', 1)));
            const double limit = kUseLimit[use->currentIndex()];
            const bool met = Lp2 <= limit;
            okBadge->setVisible(true);
            okBadge->setText(I18n::tr(met ? "sp_indoor_ok" : "sp_indoor_ng"));
            styleBadge(okBadge, met ? kOk : kWarn);
        };
        if (bands) {
            // 窓種別の板厚 [mm] (ガラス 1、空気層、ガラス 2)
            static const double kPanes[4][3] = { { 5, 0, 0 }, { 5, 12, 5 }, { 5, 12, 8 }, { 8.8, 12, 6.4 } };
            const double *pane = kPanes[win->currentIndex()];
            const std::vector<double> noise = type->currentIndex() == 4
                ? ins::octaveNoiseShape(parseList(noiseEdit->text()))
                : ins::isoNoiseShape(type->currentIndex() == 0 ? ins::SpectrumTraffic : ins::SpectrumPink);
            if (noise.empty()) { missing("sp_fn_need_noise"); return; }
            const std::vector<double> given = parseList(winEdit->text());
            std::vector<double> glass = winEdit->text().trimmed().isEmpty()
                ? ins::glassShape(pane[0], pane[1], pane[2], Rg) : ins::octaveReduction(given);
            for (double r : given) if (r < 0.0) glass.clear();
            if (glass.empty()) { missing("sp_fn_need_win"); return; }
            const ins::FacadeResult r = ins::facadeNoise(noise, Lp1,
                { { Sw, ins::contourShape(Rw) }, { Sg, glass }, { Sv, std::vector<double>(ins::kNumBands, 0.0) } }, A);
            if (!r.valid) { missing("sp_indoor_need"); return; }
            MiniSeries out, in;
            out.color = QColor("#888888");
            out.dashed = true;
            out.label = I18n::tr("sp_fn_out");
            in.color = QColor(kAccAcoustic);
            in.label = I18n::tr("sp_fn_in");
            m_spectra[1].scenario = I18n::tr("sp_sc_facade");
            m_drops[1].what = I18n::tr("sp_drop_facade").arg(T);
            m_drops[1].reverb_s = T;
            for (int i = ins::kFacadeFirst; i < ins::kFacadeFirst + ins::kFacadeCount; ++i) {
                const double f = ins::kThirdOctaveHz[i];
                if (r.outdoor[i] > -300.0) {        // 騒音にその帯域がある
                    out.pts.push_back({ std::log10(f), r.outdoor[i] });
                    in.pts.push_back({ std::log10(f), r.indoor[i] });
                }
                m_spectra[1].freqHz.push_back(f);
                m_spectra[1].value.push_back(r.R[i]);
                m_drops[1].bandHz.push_back(f);
                m_drops[1].drop_dB.push_back(-ins::receivingLevel(raise, r.R[i], Sw + Sg + Sv, A));
            }
            bandPlot->setSeries({ out, in });
            show(r.indoor_dBA);
            QStringList share;
            for (double s : r.share) share << QString::number(100.0 * s, 'f', 1);
            detailLbl->setText(I18n::tr("sp_fn_result")
                                   .arg(QString::number(r.R_A, 'f', 1), QString::number(Sw, 'f', 1),
                                        QString::number(Sg, 'f', 1), QString::number(Sv, 'f', 3),
                                        QString::number(A, 'f', 1), share[0], share[1], share[2],
                                        QString::number(ins::kThirdOctaveHz[r.worst])));
            return;
        }
        // 面積加重の τ 平均。適応項は壁・窓の Rw に加算してから合成する
        // (開口 = τ 1 は R をきわめて小さい値として与える)
        const double areas[3] = { Sw, Sg, Sv };
        const double Rs[3]    = { Rw + adapt, Rg + adapt, 0.0 };
        const double Rcomp = ins::compositeReduction(areas, Rs, 3);
        const double S = Sw + Sg + Sv;
        const double Lp2 = ins::receivingLevel(Lp1, Rcomp, S, A);
        show(Lp2);
        detailLbl->setText(I18n::tr("sp_indoor_rcomp_fmt")
                               .arg(QString::number(Rcomp, 'f', 1),
                                    QString::number(Sw, 'f', 1),
                                    QString::number(Sg, 'f', 1),
                                    QString::number(Sv, 'f', 3),
                                    QString::number(adapt, 'f', 0),
                                    QString::number(A, 'f', 1)));
    };
    for (QLineEdit *e : { lpEdit, adaptEdit, wallArea, winArea, wallRw,
                          ventArea, rcvV, rcvT, noiseEdit, winEdit })
        connect(e, &QLineEdit::textChanged, this,
                [recompute](const QString &) { recompute(); });
    for (QComboBox *c : { type, win, use, refSel })
        connect(c, &QComboBox::currentIndexChanged, this,
                [recompute](int) { recompute(); });
    connect(takeBtn, &QPushButton::clicked, this, [this, type, lpEdit, refSel, bandChk, noiseEdit, tookLbl] {
        const OutdoorLevel o = m_outdoor ? m_outdoor() : OutdoorLevel();
        tookLbl->setVisible(true);
        if (!o.valid) { tookLbl->setText(I18n::tr("sp_ext_take_none")); return; }
        lpEdit->setText(QString::number(o.level_dBA, 'f', 1));
        refSel->setCurrentIndex(1);                   // 屋外騒音タブは建物の反射を見ない
        if (!o.octave_dB.isEmpty()) {
            QStringList bands;
            for (double v : o.octave_dB) bands << QString::number(v, 'f', 1);
            noiseEdit->setText(bands.join(QStringLiteral(", ")));
            type->setCurrentIndex(4);
            bandChk->setChecked(true);
        } else if (o.source == 0 || o.source == 1) {
            type->setCurrentIndex(o.source);          // 道路・鉄道は同じ種別がある
        } else if (o.source == 4) {
            type->setCurrentIndex(2);
        }
        tookLbl->setText(I18n::tr("sp_ext_took").arg(o.distance_m).arg(o.height_m).arg(o.level_dBA, 0, 'f', 1) + QLatin1Char('\n')
                         + I18n::tr(o.octave_dB.isEmpty() ? "sp_ext_took_level" : "sp_ext_took_bands") + QLatin1Char('\n')
                         + I18n::tr("sp_ext_took_once"));
    });
    for (QCheckBox *c : { ventChk, bandChk })
        connect(c, &QCheckBox::toggled, this,
                [recompute](bool) { recompute(); });
    recompute();

    m_saved->add("facade.noise", type, { "road", "rail", "aircraft", "construction", "custom" });
    m_saved->add("facade.level_dB", lpEdit);
    m_saved->add("facade.level_at", refSel, { "facade", "free_field" });
    m_saved->add("facade.adaptation_dB", adaptEdit);
    m_saved->add("facade.angle_deg", angleEdit);
    m_saved->add("facade.diffuse", diffuseChk);
    m_saved->add("facade.wall_area_m2", wallArea);
    m_saved->add("facade.window_area_m2", winArea);
    m_saved->add("facade.wall_rw_dB", wallRw);
    m_saved->add("facade.window", win, { "rw25", "rw30", "rw35", "rw40" });
    m_saved->add("facade.sash_a4", sashChk);
    m_saved->add("facade.bands", bandChk);
    m_saved->add("facade.noise_bands_dB", noiseEdit);
    m_saved->add("facade.window_bands_dB", winEdit);
    m_saved->add("facade.vent", ventChk);
    m_saved->add("facade.vent_area_m2", ventArea);
    m_saved->add("facade.room_volume_m3", rcvV);
    m_saved->add("facade.room_rt_s", rcvT);
    m_saved->add("facade.use", use, { "dwelling", "hospital", "office" });

    v->addStretch(1);
    return page;
}

// ── 床衝撃音 (Impact) ───────────────────────────────────────────────────────
QWidget *SoundproofTab::buildFloorPage()
{
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(8);

    auto *sf = new SectionBox(I18n::tr("sp_floor_section"), page);
    auto *fin = new QComboBox(sf);
    fin->addItems({ I18n::tr("sp_fin_carpet"), I18n::tr("sp_fin_cushion"),
                    I18n::tr("sp_fin_iso"), I18n::tr("sp_fin_std"),
                    I18n::tr("sp_fin_tile") });
    sf->form()->addRow(I18n::tr("sp_floor_finish"), fin);
    // コンボ表示と同じ ΔLw (床仕上げによる衝撃音レベル低減量, ISO 717-2)
    static const double kDeltaLw[5] = { 25, 18, 15, 0, -5 };
    auto *base = new QComboBox(sf);
    base->addItems({ I18n::tr("sp_base_rc150"), I18n::tr("sp_base_rc200"),
                     I18n::tr("sp_base_wood") });
    sf->form()->addRow(I18n::tr("sp_floor_base"), base);
    auto *ceil = new QComboBox(sf);
    ceil->addItems({ I18n::tr("sp_ceil_direct"), I18n::tr("sp_ceil_susp"),
                     I18n::tr("sp_ceil_damp") });
    sf->form()->addRow(I18n::tr("sp_floor_ceil"), ceil);
    auto *bareEdit = numEdit("", sf, 100);
    sf->form()->addRow(I18n::tr("sp_floor_bare"),
                       unitRow(bareEdit, I18n::tr("sp_floor_bare_u"), sf));
    sf->vbox()->addWidget(makeHint(I18n::tr("sp_floor_unwired"), sf));
    v->addWidget(sf);

    auto *si = new SectionBox(I18n::tr("sp_impact_section"), page);
    auto *src = new QComboBox(si);
    src->addItems({ I18n::tr("sp_imp_tap"), I18n::tr("sp_imp_ball"),
                    I18n::tr("sp_imp_tire"), I18n::tr("sp_imp_step"),
                    I18n::tr("sp_imp_drop") });
    si->form()->addRow(I18n::tr("sp_impact_std"), src);
    v->addWidget(si);

    auto *sr = new SectionBox(I18n::tr("sp_floor_result"), page);
    auto *hb = new QHBoxLayout();
    auto *lnwBadge = makeBadge(QString(), kAcc, sr, true);
    hb->addWidget(lnwBadge);
    hb->addStretch(1);
    sr->vbox()->addLayout(hb);
    auto *calcLbl = makeHint(QString(), sr);
    sr->vbox()->addWidget(calcLbl);
    // 現場の値 (側路の補正と、残響時間での基準化)
    auto *siteK = numEdit("", sr, 100), *siteV = numEdit("", sr, 100);
    siteK->setObjectName(QStringLiteral("floorK"));
    siteV->setObjectName(QStringLiteral("floorVolume"));
    sr->form()->addRow(I18n::tr("sp_floor_k"), unitRow(siteK, I18n::tr("sp_floor_k_u"), sr));
    sr->form()->addRow(I18n::tr("sp_floor_vol"), unitRow(siteV, I18n::tr("sp_floor_vol_u"), sr));
    sr->vbox()->addWidget(makeHint(I18n::tr("sp_floor_site_hint"), sr));
    auto *siteLbl = new QLabel(sr);
    siteLbl->setObjectName(QStringLiteral("floorSite"));
    siteLbl->setWordWrap(true);
    siteLbl->setStyleSheet(QStringLiteral("font-weight:600;"));
    sr->vbox()->addWidget(siteLbl);
    auto *hj = new QHBoxLayout();
    hj->addWidget(new QLabel(I18n::tr("sp_jis_grade"), sr));
    hj->addWidget(makeBadge("—", kWarn, sr));
    hj->addStretch(1);
    sr->vbox()->addLayout(hj);
    // IIC / JIS 等級はスペクトルが要るため未計算 — 何が必要かを明示する
    sr->vbox()->addWidget(makeHint(I18n::tr("sp_floor_iic_none"), sr));
    v->addWidget(sr);

    // 床下地の RC スラブの厚さ [mm] (コンボの順)。木造は式の対象外なので 0
    static const double kSlab_mm[3] = { 150.0, 200.0, 0.0 };
    // 戻り値は Ln,w。求められなければ NaN
    auto laboratory = [fin, base, ceil, src, bareEdit, lnwBadge, calcLbl]() {
        const double none = std::numeric_limits<double>::quiet_NaN();
        if (src->currentIndex() > 0) {
            lnwBadge->setText(I18n::tr("sp_floor_lnw_none"));
            calcLbl->setText(I18n::tr("sp_floor_other_src").arg(src->currentText()));
            return none;
        }
        const QString noCeil = ceil->currentIndex() > 0
            ? QLatin1Char('\n') + I18n::tr("sp_floor_no_ceil") : QString();
        bool okBare = false;
        const double bare = bareEdit->text().toDouble(&okBare);
        const double dLw = kDeltaLw[fin->currentIndex()];
        if (!okBare || bare <= 0) {
            // 素床の値が無ければ、RC スラブは EN 12354-2 附属書 B で予測する
            const int bi = base->currentIndex();
            const double slab = (bi >= 0 && bi < 3) ? kSlab_mm[bi] : 0.0;
            const double m = ofd::impact::surfaceMass(slab, 2300.0);
            const ofd::impact::BareFloor bf = ofd::impact::bareFloorLnw(m);
            if (slab > 0.0 && bf.valid && bf.inRange) {
                lnwBadge->setText(I18n::tr("sp_floor_lnw_fmt")
                                      .arg(QString::number(bf.lnEqW_dB - dLw, 'f', 1)));
                calcLbl->setText(I18n::tr("sp_floor_pred_fmt")
                                     .arg(QString::number(bf.lnEqW_dB, 'f', 1),
                                          QString::number(dLw, 'f', 0),
                                          QString::number(m, 'f', 0)) + noCeil);
                return bf.lnEqW_dB - dLw;
            }
            lnwBadge->setText(I18n::tr("sp_floor_lnw_none"));
            calcLbl->setText(I18n::tr("sp_floor_need"));
            return none;
        }
        const double lnw = bare - dLw;
        lnwBadge->setText(I18n::tr("sp_floor_lnw_fmt")
                              .arg(QString::number(lnw, 'f', 1)));
        calcLbl->setText(I18n::tr("sp_floor_calc_fmt")
                             .arg(QString::number(bare, 'f', 1),
                                  QString::number(dLw, 'f', 0)) + noCeil);
        return lnw;
    };
    auto recompute = [laboratory, siteK, siteV, siteLbl]() {
        const double lnw = laboratory();
        const QString k = siteK->text().trimmed(), vol = siteV->text().trimmed();
        bool okK = false, okV = false;
        const double kv = k.toDouble(&okK), v3 = vol.toDouble(&okV);
        QString text;
        if (!std::isfinite(lnw) || (k.isEmpty() && vol.isEmpty())) {
            // 元の Ln,w が無いときの理由は、上の行に出ている
        } else if (k.isEmpty()) {
            text = I18n::tr("sp_floor_site_need_k");
        } else if (!okK || !std::isfinite(kv) || kv < 0.0) {
            text = I18n::tr("sp_floor_site_bad_k");
        } else {
            text = I18n::tr("sp_floor_site").arg(QString::number(lnw + kv, 'f', 1));
            if (okV && std::isfinite(v3) && v3 > 0.0)
                text += I18n::tr("sp_floor_site_t").arg(QString::number(ofd::impact::standardizedLevel(lnw + kv, v3), 'f', 1), vol);
            else if (!vol.isEmpty())
                text += QLatin1Char('\n') + I18n::tr("sp_floor_site_bad_v");
        }
        siteLbl->setText(text);
        siteLbl->setVisible(!text.isEmpty());
    };
    for (QLineEdit *e : { bareEdit, siteK, siteV })
        connect(e, &QLineEdit::textChanged, this, [recompute](const QString &) { recompute(); });
    connect(base, &QComboBox::currentIndexChanged, this,
            [recompute](int) { recompute(); });
    for (QComboBox *c : { fin, ceil, src })
        connect(c, &QComboBox::currentIndexChanged, this,
                [recompute](int) { recompute(); });
    recompute();

    auto *sm = new SectionBox(I18n::tr("sp_impact_measured"), page);
    auto *rating = new ImpactRatingPanel(sm);
    connect(rating, &ImpactRatingPanel::useAsBare, bareEdit,
            [bareEdit](double lnw) { bareEdit->setText(QString::number(lnw, 'f', 0)); });
    sm->vbox()->addWidget(rating);
    v->addWidget(sm);

    m_saved->add("floor.finish", fin, { "carpet", "cushion", "isolated", "standard", "tile" });
    m_saved->add("floor.base", base, { "rc150", "rc200", "wood" });
    m_saved->add("floor.ceiling", ceil, { "direct", "suspended", "damped" });
    m_saved->add("floor.bare_lnw_dB", bareEdit);
    m_saved->add("floor.flanking_K_dB", siteK);
    m_saved->add("floor.receiving_volume_m3", siteV);
    m_saved->add("floor.source", src, { "tapping", "ball", "tire", "footsteps", "drop" });
    static const struct { const char *key; ImpactRatingPanel::Row row; } kRows[] = {
        { "floor.measured_dB", ImpactRatingPanel::Measured },
        { "floor.covering_dB", ImpactRatingPanel::Covering },
        { "floor.ceiling_dB", ImpactRatingPanel::Ceiling } };
    for (const auto &k : kRows) {
        m_saved->add(k.key, [rating, row = k.row] { return QJsonValue(QJsonArray::fromStringList(rating->levels(row))); },
                     [rating, row = k.row](const QJsonValue &j) {
            QStringList cells;
            for (const QJsonValue &x : j.toArray()) {
                if (!x.isString()) return false;
                cells << x.toString();
            }
            return rating->setLevels(cells, row);
        });
        connect(rating, &ImpactRatingPanel::edited, this,
                [this, key = QString::fromLatin1(k.key), row = k.row](int changed) { if (changed == row) m_saved->edited(key); });
    }

    v->addStretch(1);
    return page;
}

// ── 側路伝搬 (Flanking) ─────────────────────────────────────────────────────
QWidget *SoundproofTab::buildFlankingPage()
{
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(8);

    auto *sp = new SectionBox(I18n::tr("sp_flank_section"), page);
    sp->vbox()->addWidget(makeHint(I18n::tr("sp_flank_hint"), sp));
    auto *t = makeTable({ "", I18n::tr("sp_h_path"), I18n::tr("sp_h_desc"),
                          "R [dB]" }, 5, sp, 180);
    struct Path { const char *path; bool trPath; const char *desc;
                  const char *r; };
    static const Path kPaths[5] = {
        { "Dd",           false, "sp_d_dd",  "52" },
        { "sp_p_ff_floor", true, "sp_d_ff",  "58" },
        { "sp_p_df_floor", true, "sp_d_df",  "62" },
        { "sp_p_fd_ceil",  true, "sp_d_fd",  "60" },
        { "sp_p_ff_col",   true, "sp_d_col", "65" },
    };
    enableTableEdit(t);   // R [dB] 列のみ編集可の入力テーブル
    for (int i = 0; i < 5; ++i) {
        t->setItem(i, 0, checkItem(true));
        t->setItem(i, 1, lockItem(textItem(kPaths[i].trPath
                                      ? I18n::tr(kPaths[i].path)
                                      : QString::fromUtf8(kPaths[i].path))));
        t->setItem(i, 2, lockItem(textItem(I18n::tr(kPaths[i].desc))));
        t->setItem(i, 3, numItem(kPaths[i].r));
    }
    sp->vbox()->addWidget(t);
    auto *hb = new QHBoxLayout();
    auto *totalBadge = makeBadge(QString(), kAcc, sp, true);
    hb->addWidget(totalBadge);
    auto *noteLbl = new QLabel(sp);
    hb->addWidget(noteLbl);
    hb->addStretch(1);
    sp->vbox()->addLayout(hb);
    // 改善案 — 各項目の改善量と、それが効く経路 (表の行番号) はモックの
    // 文言そのまま。梁の弾性分離だけは表に「梁」の行が無いので、接合部の
    // 経路である Df (壁→床→壁) に計上する (注記で明示する)。
    struct Improvement { const char *key; int row; double delta_dB; };
    static const Improvement kImprovements[4] = {
        { "sp_impr_float",   1, 8.0 },   // 床: 浮き床 → Ff (床)
        { "sp_impr_hanger",  3, 6.0 },   // 天井: 防振吊金具 → Fd (天井)
        { "sp_impr_tape",    4, 3.0 },   // 柱: 制振テープ → Ff (柱)
        { "sp_impr_elastic", 2, 5.0 },   // 梁: 弾性分離 → Df (壁→床→壁)
    };
    auto *si = new SectionBox(I18n::tr("sp_improve_section"), page);
    QVector<QCheckBox*> imprBoxes;
    for (const Improvement &im : kImprovements) {
        auto *c = makeCheck(I18n::tr(im.key), false, si);
        imprBoxes.push_back(c);
        si->vbox()->addWidget(c);
    }
    auto *afterLbl = new QLabel(si);
    afterLbl->setWordWrap(true);
    auto *weakLbl = new QLabel(si);
    weakLbl->setWordWrap(true);

    // 合成 R'w = −10·log10(Σ 10^(−R_i/10)) を、チェック ON の経路の入力 R
    // からエネルギー合成で計算する (core/FlankingTransmission)。
    // 経路別 R そのものの予測 (Kij) は未実装 — 下の注記で明示する。
    auto recompute = [t, totalBadge, noteLbl, afterLbl, weakLbl, imprBoxes]() {
        std::vector<flanking::Path> paths;
        paths.reserve(t->rowCount());
        double direct = 0;
        bool haveDirect = false;
        for (int r = 0; r < t->rowCount(); ++r) {
            flanking::Path pth;
            const QTableWidgetItem *chk = t->item(r, 0);
            bool ok = false;
            const double R = cellNum(t, r, 3, &ok);
            // 数値でない R の行・チェック OFF の行は合成に含めない
            pth.enabled = ok && chk && chk->checkState() == Qt::Checked;
            pth.R_dB = ok ? R : 0.0;
            paths.push_back(pth);
            if (r == 0 && pth.enabled) { direct = R; haveDirect = true; }
        }
        // 改善量を対応する経路へ (表の入力値そのものは書き換えない)
        for (int i = 0; i < imprBoxes.size(); ++i) {
            if (!imprBoxes[i]->isChecked()) continue;
            const int row = kImprovements[i].row;
            if (row >= 0 && row < int(paths.size()))
                paths[size_t(row)].deltaR_dB += kImprovements[i].delta_dB;
        }

        const flanking::Combined c = flanking::combine(paths);
        if (!c.valid) {
            totalBadge->setText(I18n::tr("sp_flank_total_fmt").arg("—"));
            noteLbl->clear();
            afterLbl->clear();
            weakLbl->clear();
            return;
        }
        totalBadge->setText(I18n::tr("sp_flank_total_fmt")
                                .arg(QString::number(c.base_dB, 'f', 1)));
        // 直接透過のみとの比較 (Dd がチェック ON で側路もあるときのみ)
        noteLbl->setText(haveDirect && c.paths > 1
                             ? I18n::tr("sp_flank_note_fmt")
                                   .arg(QString::number(direct, 'g', 4),
                                        QString::number(direct - c.base_dB, 'f', 1))
                             : QString());
        if (c.gain_dB > 0.0) {
            afterLbl->setText(I18n::tr("sp_impr_after_fmt")
                                  .arg(QString::number(c.rw_dB, 'f', 1),
                                       QString::number(c.gain_dB, 'f', 1)));
            // 合成は最も弱い経路で頭打ちになる — どこが効いていないかを言う
            const int w = c.weakestIndex;
            const QTableWidgetItem *nameIt = (w >= 0) ? t->item(w, 1) : nullptr;
            weakLbl->setText(nameIt
                ? I18n::tr("sp_impr_weakest_fmt")
                      .arg(nameIt->text(),
                           QString::number(paths[size_t(w)].R_dB
                                               + paths[size_t(w)].deltaR_dB,
                                           'f', 1))
                : QString());
        } else {
            afterLbl->setText(I18n::tr("sp_impr_none"));
            weakLbl->clear();
        }
    };
    connect(t, &QTableWidget::itemChanged, this,
            [recompute](QTableWidgetItem *) { recompute(); });
    for (QCheckBox *c : imprBoxes)
        connect(c, &QCheckBox::toggled, this, [recompute](bool) { recompute(); });
    sp->vbox()->addWidget(makeHint(I18n::tr("sp_flank_pred_note"), sp));
    v->addWidget(sp);

    si->vbox()->addWidget(afterLbl);
    si->vbox()->addWidget(weakLbl);
    si->vbox()->addWidget(makeHint(I18n::tr("sp_impr_note"), si));
    // 改善案と経路の R は合成へ入る。残る未実装は経路別 R の予測 (Kij)。
    si->vbox()->addWidget(tabhelp::unwiredNote(si, I18n::tr("sp_uw_flank_kij"),
                                               I18n::tr("sp_uw_flank_ok")));
    auto *hr = new QHBoxLayout();
    auto *recalcBtn = new QPushButton(I18n::tr("sp_recalc_btn"), si);
    connect(recalcBtn, &QPushButton::clicked, this,
            [recompute] { recompute(); });
    hr->addWidget(recalcBtn);
    hr->addStretch(1);
    si->vbox()->addLayout(hr);
    v->addWidget(si);
    recompute();

    m_saved->addChecks("flanking.on", t, 0);
    m_saved->addColumn("flanking.R_dB", t, 3);
    static const char *const kImprKeys[4] = { "flanking.floating_floor", "flanking.ceiling_hanger",
                                              "flanking.column_damping", "flanking.beam_isolation" };
    for (int i = 0; i < 4; ++i) m_saved->add(QLatin1String(kImprKeys[i]), imprBoxes[i]);

    v->addStretch(1);
    return page;
}

// ── ダクト・配管音 ──────────────────────────────────────────────────────────
QWidget *SoundproofTab::buildDuctPage()
{
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(8);

    auto *sd = new SectionBox(I18n::tr("sp_duct_section"), page);
    auto *shape = new QComboBox(sd);
    shape->addItems({ I18n::tr("sp_duct_round"), I18n::tr("sp_duct_rect"),
                      I18n::tr("sp_duct_flex") });
    shape->setCurrentIndex(1);   // mock: value="rect"
    sd->form()->addRow(I18n::tr("sp_duct_shape"), shape);
    auto *sect = new QLineEdit("400 × 250 mm", sd);
    sd->form()->addRow(I18n::tr("sp_duct_sect"), sect);
    sd->vbox()->addWidget(makeHint(I18n::tr("sp_duct_sect_hint"), sd));
    auto *lenEdit = numEdit("12", sd, 100);
    sd->form()->addRow(I18n::tr("sp_duct_len"), unitRow(lenEdit, "m", sd));
    auto *elbowEdit = numEdit("3", sd);
    sd->form()->addRow(I18n::tr("sp_duct_elbow"),
                       unitRow(elbowEdit, I18n::tr("sp_duct_elbow_u"), sd));
    auto *branchEdit = numEdit("1.0", sd);
    sd->form()->addRow(I18n::tr("sp_duct_branch"),
                       unitRow(branchEdit, I18n::tr("sp_duct_branch_u"), sd));
    auto *hd = new QHBoxLayout();
    auto *damperEdit = numEdit("2", sd);
    hd->addWidget(damperEdit);
    hd->addWidget(new QLabel(I18n::tr("sp_duct_damper_note"), sd));
    hd->addStretch(1);
    sd->form()->addRow(I18n::tr("sp_duct_damper"), hd);
    v->addWidget(sd);

    auto *sa = new SectionBox(I18n::tr("sp_atten_section"), page);
    auto *silChk = makeCheck(I18n::tr("sp_att_silencer"), true, sa);
    auto *silEdit = numEdit("15", sa);
    auto *h1 = new QHBoxLayout();
    h1->addWidget(silChk);
    h1->addWidget(silEdit);
    h1->addWidget(new QLabel("dB", sa));
    h1->addStretch(1);
    sa->vbox()->addLayout(h1);
    auto *linChk = makeCheck(I18n::tr("sp_att_lining"), true, sa);
    sa->vbox()->addWidget(linChk);
    sa->vbox()->addWidget(makeHint(I18n::tr("sp_att_alpha_note"), sa));
    auto *h3 = new QHBoxLayout();
    auto *isoChk = makeCheck(I18n::tr("sp_att_isolator"), true, sa);
    h3->addWidget(isoChk);
    h3->addWidget(new QLabel(I18n::tr("sp_att_isolator_note"), sa));
    h3->addStretch(1);
    sa->vbox()->addLayout(h3);
    v->addWidget(sa);

    auto *si = new SectionBox(I18n::tr("sp_duct_indoor"), page);
    auto *roomV = numEdit("150", si);
    si->form()->addRow(I18n::tr("sp_fac_rcv_v"), unitRow(roomV, "m³", si));
    auto *roomT = numEdit("0.6", si);
    si->form()->addRow(I18n::tr("sp_fac_rcv_t"), unitRow(roomT, "s", si));
    auto *bt = makeTable({ I18n::tr("sp_h_band"), I18n::tr("sp_h_pwl"),
                           I18n::tr("sp_h_alpha"), I18n::tr("sp_h_atten"),
                           I18n::tr("sp_h_lp") },
                         7, si, 200);
    enableTableEdit(bt);   // PWL 列と α 列が入力 (減衰・Lp は計算列)
    for (int i = 0; i < 7; ++i) {
        bt->setItem(i, 0, lockItem(numItem(QString::number(kOctHz[i], 'g', 5))));
        bt->setItem(i, 1, numItem(""));       // 既定は空 = 未入力
        bt->setItem(i, 2, numItem(QString::number(kLiningAlpha[i], 'g', 3)));
        bt->setItem(i, 3, lockItem(numItem("—")));
        bt->setItem(i, 4, lockItem(numItem("—")));
    }
    si->vbox()->addWidget(bt);
    auto *hs = new QHBoxLayout();
    auto *splBadge = makeBadge(QString(), kAcc, si, true);
    hs->addWidget(splBadge);
    auto *ncBadge = makeBadge(QString(), kOk, si);
    hs->addWidget(ncBadge);
    hs->addStretch(1);
    si->vbox()->addLayout(hs);
    auto *statusLbl = makeHint(QString(), si);
    si->vbox()->addWidget(statusLbl);
    si->vbox()->addWidget(makeHint(I18n::tr("sp_duct_note"), si));
    v->addWidget(si);

    auto recompute = [this, shape, sect, lenEdit, elbowEdit, branchEdit, silChk,
                      silEdit, linChk, roomV, roomT, bt, splBadge,
                      ncBadge, statusLbl]() {
        QSignalBlocker blk(bt);   // 計算列の書込で itemChanged を再発火させない
        // 断面 (角形は 幅×高さ mm、円形/フレキは 直径 mm)
        double dims[2] = { 0, 0 };
        const int nd = parseNumbers(sect->text(), dims, 2);
        const bool rect = (shape->currentIndex() == 1);
        double area = 0, perim = 0, width = 0;
        if (rect && nd >= 2 && dims[0] > 0 && dims[1] > 0) {
            const double w = dims[0] / 1000.0, h = dims[1] / 1000.0;
            area = w * h;
            perim = 2.0 * (w + h);
            width = w;
        } else if (!rect && nd >= 1 && dims[0] > 0) {
            const double d = dims[0] / 1000.0;
            area = 3.14159265358979323846 * d * d / 4.0;
            perim = 3.14159265358979323846 * d;
            width = d;
        }
        bool okLen = false, okElb = false, okBr = false, okSil = false,
             okV = false, okT = false;
        const double len = lenEdit->text().toDouble(&okLen);
        const double nElb = elbowEdit->text().toDouble(&okElb);
        const double brRatio = branchEdit->text().toDouble(&okBr);
        const double silIl = silEdit->text().toDouble(&okSil);
        const double V = roomV->text().toDouble(&okV);
        const double T = roomT->text().toDouble(&okT);
        const double A = (okV && okT) ? ins::sabineAbsorption(V, T) : 0;

        // 帯域ごとの減衰 (ASHRAE)
        double att[7] = { 0, 0, 0, 0, 0, 0, 0 };
        const bool geomOk = area > 0 && perim > 0;
        for (int i = 0; i < 7; ++i) {
            double a = 0;
            bool okAl = false;
            const double alpha = cellNum(bt, i, 2, &okAl);
            if (geomOk && linChk->isChecked() && okAl && alpha > 0 && okLen
                && len > 0) {
                // Sabine の式。ASHRAE の実務にならい合計 40 dB で頭打ち
                a += std::min(40.0,
                              ins::linedDuctAttenuation(alpha, perim, area) * len);
            }
            if (geomOk && okElb && nElb > 0)
                a += nElb * ins::elbowAttenuation(kOctHz[i], width,
                                                  linChk->isChecked(), !rect);
            if (okBr && brRatio > 0 && brRatio < 1.0)
                a += ins::branchAttenuation(brRatio, 1.0);
            if (geomOk)
                a += ins::endReflectionLoss(kOctHz[i], area, true);
            if (silChk->isChecked() && okSil && silIl > 0)
                a += silIl;
            att[i] = a;
        }
        m_drops[4] = SoundDrop();
        if (geomOk) {
            m_drops[4].what = I18n::tr("sp_drop_duct");
            m_drops[4].bandHz.assign(kOctHz, kOctHz + 7);
            m_drops[4].drop_dB.assign(att, att + 7);
        }

        // PWL 入力 → 帯域 Lp → dB(A) と NC
        double lp[7];
        bool allPwl = true;
        for (int i = 0; i < 7; ++i) {
            bool ok = false;
            const double pwl = cellNum(bt, i, 1, &ok);
            if (auto *it = bt->item(i, 3))
                it->setText(geomOk ? QString::number(att[i], 'f', 1)
                                   : QString("—"));
            if (!ok || A <= 0 || !geomOk) {
                allPwl = false;
                lp[i] = 0;
                if (auto *it = bt->item(i, 4)) it->setText("—");
                continue;
            }
            lp[i] = ins::reverberantLevel(pwl - att[i], A);
            if (auto *it = bt->item(i, 4))
                it->setText(QString::number(lp[i], 'f', 1));
        }
        if (!allPwl) {
            splBadge->setText(I18n::tr("sp_duct_lpa_fmt").arg("—"));
            ncBadge->setVisible(false);
            statusLbl->setText(I18n::tr("sp_duct_need"));
            return;
        }
        double sumA = 0;
        for (int i = 0; i < 7; ++i)
            sumA += std::pow(10.0, (lp[i] + kAWeight[i]) / 10.0);
        const double lpa = 10.0 * std::log10(std::max(1e-12, sumA));
        splBadge->setText(I18n::tr("sp_duct_lpa_fmt")
                              .arg(QString::number(lpa, 'f', 1)));
        const int nc = roomac::ncRating(lp);
        ncBadge->setVisible(true);
        ncBadge->setText(I18n::tr("sp_duct_nc_fmt").arg(nc));
        styleBadge(ncBadge, nc <= 35 ? kOk : kWarn);
        statusLbl->clear();
    };
    connect(bt, &QTableWidget::itemChanged, this,
            [recompute](QTableWidgetItem *) { recompute(); });
    for (QLineEdit *e : { sect, lenEdit, elbowEdit, branchEdit, silEdit,
                          roomV, roomT })
        connect(e, &QLineEdit::textChanged, this,
                [recompute](const QString &) { recompute(); });
    connect(shape, &QComboBox::currentIndexChanged, this,
            [recompute](int) { recompute(); });
    for (QCheckBox *c : { silChk, linChk })
        connect(c, &QCheckBox::toggled, this, [recompute](bool) { recompute(); });
    recompute();

    m_saved->add("duct.shape", shape, { "round", "rect", "flexible" });
    m_saved->add("duct.section", sect);
    m_saved->add("duct.length_m", lenEdit);
    m_saved->add("duct.elbows", elbowEdit);
    m_saved->add("duct.branch_ratio", branchEdit);
    m_saved->add("duct.dampers", damperEdit);
    m_saved->add("duct.silencer", silChk);
    m_saved->add("duct.silencer_dB", silEdit);
    m_saved->add("duct.lining", linChk);
    m_saved->add("duct.isolator", isoChk);
    m_saved->add("duct.room_volume_m3", roomV);
    m_saved->add("duct.room_rt_s", roomT);
    m_saved->addColumn("duct.power_dB", bt, 1);
    m_saved->addColumn("duct.lining_alpha", bt, 2);

    v->addStretch(1);
    return page;
}

// ── 設備機器囲い ────────────────────────────────────────────────────────────
QWidget *SoundproofTab::buildMachinePage()
{
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(8);

    auto *sm = new SectionBox(I18n::tr("sp_mach_section"), page);
    auto *dev = new QComboBox(sm);
    dev->addItems({ I18n::tr("sp_dev_ac"), I18n::tr("sp_dev_gen"),
                    I18n::tr("sp_dev_comp"), I18n::tr("sp_dev_hp"),
                    I18n::tr("sp_dev_custom") });
    sm->form()->addRow(I18n::tr("sp_mach_dev"), dev);
    auto *srcEdit = numEdit("85", sm);
    sm->form()->addRow(I18n::tr("sp_mach_level"),
                       unitRow(srcEdit, "dB(A) @1m", sm));
    auto *sizeEdit = new QLineEdit("1.5 × 1.5 × 1.2 m", sm);
    sm->form()->addRow(I18n::tr("sp_mach_size"), sizeEdit);
    auto *wall = new QComboBox(sm);
    wall->addItems({ I18n::tr("sp_mwall1"), I18n::tr("sp_mwall2") });
    sm->form()->addRow(I18n::tr("sp_mach_wall"), wall);
    // 囲いの壁 = 制振鋼板の単板 (内側の吸音材は内部吸音 ᾱ として扱う)
    // 鋼板: ρ = 7850 kg/m³, E = 210 GPa。制振材塗布で η_int ≈ 0.05。
    struct MachWall { double thMm; double eta; };
    static const MachWall kMachWalls[2] = { { 1.6, 0.05 }, { 2.3, 0.05 } };
    auto *alphaEdit = numEdit("0.5", sm);
    sm->form()->addRow(I18n::tr("sp_mach_alpha"), unitRow(alphaEdit, "", sm));
    auto *nOpen = numEdit("2", sm);
    auto *aOpen = numEdit("0.04", sm);
    auto *ho = new QHBoxLayout();
    ho->addWidget(nOpen);
    ho->addWidget(new QLabel("×", sm));
    ho->addWidget(aOpen);
    ho->addWidget(new QLabel(I18n::tr("sp_mach_open_u"), sm));
    ho->addStretch(1);
    sm->form()->addRow(I18n::tr("sp_mach_open"), ho);
    v->addWidget(sm);

    auto *si = new SectionBox(I18n::tr("sp_il_section"), page);
    auto *plot = new MiniPlot(si);
    plot->setLabels(I18n::tr("ax_freq_log"), "IL [dB]");
    plot->setXTickPow10(true);
    plot->setYRange(0, 60);
    plot->setMinimumHeight(110);
    si->vbox()->addWidget(plot);
    auto *hb = new QHBoxLayout();
    auto *ilBadge = makeBadge(QString(), kAcc, si, true);
    hb->addWidget(ilBadge);
    hb->addStretch(1);
    si->vbox()->addLayout(hb);
    auto *geomLbl = makeHint(QString(), si);
    si->vbox()->addWidget(geomLbl);
    auto *srcLbl = makeHint(QString(), si);
    si->vbox()->addWidget(srcLbl);
    si->vbox()->addWidget(makeHint(I18n::tr("sp_il_note"), si));
    v->addWidget(si);

    auto recompute = [this, sizeEdit, wall, alphaEdit, nOpen, aOpen, srcEdit,
                      plot, ilBadge, geomLbl, srcLbl]() {
        double d[3] = { 0, 0, 0 };
        const bool okDim = parseNumbers(sizeEdit->text(), d, 3) == 3
                        && d[0] > 0 && d[1] > 0 && d[2] > 0;
        // 直方体の表面積 (設置面も遮音面とみなす)
        const double S = okDim ? 2.0 * (d[0] * d[1] + d[0] * d[2] + d[1] * d[2])
                               : 0;
        bool okN = false, okA = false, okAl = false;
        const double n = nOpen->text().toDouble(&okN);
        const double a = aOpen->text().toDouble(&okA);
        const double alpha = alphaEdit->text().toDouble(&okAl);
        const double Sopen = (okN && okA && n > 0 && a > 0) ? n * a : 0;
        const double Swall = S - Sopen;

        const MachWall &mw = kMachWalls[wall->currentIndex()];
        std::vector<ins::Layer> layers;
        ins::Layer steel;
        steel.thicknessM  = mw.thMm / 1000.0;
        steel.densityKgM3 = 7850.0;
        steel.youngsPa    = 210e9;
        steel.poisson     = 0.3;
        steel.lossFactor  = mw.eta;
        layers.push_back(steel);
        const ins::TlResult tl = ins::transmissionLoss(layers, false);

        if (!okDim || Swall <= 0 || !okAl || alpha <= 0 || !tl.valid) {
            plot->setSeries({});
            m_spectra[5] = io::BandSpectrum();
            m_drops[5] = SoundDrop();
            ilBadge->setText(I18n::tr("sp_il_none"));
            geomLbl->clear();
            srcLbl->clear();
            return;
        }
        MiniSeries s;
        s.color = QColor(kAccAcoustic);
        io::BandSpectrum spec;
        spec.scenario = I18n::tr("sp_sc_machine");
        spec.quantity = QStringLiteral("IL");
        double il500 = 0;
        for (int i = 0; i < ins::kNumBands; ++i) {
            const double il = ins::enclosureInsertionLoss(tl.R[i], Swall,
                                                          Sopen, alpha);
            s.pts.push_back({ std::log10(ins::kThirdOctaveHz[i]), il });
            if (ins::kThirdOctaveHz[i] == 500) il500 = il;
            spec.freqHz.push_back(ins::kThirdOctaveHz[i]);
            spec.value.push_back(il);
        }
        plot->setSeries({ s });
        m_spectra[5] = spec;
        // 囲いの外の同じ場所で、囲いが無いときと比べた下がり方
        m_drops[5].what = I18n::tr("sp_drop_il");
        m_drops[5].bandHz.assign(spec.freqHz.begin(), spec.freqHz.end());
        m_drops[5].drop_dB.assign(spec.value.begin(), spec.value.end());
        ilBadge->setText(I18n::tr("sp_il_badge_fmt")
                             .arg(QString::number(il500, 'f', 1)));
        geomLbl->setText(I18n::tr("sp_il_geom_fmt")
                             .arg(QString::number(S, 'f', 2),
                                  QString::number(Sopen, 'f', 3),
                                  QString::number(100.0 * Sopen / S, 'f', 2),
                                  QString::number(tl.surfaceMass, 'f', 1)));
        bool okSrc = false;
        const double lw = srcEdit->text().toDouble(&okSrc);
        srcLbl->setText(okSrc ? I18n::tr("sp_il_srcnote_fmt")
                                    .arg(QString::number(lw, 'f', 1),
                                         QString::number(il500, 'f', 1),
                                         QString::number(lw - il500, 'f', 1))
                              : QString());
    };
    for (QLineEdit *e : { sizeEdit, alphaEdit, nOpen, aOpen, srcEdit })
        connect(e, &QLineEdit::textChanged, this,
                [recompute](const QString &) { recompute(); });
    connect(wall, &QComboBox::currentIndexChanged, this,
            [recompute](int) { recompute(); });
    recompute();

    m_saved->add("machine.device", dev, { "outdoor_unit", "generator", "compressor", "heat_pump", "custom" });
    m_saved->add("machine.level_dBA", srcEdit);
    m_saved->add("machine.size", sizeEdit);
    m_saved->add("machine.wall", wall, { "steel1.6", "steel2.3" });
    m_saved->add("machine.alpha", alphaEdit);
    m_saved->add("machine.openings", nOpen);
    m_saved->add("machine.opening_area_m2", aOpen);

    v->addStretch(1);
    return page;
}

// ── 室内残響対策 ────────────────────────────────────────────────────────────
QWidget *SoundproofTab::buildReverbPage()
{
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(8);

    auto *sr = new SectionBox(I18n::tr("sp_rev_section"), page);
    auto *room = new QComboBox(sr);
    room->addItems({ I18n::tr("sp_room_office"), I18n::tr("sp_room_gym"),
                     I18n::tr("sp_room_cafe"), I18n::tr("sp_room_class"),
                     I18n::tr("sp_room_rest") });
    sr->form()->addRow(I18n::tr("sp_rev_room"), room);
    auto *sizeEdit = new QLineEdit(I18n::tr("sp_rev_size_def"), sr);
    auto *volLabel = new QLabel(sr);   // 寸法から計算した体積を表示
    auto *hSize = new QHBoxLayout();
    hSize->addWidget(sizeEdit, 1);
    hSize->addWidget(volLabel);
    sr->form()->addRow(I18n::tr("sp_rev_size"), hSize);
    auto *targetEdit = numEdit("0.8", sr);
    sr->form()->addRow(I18n::tr("sp_rev_target"),
                       unitRow(targetEdit, I18n::tr("sp_rev_target_u"), sr));
    v->addWidget(sr);

    auto *sa = new SectionBox(I18n::tr("sp_abs_section"), page);
    auto *t = makeTable({ "", I18n::tr("sp_h_surface"), I18n::tr("sp_h_area"),
                          I18n::tr("sp_h_mat"), "α @1kHz", "NRC" }, 4, sa, 160);
    struct Abs { bool on; const char *surf; const char *area; const char *mat;
                 const char *alpha; const char *nrc; };
    static const Abs kAbs[4] = {
        { true,  "sp_s_ceiling",  "300", "sp_mat_t15",    "0.85", "0.85" },
        { true,  "sp_s_wall_up",  "122", "sp_mat_abs",    "0.75", "0.75" },
        { false, "sp_s_wall_low", "122", "sp_mat_wood",   "0.20", "0.15" },
        { true,  "sp_s_floor",    "300", "sp_mat_carpet", "0.35", "0.30" },
    };
    enableTableEdit(t);   // 面積・α@1kHz は編集可の入力 (RT60 計算に使う)
    for (int i = 0; i < 4; ++i) {
        t->setItem(i, 0, checkItem(kAbs[i].on));
        t->setItem(i, 1, lockItem(textItem(I18n::tr(kAbs[i].surf))));
        t->setItem(i, 2, numItem(kAbs[i].area));
        t->setItem(i, 3, lockItem(textItem(I18n::tr(kAbs[i].mat))));
        t->setItem(i, 4, numItem(kAbs[i].alpha));
        t->setItem(i, 5, lockItem(numItem(kAbs[i].nrc)));
    }
    sa->vbox()->addWidget(t);
    v->addWidget(sa);

    auto *se = new SectionBox(I18n::tr("sp_rev_result"), page);
    auto *hb = new QHBoxLayout();
    auto *rtBadge = makeBadge(QString(), kAcc, se, true);
    hb->addWidget(rtBadge);
    auto *okBadge = makeBadge(QString(), kOk, se);
    hb->addWidget(okBadge);
    hb->addStretch(1);
    se->vbox()->addLayout(hb);
    auto *noteLbl = makeHint(QString(), se);
    se->vbox()->addWidget(noteLbl);
    v->addWidget(se);

    // RT60 を core/RoomAcoustics の Sabine 式 (rt60, formula=0) で実計算する。
    // 吸音力 A はテーブルのチェック ON 行の 面積 × α@1kHz (帯域 1kHz)、
    // 体積 V は寸法入力 (L × W × H) から取る。
    auto recompute = [sizeEdit, volLabel, targetEdit, t, rtBadge, okBadge,
                      noteLbl]() {
        // 寸法テキスト中の最初の 3 つの数値を L × W × H [m] とみなす
        double dim[3] = { 0, 0, 0 };
        const int nd = parseNumbers(sizeEdit->text(), dim, 3);
        const bool dimsOk = (nd == 3) && dim[0] > 0 && dim[1] > 0 && dim[2] > 0;
        const double V = dimsOk ? dim[0] * dim[1] * dim[2] : 0;
        const double S = dimsOk ? 2 * (dim[0] * dim[1] + dim[0] * dim[2]
                                       + dim[1] * dim[2]) : 0;
        volLabel->setText(dimsOk ? I18n::tr("sp_rev_vol_fmt")
                                       .arg(QString::number(V, 'g', 6))
                                 : QString("—"));

        // 吸音バジェット → AcousticOpts (role=Other, α は 1kHz 値)
        AcousticOpts opts;
        opts.volume = V;
        opts.surface = S;
        opts.absorption.clear();
        for (int r = 0; r < t->rowCount(); ++r) {
            const QTableWidgetItem *chk = t->item(r, 0);
            if (!chk || chk->checkState() != Qt::Checked) continue;
            bool okA = false, okAl = false;
            const double area  = cellNum(t, r, 2, &okA);
            const double alpha = cellNum(t, r, 4, &okAl);
            if (!okA || !okAl || area <= 0) continue;
            AbsorptionRow row;
            row.role = AbsorptionRow::Other;
            row.area = area;
            for (double &al : row.alpha) al = alpha;   // 帯域は 1kHz のみ使用
            opts.absorption.push_back(row);
        }
        const double A = roomac::totalAbsorption(opts, 3);   // band 3 = 1kHz
        const double T = dimsOk ? roomac::rt60(opts, 3, 0) : 0;   // 0 = Sabine
        if (!dimsOk || T <= 0) {
            // 寸法が読めない / 吸音力ゼロ → 値と判定を出さない
            rtBadge->setText(I18n::tr("sp_rev_rt_fmt").arg("—"));
            okBadge->setVisible(false);
            noteLbl->setText(I18n::tr("sp_rev_note_fmt").arg("—", "—"));
            return;
        }
        rtBadge->setText(I18n::tr("sp_rev_rt_fmt")
                             .arg(QString::number(T, 'f', 2)));
        bool okTgt = false;
        const double target = targetEdit->text().toDouble(&okTgt);
        okBadge->setVisible(okTgt && target > 0);
        if (okTgt && target > 0) {
            const bool met = T <= target;
            okBadge->setText(I18n::tr(met ? "sp_rev_ok" : "sp_rev_ng"));
            styleBadge(okBadge, met ? kOk : kWarn);
        }
        noteLbl->setText(I18n::tr("sp_rev_note_fmt")
                             .arg(QString::number(V, 'g', 6),
                                  QString::number(A, 'f', 1)));
    };
    connect(t, &QTableWidget::itemChanged, this,
            [recompute](QTableWidgetItem *) { recompute(); });
    connect(sizeEdit, &QLineEdit::textChanged, this,
            [recompute](const QString &) { recompute(); });
    connect(targetEdit, &QLineEdit::textChanged, this,
            [recompute](const QString &) { recompute(); });
    recompute();

    m_saved->add("reverb.room", room, { "office", "gym", "cafe", "classroom", "restaurant" });
    m_saved->add("reverb.size", sizeEdit);
    m_saved->add("reverb.target_s", targetEdit);
    m_saved->addChecks("reverb.on", t, 0);
    m_saved->addColumn("reverb.area_m2", t, 2);
    m_saved->addColumn("reverb.alpha_1k", t, 4);

    v->addStretch(1);
    return page;
}

// ── 会話プライバシー ────────────────────────────────────────────────────────
QWidget *SoundproofTab::buildSpeechPage()
{
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(8);

    auto *ss = new SectionBox(I18n::tr("sp_speech_section"), page);
    ss->vbox()->addWidget(makeHint(I18n::tr("sp_speech_hint"), ss));
    auto *scen = new QComboBox(ss);
    scen->addItems({ I18n::tr("sp_spc_open"), I18n::tr("sp_spc_closed"),
                     I18n::tr("sp_spc_meeting") });
    ss->form()->addRow(I18n::tr("sp_speech_scenario"), scen);
    ss->vbox()->addWidget(makeHint(I18n::tr("sp_speech_scen_note"), ss));
    // 通常発声の音圧レベル 60 dB(A) @1m は ANSI S3.5 (SII) の代表値
    auto *talkEdit = numEdit("60", ss);
    ss->form()->addRow(I18n::tr("sp_speech_level"),
                       unitRow(talkEdit, I18n::tr("sp_speech_level_u"), ss));
    auto *distEdit = numEdit("5", ss);
    ss->form()->addRow(I18n::tr("sp_speech_dist"), unitRow(distEdit, "m", ss));
    auto *rtEdit = numEdit("0.6", ss);
    ss->form()->addRow(I18n::tr("sp_speech_rt"), unitRow(rtEdit, "s", ss));
    auto *srcRtEdit = numEdit("0.5", ss);
    srcRtEdit->setObjectName("speechSourceRt");
    ss->form()->addRow(I18n::tr("sp_speech_src_rt"), unitRow(srcRtEdit, "s", ss));
    auto *bgEdit = numEdit("42", ss);
    ss->form()->addRow(I18n::tr("sp_speech_bg"),
                       unitRow(bgEdit, I18n::tr("sp_speech_bg_u"), ss));
    auto *maskChk = makeCheck(I18n::tr("sp_speech_mask"), false, ss);
    auto *maskEdit = numEdit("45", ss);
    maskEdit->setEnabled(false);
    auto *hm = new QHBoxLayout();
    hm->addWidget(maskChk);
    hm->addWidget(maskEdit);
    hm->addWidget(new QLabel(I18n::tr("sp_speech_mask_u"), ss));
    hm->addStretch(1);
    ss->vbox()->addLayout(hm);
    v->addWidget(ss);

    auto *sm = new SectionBox(I18n::tr("sp_metrics_section"), page);
    auto *hb = new QHBoxLayout();
    auto *stiBadge = makeBadge(QString(), kAcc, sm, true);
    hb->addWidget(stiBadge);
    auto *privBadge = makeBadge(QString(), kOk, sm);
    hb->addWidget(privBadge);
    hb->addStretch(1);
    sm->vbox()->addLayout(hb);
    auto *snrLbl = makeHint(QString(), sm);
    sm->vbox()->addWidget(snrLbl);
    // STI の区分表 (IEC 60268-16 の明瞭度カテゴリに対応する一般的な目安)
    auto *t = makeTable({ "STI", I18n::tr("sp_h_intel"), I18n::tr("sp_h_priv") },
                        4, sm, 160);
    struct Sti { const char *range; double lo; double hi; const char *intel;
                 const char *priv; const char *color; };
    static const Sti kSti[4] = {
        { "≥0.75",      0.75, 1.01, "sp_v_exc",    "sp_v_none",  nullptr },
        { "0.45–0.75",  0.45, 0.75, "sp_v_normal", "sp_v_insuf", kWarn  },
        { "0.20–0.45",  0.20, 0.45, "sp_v_insuf",  "sp_v_good",  kOk    },
        { "<0.20",     -0.01, 0.20, "sp_v_bad",    "sp_v_conf",  kOk    },
    };
    for (int i = 0; i < 4; ++i) {
        t->setItem(i, 0, numItem(QString::fromUtf8(kSti[i].range)));
        t->setItem(i, 1, textItem(I18n::tr(kSti[i].intel)));
        auto *pv = textItem(I18n::tr(kSti[i].priv));
        if (kSti[i].color)
            pv->setForeground(QColor(kSti[i].color));
        t->setItem(i, 2, pv);
    }
    sm->vbox()->addWidget(t);
    sm->vbox()->addWidget(makeHint(I18n::tr("sp_sti_note"), sm));
    v->addWidget(sm);

    scen->setObjectName("speechScenario");
    stiBadge->setObjectName("speechSti");
    snrLbl->setObjectName("speechDetail");
    snrLbl->setWordWrap(true);
    auto recompute = [this, scen, talkEdit, distEdit, rtEdit, srcRtEdit, bgEdit, maskChk, maskEdit,
                      stiBadge, privBadge, snrLbl, t]() {
        const bool wall = scen->currentIndex() != 0;       // 個室間・会議室漏れ
        distEdit->setEnabled(!wall);
        srcRtEdit->setEnabled(wall);
        m_drops[7] = SoundDrop();
        maskEdit->setEnabled(maskChk->isChecked());
        bool okL = false, okR = false, okT = false, okB = false, okM = false;
        const double talk = talkEdit->text().toDouble(&okL);
        const double r    = distEdit->text().toDouble(&okR);
        const double rt   = rtEdit->text().toDouble(&okT);
        const double bg   = bgEdit->text().toDouble(&okB);
        const double mask = maskEdit->text().toDouble(&okM);
        // 行のハイライトを一旦解除
        for (int i = 0; i < t->rowCount(); ++i)
            for (int c = 0; c < t->columnCount(); ++c)
                if (auto *it = t->item(i, c)) it->setBackground(QBrush());
        bool okS = false;
        const double srcRt = srcRtEdit->text().toDouble(&okS);
        const SoundDrop &dnt = m_drops[0];                 // 間仕切壁のレベル差 (受音室の残響 0.5 秒)
        const bool noWall = wall && (dnt.drop_dB.size() != std::size_t(ins::kNumBands) || !(m_talkerVolume > 0.0));
        const bool bad = wall ? !(okS && srcRt > 0.0 && okT && rt > 0.0) : !(okR && r > 0.0 && okT && rt >= 0.0);
        if (!okL || !okB || bad || noWall) {
            stiBadge->setText(I18n::tr(noWall ? "sp_speech_no_wall" : "sp_sti_none"));
            privBadge->setVisible(false);
            snrLbl->clear();
            return;
        }
        // 暗騒音 (必要ならマスキング音とエネルギー合成)
        double noise = bg;
        if (maskChk->isChecked() && okM)
            noise = 10.0 * std::log10(std::pow(10.0, bg / 10.0)
                                      + std::pow(10.0, mask / 10.0));
        double stiVal = 0.0;
        QString detail;
        SoundDrop &heard = m_drops[7];
        if (wall) {
            // 1 m → 話者の部屋の平均 → 壁 → 受聴室 (残響時間 rt に直す)
            const double room = acoustics::talkerRoomDrop(m_talkerVolume, srcRt);
            const double louder = 10.0 * std::log10(rt / dnt.reverb_s);
            heard.what = I18n::tr("sp_drop_speech").arg(rt);
            heard.reverb_s = rt;
            heard.bandHz = dnt.bandHz;
            std::array<double, ins::kNumBands> drop;
            for (std::size_t i = 0; i < drop.size(); ++i) drop[i] = room + dnt.drop_dB[i] - louder;
            heard.drop_dB.assign(drop.begin(), drop.end());
            const std::array<double, 7> oct = acoustics::octaveDifference(drop);
            double rts[7], snrs[7];
            QStringList list;
            for (std::size_t k = 0; k < 7; ++k) {
                rts[k] = rt;
                snrs[k] = talk - oct[k] - noise;
                list << QStringLiteral("%1 Hz %2 dB").arg(125 << k).arg(QString::number(snrs[k], 'f', 0));
            }
            stiVal = ins::stiBands(rts, snrs);
            detail = I18n::tr("sp_speech_wall_fmt")
                         .arg(QString::number(talk - room, 'f', 1), QString::number(talk, 'f', 1), QString::number(noise, 'f', 1),
                              QString::number(rt, 'f', 2), list.join(QStringLiteral(", ")))
                     + QLatin1Char('\n') + I18n::tr("sp_speech_wall_note");
        } else {
            // 直接音は自由音場 (−20log10 r)
            const double signal = talk - 20.0 * std::log10(r);
            const double snr = signal - noise;
            stiVal = ins::sti(rt, snr);
            detail = I18n::tr("sp_sti_snr_fmt")
                         .arg(QString::number(snr, 'f', 1),
                              QString::number(talk, 'f', 1),
                              QString::number(r, 'f', 1),
                              QString::number(noise, 'f', 1),
                              QString::number(rt, 'f', 2));
            heard.what = I18n::tr("sp_drop_open");
            heard.bandHz = { 1000.0 };
            heard.drop_dB = { talk - signal };
        }
        stiBadge->setText(I18n::tr("sp_sti_fmt")
                              .arg(QString::number(stiVal, 'f', 2)));
        snrLbl->setText(detail);
        // 会話プライバシーは STI が低いほど良い (0.20 未満で機密保持相当)
        const bool good = stiVal < 0.45;
        privBadge->setVisible(true);
        privBadge->setText(I18n::tr(good ? "sp_speech_ok" : "sp_speech_ng"));
        styleBadge(privBadge, good ? kOk : kWarn);
        for (int i = 0; i < 4; ++i) {
            if (stiVal < kSti[i].lo || stiVal >= kSti[i].hi) continue;
            for (int c = 0; c < t->columnCount(); ++c)
                if (auto *it = t->item(i, c))
                    it->setBackground(QColor(0, 120, 212, 40));
        }
    };
    for (QLineEdit *e : { talkEdit, distEdit, rtEdit, srcRtEdit, bgEdit, maskEdit })
        connect(e, &QLineEdit::textChanged, this,
                [recompute](const QString &) { recompute(); });
    connect(maskChk, &QCheckBox::toggled, this,
            [recompute](bool) { recompute(); });
    recompute();

    connect(scen, &QComboBox::currentIndexChanged, this, [recompute](int) { recompute(); });
    m_wallChanged = recompute;

    m_saved->add("speech.space", scen, { "open", "closed", "meeting" });
    m_saved->add("speech.level_dBA", talkEdit);
    m_saved->add("speech.distance_m", distEdit);
    m_saved->add("speech.rt_s", rtEdit);
    m_saved->add("speech.source_rt_s", srcRtEdit);
    m_saved->add("speech.background_dBA", bgEdit);
    m_saved->add("speech.masking", maskChk);
    m_saved->add("speech.masking_dBA", maskEdit);

    v->addStretch(1);
    return page;
}
