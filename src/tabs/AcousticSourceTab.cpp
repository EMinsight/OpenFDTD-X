// AcousticSourceTab.cpp
#include "AcousticSourceTab.h"
#include "Worker.h"
#include "../core/Project.h"
#include "../core/RoomMesh.h"
#include "../acoustics/core/ArrayCoverage.h"
#include "../acoustics/core/ArrayDirectivity.h"
#include "../core/LevelSum.h"
#include "../acoustics/qt/QtAcousticAdapter.h"
#include "AbxPanel.h"
#include "AuralRender.h"
#include "RirPhase.h"
#include "HeadMicBox.h"
#include "SourceMotionBox.h"
#include "SpatialRirPanel.h"
#include "SpeakerSystemPanel.h"
#include "../audio/AudioEditEngine.h"
#include "../widgets/MiniPlot.h"
#include "../widgets/SectionBox.h"
#include "../I18n.h"
#include "TabHelpers.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTableWidget>
#include <QTabWidget>
#include <QThread>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

using namespace ofd;

// ── file-local vocabulary (asrc_) ───────────────────────────────────────────
namespace {
const bool s_i18n = [] {
    using ofd::I18n;
    // sub tabs
    I18n::reg("asrc_tab_sources", "音源リスト", "Sources");
    I18n::reg("asrc_tab_signal", "入力信号 (WAV)", "Input signal (WAV)");
    I18n::reg("asrc_tab_directivity", "指向性", "Directivity");
    I18n::reg("asrc_tab_array", "アレイ・ライン音源", "Array / line sources");
    I18n::reg("asrc_tab_aural", "可聴化", "Auralization");
    // sources
    I18n::reg("asrc_sources_section", "音源一覧", "Sources");
    I18n::reg("asrc_src_hint_uw",
              "ソナー送信源・水中音源を配置。WAV/PCM・チャープ・トーンを直接入力可能。",
              "Place sonar transmitters and underwater sources. WAV/PCM, chirp "
              "and tone signals can be fed directly.");
    I18n::reg("asrc_src_hint_room",
              "スピーカーの配置です。種類を「指向性」にした音源は、指向性ページで決めた形になります。",
              "Loudspeaker placement. A source of the type “Directional” has the shape set on the Directivity page.");
    I18n::reg("asrc_col_name", "名前", "Name");
    I18n::reg("asrc_col_kind", "種類", "Type");
    I18n::reg("asrc_col_pos", "位置 (x,y,z)", "Position (x,y,z)");
    I18n::reg("asrc_col_dir", "向き", "Aim");
    I18n::reg("asrc_col_sig", "信号", "Signal");
    I18n::reg("asrc_kind_card", "カーディオイド", "Cardioid");
    I18n::reg("asrc_kind_omni", "無指向性", "Omni");
    I18n::reg("asrc_kind_bipolar", "バイポーラ", "Bipolar");
    I18n::reg("asrc_kind_directional", "指向性", "Directional");
    I18n::reg("asrc_add_row", "＋ 音源を追加…", "+ Add source…");
    I18n::reg("asrc_btn_addfile", "＋ ファイルから追加", "+ Add from file");
    I18n::reg("asrc_btn_delrow", "− 選択行を削除", "− Remove selected");
    I18n::reg("asrc_btn_clflib", "CLF/GLL ライブラリ", "CLF/GLL library");
    // ボタンが「押せない理由」を文言とツールチップの両方で示す
    // (無効化されているだけでは理由が分からない — CLAUDE.md 絶対規則 5)
    I18n::reg("asrc_btn_clflib_ni", "CLF/GLL (読めません)", "CLF/GLL (cannot be read)");
    I18n::reg("asrc_clflib_note",
              "▸ CLF / GLL は読めません。測定値を CSV か FRD に書き出して、指向性ページで読み込んでください。",
              "▸ CLF and GLL files cannot be read. Export the measured data as CSV or FRD and load them on the Directivity page.");
    // 信号 (WAV) の選択導線 — 「信号」列は自由記述だがファイル選択の導線が
    // 無かったため、選択行に対してファイルを割り当てられるようにする
    I18n::reg("asrc_btn_sigpick", "🎵 信号 (WAV) を選択…",
              "🎵 Choose signal (WAV)…");
    I18n::reg("asrc_btn_sigclear", "信号を解除", "Clear signal");
    I18n::reg("asrc_sig_title", "音源の入力信号 (WAV)",
              "Source input signal (WAV)");
    I18n::reg("asrc_sig_filter",
              "WAV ファイル (*.wav);;すべてのファイル (*)",
              "WAV files (*.wav);;All files (*)");
    I18n::reg("asrc_sig_norow",
              "音源の行が選択されていません — 信号を設定したい行をクリックして"
              "選んでから、もう一度押してください (最終行の「＋ 音源を追加…」は"
              "対象外です)。",
              "No source row is selected — click the row you want to set the "
              "signal for, then press again (the trailing “+ Add source…” row "
              "does not count).");
    I18n::reg("asrc_sig_noclear",
              "この音源には信号が設定されていません (解除するものがありません)。",
              "This source has no signal set (nothing to clear).");
    I18n::reg("asrc_sig_missing", "ファイルが見つかりません: %1",
              "File not found: %1");
    I18n::reg("asrc_sig_btn_tip",
              "選択した行の「信号」列に音声ファイル (WAV 等) を設定します。"
              "設定した信号は「🔊 可聴化」タブの「🎵 音源リストから」で"
              "ドライ音源として取り込めます (信号自体はソルバへは渡りません)。",
              "Sets an audio file (WAV etc.) as the “Signal” of the selected "
              "row. A signal set here can be picked up as the dry source with "
              "“🎵 From source list” in the Auralization tab (the signal "
              "itself is not passed to the solver).");
    I18n::reg("asrc_sig_clear_tip",
              "選択した行の「信号」列を空にします。",
              "Clears the “Signal” cell of the selected row.");
    I18n::reg("asrc_btn_preset", "プリセット", "Presets");
    I18n::reg("asrc_col_spl_room", "1 m の SPL [dB]", "SPL@1m [dB]");
    I18n::reg("asrc_col_spl_uw", "SL [dB re μPa·m]", "SL [dB re μPa·m]");
    I18n::reg("asrc_new_src", "新規音源", "New source");
    // 音源一覧はモデル (.ofdx) に保存されるが、まだソルバー入力には
    // 渡していない — 何が有効かを正しく述べる (絶対規則 5)
    I18n::reg("asrc_count_fmt", "有効な音源 %1 / %2 件。",
              "%1 of %2 sources enabled.");
    I18n::reg("asrc_count_none",
              "1 件も有効でないため、可聴化・指標とも計算できません。",
              "None are enabled, so neither auralisation nor the metrics "
              "can be computed.");
    I18n::reg("asrc_count_ok",
              "室内応答は音源ごとに独立に求めて重ね合わせるので、"
              "計算量は音源数に比例します (急に破綻はしません)。",
              "Room responses are computed per source and summed, so the "
              "cost grows linearly with the source count.");
    I18n::reg("asrc_count_many",
              "%1 件は多めです — 可聴化は音源ごとに IR 畳み込みを行うため、"
              "書き出し時間とメモリが音源数に比例して増えます。"
              "確認用には一部だけ有効にすることを勧めます。",
              "%1 is a lot — auralisation convolves an IR per source, so "
              "render time and memory grow with the count. Enable a "
              "subset while checking.");
    I18n::reg("asrc_src_model_note",
              "▸ 音源一覧はプロジェクト (.ofdx) に保存され、次回読み込み時に"
              "復元されます。現在の音響計算 (統計推定・ソルバー連携) は"
              "「音響」タブの単一音源設定 (位置・基準SPL) を使うため、"
              "この一覧が自動でカーネル入力へ渡されることはありません "
              "(位置と指向性は、下の反映ボタンで明示的に波源へ書き込めます)。",
              "▸ The source list is stored in the project (.ofdx) and restored "
              "on reload. The present acoustic computations (statistical "
              "estimate / solver hand-off) use the single source (position and "
              "reference SPL) from the Acoustic tab — this list is never "
              "passed to the kernel input automatically (positions and "
              "directivity can be written into the feeds explicitly with the "
              "apply button below).");
    // 音源リスト → ソルバ波源 (feed) への反映導線 (室内音響のみ)
    I18n::reg("asrc_btn_sync", "⚡ 有効な音源をソルバ波源へ反映",
              "⚡ Apply enabled sources to solver feeds");
    I18n::reg("asrc_sync_title", "ソルバ波源へ反映", "Apply to solver feeds");
    I18n::reg("asrc_sync_confirm",
              "現在の波源 %1 個を、音源リストの有効な音源 %2 個で"
              "置き換えます。\n\n反映されるのは位置と指向性です — 種類が"
              "カーディオイドの行は向きつきのカーディオイド、無指向の行は無指向"
              "になります。種類が「指向性」の行は、指向性ページが一次指向性なら"
              "その形で渡ります (それ以外の形とバイポーラは無指向)。WAV・レベルはソルバへは渡りません (可聴化・解析側で"
              "使用します)。振幅・位相・内部抵抗と feed ごとのゲイン・遅延は"
              "既定値になります。よろしいですか？",
              "Replace the current %1 feed(s) with the %2 enabled source(s) of "
              "this list?\n\nPositions and directivity are applied — cardioid "
              "rows become cardioid feeds with their aim, omni rows stay omni. "
              "Directional rows are passed as they are when the Directivity "
              "page is set to a first-order pattern (other shapes and bipolar "
              "are applied as omni). WAV and level are not passed "
              "to the solver (they are used by auralization / analysis). "
              "Amplitude, phase, internal impedance and the per-feed gain / "
              "delay are set to their defaults.");
    I18n::reg("asrc_sync_dir_report",
              "反映しました。ただし:\n%1",
              "Applied, with these notes:\n%1");
    I18n::reg("asrc_sync_unrep",
              "・%1 行はバイポーラ / 指向性で、ソルバーの 1 次パターンで"
              "表せないため無指向として渡しました。",
              "• %1 row(s) are bipolar / directional, which the solvers' "
              "first-order pattern cannot express — applied as omni.");
    I18n::reg("asrc_sync_noaim",
              "・%1 行は指向性がありますが向き (例: +X / -Z 30° / 0,0,-1) が"
              "読めません。🔌 音響ソルバ連携タブの feed 表で向きを入れてください"
              " (向きの無い指向性ではソルバーが止まります)。",
              "• %1 row(s) with a directivity have an aim that cannot be read (e.g. +X / "
              "-Z 30° / 0,0,-1). Enter the aim in the feed table of the "
              "Acoustic Solver tab (the solvers stop on a directivity without "
              "an aim).");
    I18n::reg("asrc_sync_outside",
              "⚠ そのうち %1 個はソルバ領域の外です "
              "(室は X [%2, %3] · Y [%4, %5] · Z [%6, %7] m)。"
              "このまま反映するとソルバーが「音源が室外」で停止します — "
              "音源の座標を室内へ直すか、③ ソルバ領域を広げてください。",
              "⚠ %1 of them are outside the solver region "
              "(the room is X [%2, %3] · Y [%4, %5] · Z [%6, %7] m). "
              "Applying them as-is makes the solver stop with “source outside "
              "the room” — move the sources inside or enlarge the region.");
    I18n::reg("asrc_sync_outside_mesh",
              "⚠ そのうち %1 個は、モデルから作った室の外です。"
              "このまま反映するとソルバーが「音源が室外」で停止します — "
              "音源の座標を室内へ直してください (室を囲む箱は X [%2, %3] · "
              "Y [%4, %5] · Z [%6, %7] m)。",
              "⚠ %1 of them are outside the room made from a model. Applying them "
              "as-is makes the solver stop with “source outside the room” — move "
              "the sources inside (the box around the room is X [%2, %3] · "
              "Y [%4, %5] · Z [%6, %7] m).");
    I18n::reg("asrc_sync_none",
              "有効な音源がありません — 反映するには行の左端のチェックを"
              "有効にしてください。波源 (feed) は変更していません。",
              "No enabled sources — tick the checkbox of the rows to apply. "
              "The feeds were not changed.");
    I18n::reg("asrc_sync_note",
              "▸ ソルバ (計算実行) が使う点音源は「④波源」タブの feed です。"
              "上の反映ボタンで有効行の位置と指向性 (一次指向性と向き) を"
              "feed へ書き込めます。WAV・レベルは可聴化/解析用でソルバへは"
              "渡りません (レベル [dB] は校正が無いため振幅へ換算しません)。",
              "▸ The point sources the solver (run button) uses are the feeds "
              "of the ④ Sources tab. The apply button above writes the "
              "positions and directivity (first order, with the aim) of the enabled rows "
              "into the feeds. WAV and level are for auralization / analysis "
              "and are not passed to the solver (level [dB] is not converted "
              "to an amplitude because there is no calibration).");
    I18n::reg("asrc_col_solver", "ソルバ", "Solver");
    I18n::reg("asrc_col_start", "開始 [s]", "Start [s]");
    I18n::reg("asrc_col_start_tip",
              "鳴り始める時刻です (0〜%1 s)。可聴化で「音源リストの音源を、それぞれの位置から同時に鳴らす」を入れたときだけ使います。",
              "When the source starts playing (0 to %1 s). Used only when the auralization plays the listed sources together.");
    I18n::reg("asrc_solver_feed", "ソルバ波源 #%1", "Solver feed #%1");
    I18n::reg("asrc_preset_sonar", "ソナー", "Sonar");
    I18n::reg("asrc_preset_speaker", "スピーカー", "Speakers");
    I18n::reg("asrc_common_section", "共通設定", "Common");
    I18n::reg("asrc_base_spl", "基準SPL @1m", "Reference SPL @1m");
    I18n::reg("asrc_normalize", "正規化", "Normalisation");
    I18n::reg("asrc_clip_prevent", "同時駆動でクリップ防止",
              "Prevent clipping when driven together");
    I18n::reg("asrc_delay", "遅延", "Delay");
    I18n::reg("asrc_dist_comp", "距離自動補正",
              "Automatic distance compensation");
    I18n::reg("asrc_phase", "位相", "Phase");
    // ── 同時駆動の見積り ──────────────────────────────────────────────
    I18n::reg("asrc_drive_section", "同時駆動の見積り (受音点での距離・遅延・レベル)",
              "Driving them together (distance, delay and level at the "
              "receiver)");
    I18n::reg("asrc_drive_hint",
              "有効な音源と 1 番目の有効な受音点の位置から、直接音の距離・"
              "到達時刻・受音レベルを求めます。レベルは各音源の「基準SPL @1m」"
              "から自由音場の逆二乗則 −20·log10(d) で引き、音源の種類と向きに"
              "よる差を足した値です。室の反射は含みません (直接音のみ)。"
              "種類が「指向性」の音源は、指向性ページの形と帯域を使います。"
              "バイポーラは形が 1 つに決まらないので、差を 0 とします。"
              "上の 3 つのチェックがここに効きます。",
              "From the positions of the enabled sources and the first enabled "
              "receiver: direct-sound distance, arrival time and level. The "
              "level is each source's reference SPL at 1 m less the free-field "
              "inverse-square loss -20 log10(d), plus the difference due to the "
              "type and aim of the source. Room reflections are not included "
              "(direct sound only). A source of the type “Directional” uses "
              "the shape and band of the Directivity page. Bipolar has no "
              "single shape, so its difference is taken as 0. The three check "
              "boxes above act here.");
    I18n::reg("asrc_dr_dir", "向きの差 [dB]", "Off-axis [dB]");
    I18n::reg("asrc_dr_away",
              " %1 は受音点のほうを向いていません (向きの差が −12 dB より小さい)。音源リストの「向き」を確かめてください。",
              " %1 does not point at the receiver (more than 12 dB off the axis level). Check the aim in the source list.");
    I18n::reg("asrc_dr_noaim",
              " 向きの差が「—」の音源は、向きか指向性が決まらないので無指向として足しています。",
              " Sources shown with “—” have no usable aim or directivity and are added as omnidirectional.");
    I18n::reg("asrc_dr_src",    "音源",           "Source");
    I18n::reg("asrc_dr_dist",   "距離 [m]",       "Distance [m]");
    I18n::reg("asrc_dr_arrive", "到達 [ms]",      "Arrival [ms]");
    I18n::reg("asrc_dr_delay",  "補正遅延 [ms]",  "Alignment delay [ms]");
    I18n::reg("asrc_dr_level",  "受音レベル [dB]", "Level at receiver [dB]");
    I18n::reg("asrc_dr_none",
              "有効な音源、または有効な受音点がありません。",
              "There is no enabled source, or no enabled receiver.");
    I18n::reg("asrc_dr_sum",
              "受音点 %1 での直接音の合計: 無相関で %2 dB / 同相なら %3 dB "
              "(最大の 1 本は %4 dB)。",
              "Direct sound at receiver %1: %2 dB if uncorrelated, %3 dB if in "
              "phase (the loudest single source is %4 dB).");
    I18n::reg("asrc_dr_clip",
              " 同時駆動でクリップさせないには、同相で重なる最悪ケースを見て "
              "各音源を %1 dB 下げる必要があります。",
              " To stay clip-free when driven together, allowing for the "
              "worst case where they add in phase, each source needs %1 dB of "
              "trim.");
    I18n::reg("asrc_dr_nodelay",
              " 距離自動補正が切ってあるので、到達時刻は最大 %1 ms ずれます。",
              " Distance compensation is off, so the arrivals differ by up to "
              "%1 ms.");
    I18n::reg("asrc_dr_aligned",
              " 補正遅延を入れると全音源の直接音が %1 ms で揃います "
              "(一番遠い音源に合わせます)。",
              " With the alignment delays every direct sound arrives together "
              "at %1 ms (matched to the most distant source).");
    I18n::reg("asrc_coherence", "音源間相互コヒーレンス",
              "Inter-source mutual coherence");
    // signal
    I18n::reg("asrc_wav_section", "WAV ファイル入力", "Audio file");
    I18n::reg("asrc_file", "ファイル", "File");
    I18n::reg("asrc_browse", "📁 参照…", "📁 Browse…");
    I18n::reg("asrc_listen", "▶ 試聴", "▶ Preview");
    I18n::reg("asrc_prep_note",
              "▸ トリム・ゲイン・ハイパスは「トリム → HPF → ゲイン」の順で"
              "適用され、下の波形プレビューと、可聴化 (単発・一括・音響タブ) が"
              "畳み込むドライ音源の両方に効く。"
              "トリムは終了 ≤ 開始のとき全長を使う。HPF は 2 次バタワース "
              "(RBJ biquad, Q=1/√2)。",
              "▸ Trim, gain and the high-pass filter are applied in the order "
              "trim → HPF → gain, and affect both the waveform preview "
              "below and the dry source convolved by the auralisation (single, "
              "batch and the acoustics tab alike). The trim is "
              "ignored when the end is not after the start. The HPF is a "
              "2nd-order Butterworth (RBJ biquad, Q=1/√2).");
    I18n::reg("asrc_prep_applied", "前処理あり", "pre-processed");
    I18n::reg("asrc_prep_empty",
              "トリム範囲が信号の外にあるため、前処理後の信号が空になりました "
              "(設定を見直してください)。",
              "The trim range lies outside the signal, so nothing is left after "
              "pre-processing — please revise the settings.");
    I18n::reg("asrc_formats", "対応形式", "Supported formats");
    I18n::reg("asrc_formats_v", "WAV (整数 16 / 24 / 32 bit、浮動小数点 32 bit)",
              "WAV (16 / 24 / 32-bit integer, 32-bit float)");
    I18n::reg("asrc_ch_note",
              "▸ 可聴化では、全チャンネルの平均を 1 つの音源として鳴らします。標本化周波数が RIR と違うときは、"
              "RIR のほうを自動で合わせます。",
              "▸ The auralization plays the mean of all channels as one source. When the sample rate differs from "
              "the RIR, the RIR is converted automatically.");
    I18n::reg("asrc_srate", "サンプリングレート", "Sample rate");
    // ファイル未選択のうちは値を出さない (実測値と誤認させない — 絶対規則 5)
    I18n::reg("asrc_srate_none", "— (ファイル未選択)", "— (no file selected)");
    I18n::reg("asrc_trim", "トリミング", "Trim");
    I18n::reg("asrc_gain", "ゲイン", "Gain");
    I18n::reg("asrc_hpf", "ハイパス", "High-pass");
    I18n::reg("asrc_hpf_chk", "DC除去 20Hz", "DC removal 20 Hz");
    I18n::reg("asrc_lib_section", "ライブラリ", "Library");
    I18n::reg("asrc_lib_hint",
              "可聴化・明瞭度評価に使う無響録音の"
              "推奨素材一覧 (用途の指針)。",
              "Recommended anechoic recording material for auralization and "
              "intelligibility work (guidance, not files).");
    I18n::reg("asrc_col_bundled", "同梱", "Bundled");
    // 音源データを同梱していない事実と入手先・登録方法を述べる
    I18n::reg("asrc_lib_note",
              "▸ 音源ファイルは同梱していません (再配布ライセンスのため) — "
              "上表は用途別の推奨素材の一覧です。無響録音は配布元 "
              "(EBU SQAM / Openair (Univ. of York) / Bang & Olufsen 無響録音CD / "
              "ODEON・EASE の無響音源など) から入手し、下のボタンで登録すると"
              "入力信号として使えます。",
              "▸ No audio files are bundled (redistribution licences) — the "
              "table above lists recommended material per use case. Obtain "
              "anechoic recordings from their publishers (EBU SQAM, Openair "
              "(Univ. of York), the Bang & Olufsen anechoic CD, the ODEON / "
              "EASE anechoic sets, …) and register one with the button below "
              "to use it as the input signal.");
    I18n::reg("asrc_lib_register", "📁 ファイルを登録して入力信号にする",
              "📁 Register a file as the input signal");
    I18n::reg("asrc_col_material", "素材", "Material");
    I18n::reg("asrc_col_len", "長さ", "Length");
    I18n::reg("asrc_col_use", "用途", "Use");
    I18n::reg("asrc_lib1", "男性スピーチ (日本語)", "Male speech (Japanese)");
    I18n::reg("asrc_lib1u", "STI評価", "STI evaluation");
    I18n::reg("asrc_lib2", "女性スピーチ (英語)", "Female speech (English)");
    I18n::reg("asrc_lib2u", "明瞭度比較", "Intelligibility comparison");
    I18n::reg("asrc_lib3", "クラシック (オーケストラ片チャネル)",
              "Classical (orchestra, one channel)");
    I18n::reg("asrc_lib3u", "音楽残響評価", "Music reverberation evaluation");
    I18n::reg("asrc_lib4", "ピアノ独奏", "Piano solo");
    I18n::reg("asrc_lib4u", "過渡応答試聴", "Transient response listening");
    I18n::reg("asrc_lib5", "クリック (極短パルス)", "Click (very short pulse)");
    I18n::reg("asrc_lib5u", "IRF直接観察", "Direct IRF observation");
    I18n::reg("asrc_lib6", "MLS / TSP スイープ", "MLS / TSP sweep");
    I18n::reg("asrc_lib6u", "正確なIRF測定", "Accurate IRF measurement");
    I18n::reg("asrc_lib7", "ピンクノイズ", "Pink noise");
    I18n::reg("asrc_lib7u", "RT60 / SPL測定", "RT60 / SPL measurement");
    I18n::reg("asrc_lib8_room", "拍手", "Applause");
    I18n::reg("asrc_lib8u_room", "残響推定", "Reverberation estimate");
    I18n::reg("asrc_lib8_uw", "クジラ鳴音", "Whale call");
    I18n::reg("asrc_lib8u_uw", "生物音響", "Bioacoustics");
    I18n::reg("asrc_preview_section", "信号プレビュー", "Waveform preview");
    I18n::reg("asrc_preview_fail", "読み込み失敗: %1", "Load failed: %1");
    // 未読込時は数値を出さない ("—")
    I18n::reg("asrc_preview_none",
              "RMS: — · ピーク: — · 波高率: —",
              "RMS: — · Peak: — · Crest factor: —");
    I18n::reg("asrc_preview_placeholder",
              "▸ ファイル未選択 — 波形は形状のプレースホルダで、実測値では"
              "ありません。ファイルを選ぶと包絡線と RMS/Peak/Crest を"
              "実読込値で表示します。",
              "▸ No file selected — the waveform is a shape placeholder, not "
              "measured data. Choose a file to show the real envelope and "
              "RMS / Peak / crest factor.");
    // 書式は日英共通 (数値と単位のみ)
    I18n::reg("asrc_preview_stats",
              "RMS: %1 dBFS · ピーク: %2 dBFS · 波高率: %3 dB",
              "RMS: %1 dBFS · Peak: %2 dBFS · Crest factor: %3 dB");
    // WAV 試聴 (外部 CLI プレイヤ — QtMultimedia は使わない)
    I18n::reg("asrc_listen_title", "WAV 試聴", "WAV preview");
    I18n::reg("asrc_play_nofile", "ファイルが見つかりません: %1",
              "File not found: %1");
    I18n::reg("asrc_play_noplayer",
              "再生用プレイヤが見つかりません (PATH を確認)。ffplay / aplay / "
              "afplay のいずれかが必要です — macOS: 標準の afplay または "
              "brew install ffmpeg / Linux: apt install ffmpeg または "
              "alsa-utils。",
              "No audio player found on PATH. One of ffplay / aplay / afplay "
              "is required — macOS: built-in afplay or brew install ffmpeg / "
              "Linux: apt install ffmpeg or alsa-utils.");
    // directivity
    I18n::reg("asrc_dir_section", "指向性パターン", "Directivity");
    I18n::reg("asrc_dir_hint",
              "音源リストで種類を「指向性」にした音源の形です。同時駆動の見積りに使います。"
              "音響ソルバーへ渡せるのは一次指向性だけです。",
              "The shape of the sources whose type is “Directional” in the source list. It is used by the level estimate. "
              "Only first-order patterns can be passed to the acoustic solvers.");
    I18n::reg("asrc_dk", "形の決め方", "Shape from");
    I18n::reg("asrc_dk0", "一次指向性 (カーディオイドなど)", "First-order pattern (cardioid etc.)");
    I18n::reg("asrc_dk1", "円形ピストン (口径から計算)", "Circular piston (from the diameter)");
    I18n::reg("asrc_dk2", "ホーン (公称の指向角)", "Horn (nominal coverage)");
    I18n::reg("asrc_dk3", "ラインアレイの要素 (高さから計算)", "Line array element (from the height)");
    I18n::reg("asrc_dk4", "測定した指向性 (CSV / FRD)", "Measured directivity (CSV / FRD)");
    I18n::reg("asrc_dn0",
              "音圧が a + (1 − a)·cosθ に比例する形で、どの帯域でも同じです。",
              "The pressure follows a + (1 − a)·cosθ, the same in every band.");
    I18n::reg("asrc_dn1",
              "広い壁に埋めた、一様に動く円板の式です。壁の後ろへは音が出ません。箱に入ったスピーカーでは、低い音ほど後ろへ回り込むので、"
              "この式より広がります。値は 1 オクターブの帯域のエネルギー平均です。",
              "The formula for a disc that moves uniformly in a large wall. No sound goes behind the wall. With a loudspeaker in a "
              "box, low frequencies bend round to the rear, so the real pattern is wider. Values are energy means over an octave.");
    I18n::reg("asrc_dn2",
              "正面から 6 dB 下がる方向までの全幅を入れます。角度の 2 乗で下がり、−20 dB で止まる形で、どの帯域でも同じとみなします。",
              "Enter the full width between the directions 6 dB below the axis. The level falls with the square of the angle down to "
              "−20 dB, and is taken as the same in every band.");
    I18n::reg("asrc_dn3",
              "縦に長い音源 1 台の形です。垂直は高さの分だけ一様に鳴る直線音源の式、水平は公称の指向角で、方位と仰角の積とみなします。"
              "何台か積んだときの形は「アレイ・ライン音源」ページで計算します。値は 1 オクターブの帯域のエネルギー平均です。",
              "The shape of one tall element: vertically the formula for a uniform line source of that height, horizontally the "
              "nominal coverage, taken as the product of azimuth and elevation. The Array page computes a stack of them. Values "
              "are energy means over an octave.");
    I18n::reg("asrc_dn4",
              "水平面と垂直面の間の向きは、2 つの面の値から補います。縦長の音源のように片方の面だけ鋭い形では、指向係数が実際より"
              "小さめに出ます。値は 1 オクターブの帯域のエネルギー平均です。測った周波数の外は、"
              "端の値のままです。読み込んだ測定値は、ホール解析タブのスピーカーでも選べます。",
              "Directions between the two planes are interpolated from both. When only one plane is narrow, as with a tall source, Q "
              "comes out lower than it really is. Values are energy means over an octave; outside the "
              "measured frequencies the end value is kept. The loaded data can also be chosen for the loudspeakers of the Hall "
              "Analysis tab.");
    I18n::reg("asrc_dn4_none",
              "測定値がまだありません。「読み込む」で選んでください。それまでは無指向として扱います。",
              "There are no measured data yet. Choose them with “Load”. Until then the source is treated as omnidirectional.");
    I18n::reg("asrc_model_section", "指向性の形", "Shape");
    I18n::reg("asrc_m_omni", "無指向性", "Omni");
    I18n::reg("asrc_m_card", "カーディオイド", "Cardioid");
    I18n::reg("asrc_m_super", "スーパーカーディオイド", "Supercardioid");
    I18n::reg("asrc_m_hyper", "ハイパーカーディオイド", "Hypercardioid");
    I18n::reg("asrc_m_fig8", "双指向性", "Figure-8");
    I18n::reg("asrc_dp_pattern", "種類", "Pattern");
    I18n::reg("asrc_dp_dia", "振動板の直径", "Diaphragm diameter");
    I18n::reg("asrc_dp_h", "水平の指向角", "Horizontal coverage");
    I18n::reg("asrc_dp_v", "垂直の指向角", "Vertical coverage");
    I18n::reg("asrc_dp_height", "音源の高さ", "Source height");
    I18n::reg("asrc_dp_data", "測定値", "Data");
    I18n::reg("asrc_dp_load", "📂 読み込む…", "📂 Load…");
    I18n::reg("asrc_dp_nodata", "(なし)", "(none)");
    I18n::reg("asrc_dp_filter", "指向性の測定値 (*.csv *.txt *.frd);;すべてのファイル (*)",
              "Measured directivity (*.csv *.txt *.frd);;All files (*)");
    I18n::reg("asrc_dp_formats",
              "1 行目が「angle, 125, 250, …」(水平だけ) か「plane, angle, 125, …」(plane は H か V) の CSV、または角度ごとの"
              "周波数特性 (FRD。ファイル名に「hor 30」「ver -10」のように面と角度) を、全部まとめて選びます。CLF / GLL / XGLC / SPK / "
              "SO8 は読めません。",
              "Choose a CSV whose first line is “angle, 125, 250, …” (horizontal only) or “plane, angle, 125, …” (plane is H or V), "
              "or one frequency response per angle (FRD, with the plane and angle in the name, such as “hor 30” or “ver -10”), all "
              "together. CLF, GLL, XGLC, SPK and SO8 files cannot be read.");
    I18n::reg("asrc_dp_info", "水平 %1 方向、垂直 %2、%3〜%4 Hz。", "%1 horizontal directions, vertical: %2, %3 to %4 Hz.");
    I18n::reg("asrc_dp_vn", "%1 方向", "%1 directions");
    I18n::reg("asrc_dp_v0", "なし (正面の軸のまわりに対称とみなします)", "none (taken as symmetric about the axis)");
    I18n::reg("asrc_dp_band", "図と見積りの帯域", "Band of the plot and the estimate");
    I18n::reg("asrc_dp_csv", "帯域ごとの指向性を CSV に保存…", "Save the directivity per band as CSV…");
    I18n::reg("asrc_dp_csv_ok", "保存しました: %1", "Saved: %1");
    I18n::reg("asrc_dp_csv_ng", "保存できませんでした: %1", "Could not be saved: %1");
    I18n::reg("asrc_band_section", "周波数別指向性", "Per-band directivity");
    I18n::reg("asrc_col_band", "帯域", "Band");
    I18n::reg("asrc_col_h6", "水平 -6 dB の幅", "Horizontal -6 dB width");
    I18n::reg("asrc_col_v6", "垂直 -6 dB の幅", "Vertical -6 dB width");
    I18n::reg("asrc_col_q", "指向係数 Q", "Q");
    I18n::reg("asrc_polar_section", "指向性の図", "Polar plot");
    I18n::reg("asrc_polar_hint",
              "正面が 0 dB、外側の円から内へ 6 dB ずつです。緑の実線が水平面、橙の破線が垂直面。左半分は、水平面では音源から見て左、"
              "垂直面では上です。",
              "The axis is 0 dB and each circle inwards is 6 dB less. Green solid line: horizontal plane; orange dashed line: "
              "vertical plane. The left half is the left of the source in the horizontal plane, and up in the vertical plane.");
    I18n::reg("asrc_fr_section", "正面の周波数特性", "On-axis frequency response");
    I18n::reg("asrc_fr_note_model",
              "計算で決めた形は、正面を基準にしています。正面の周波数特性は含まないので、どの周波数でも 0 dB です。",
              "Computed shapes are relative to the axis. They do not contain an on-axis response, so it is 0 dB at every frequency.");
    I18n::reg("asrc_fr_note_file",
              "測ったままのレベルです。見積りには使いません (使うのは正面との差だけです)。",
              "The level as measured. It is not used in the estimate (only the difference from the axis is).");
    // array
    I18n::reg("asrc_array_section", "ラインアレイ (EASE / d&&b / L-Acoustics 風)",
              "Line array (EASE / d&&b / L-Acoustics style)");
    I18n::reg("asrc_array_hint",
              "複数スピーカーをライン状に配置し、各要素の遅延・ゲインで指向性を制御。"
              "コンサートホール・PA システム設計に必須。",
              "Multiple loudspeakers placed in a line; directivity is controlled "
              "by per-element delay and gain. Essential for concert hall and PA "
              "system design.");
    I18n::reg("asrc_elems", "要素数", "Elements");
    I18n::reg("asrc_spacing", "要素間距離", "Element spacing");
    I18n::reg("asrc_curve", "カーブ", "Curve");
    I18n::reg("asrc_c_straight", "直線", "Straight");
    I18n::reg("asrc_c_j", "Jカーブ", "J-curve");
    I18n::reg("asrc_c_banana", "バナナ", "Banana");
    I18n::reg("asrc_c_custom", "カスタム", "Custom");
    I18n::reg("asrc_splay", "各要素の傾斜", "Per-element splay");
    I18n::reg("asrc_splay_unit", "° (上から)", "° (from top)");
    I18n::reg("asrc_dg_section", "遅延・ゲイン", "Delay & gain");
    I18n::reg("asrc_steer_auto", "自動算出 (受聴範囲指定)",
              "Automatic (specify listening range)");
    I18n::reg("asrc_coverage", "目標カバレッジ", "Target coverage");
    I18n::reg("asrc_uniform", "均一性目標", "Uniformity target");
    I18n::reg("asrc_grating", "蜂巣構造防止 (グレーティングローブ抑制)",
              "Grating lobe suppression");
    I18n::reg("asrc_airabs", "空気吸収の補償",
              "Air absorption compensation");
    I18n::reg("asrc_steer_unit", "° (下向き正)", "° (down positive)");
    I18n::reg("asrc_air_tip",
              "遠くを向いた箱ほど空気で高音が減る分を、箱ごと・帯域ごとに上げます。いちばん近くを向いた箱が 0 dB です。",
              "Raises each box, band by band, by the treble the air takes on its longer throw. The box with the shortest "
              "throw stays at 0 dB.");
    I18n::reg("asrc_steer_note", "客席でいちばん小さい音が最も大きくなる向き: %1°", "Best angle for the quietest seat: %1 deg");
    I18n::reg("asrc_top", "最上段の箱の高さ", "Height of the top box");
    I18n::reg("asrc_ear", "耳の高さ (手前 / 奥)", "Ear height (front / back)");
    I18n::reg("asrc_airstate", "気温 / 相対湿度", "Temperature / relative humidity");
    I18n::reg("asrc_fit", "傾斜を客席に合わせる", "Fit the splay to the seats");
    I18n::reg("asrc_fit_tip",
              "最上段の箱を奥の席、最下段の箱を手前の席へ向けます。J カーブは下の箱ほど角度を増やし、バナナは等間隔にします。",
              "Aims the top box at the back seats and the bottom box at the front seats. A J-curve opens up towards the "
              "bottom; a banana has equal angles.");
    I18n::reg("asrc_fit_ng", "この高さと範囲では作れません。最上段の高さか受聴範囲を変えてください。",
              "Not possible with this height and range. Change the height of the top box or the listening range.");
    I18n::reg("asrc_cov_section", "客席に沿ったレベル", "Level along the seats");
    I18n::reg("asrc_cov_hint",
              "席ごとに、箱までの実際の距離と角度で音を足し合わせます。空気吸収を含み、床や壁の反射と、箱そのものの周波数特性は含みません。"
              "0 dB は箱 1 台の正面 1 m の大きさで、絶対 SPL ではありません。",
              "At each seat the boxes are summed with their actual distance and angle. Air absorption is included; reflections "
              "from the floor and walls and the response of the box itself are not. 0 dB is one box at 1 m on axis, not absolute SPL.");
    I18n::reg("asrc_cov_x", "距離 [m]", "Distance [m]");
    I18n::reg("asrc_cov_band", "帯域", "Band");
    I18n::reg("asrc_cov_spread", "ばらつき [± dB]", "Spread [± dB]");
    I18n::reg("asrc_cov_fn", "奥 − 手前 [dB]", "Back − front [dB]");
    I18n::reg("asrc_cov_air", "奥の席の空気吸収 [dB]", "Air loss at the back [dB]");
    I18n::reg("asrc_cov_comp", "補償の最大 [dB]", "Largest boost [dB]");
    I18n::reg("asrc_cov_judge", "目標", "Target");
    I18n::reg("asrc_cov_ok", "範囲内", "Within");
    I18n::reg("asrc_cov_ng", "超過", "Exceeded");
    I18n::reg("asrc_cov_legend", "青の実線: %1 のレベル。灰色の破線: 目標の幅 (±%2 dB、レベルの中央が中心)。",
              "Blue solid line: level at %1. Grey dashed lines: the target width (±%2 dB around the middle of the levels).");
    I18n::reg("asrc_cov_bad", "受聴範囲の奥を手前より遠くにしてください。", "The far end of the listening range must be beyond the near end.");
    // ── 合成された指向性 (実計算) ────────────────────────────────────────
    I18n::reg("asrc_beam_section", "合成された指向性 (鉛直面)",
              "Synthesised directivity (vertical plane)");
    I18n::reg("asrc_beam_hint",
              "上の素子数・素子間隔・splay・ステアリングから遠方界の和を取った"
              "ものです。素子は箱の高さぶんの連続線音源とみなしています。"
              "レベルは最大を 0 dB とした相対値で、絶対 SPL ではありません。",
              "The far-field sum of the element count, spacing, splay and "
              "steering above. Each cabinet is modelled as a continuous line "
              "source as tall as the box spacing. Levels are relative to the "
              "maximum, not absolute SPL.");
    I18n::reg("asrc_beam_freq", "評価周波数", "Evaluation frequency");
    I18n::reg("asrc_beam_x", "角度 [° 下向き正]", "Angle [deg, down positive]");
    I18n::reg("asrc_beam_item", "項目", "Quantity");
    I18n::reg("asrc_beam_value", "値", "Value");
    I18n::reg("asrc_beam_peak", "最大方向", "Peak direction");
    I18n::reg("asrc_beam_hpbw", "主ローブの 3 dB 幅", "Main-lobe 3 dB width");
    I18n::reg("asrc_beam_cov", "−6 dB が及ぶ角度範囲",
              "Angles covered within 6 dB");
    I18n::reg("asrc_beam_sll", "主ローブ外の最大", "Highest lobe outside");
    I18n::reg("asrc_beam_len", "アレイ長 (素子数 × 間隔)",
              "Array length (elements x spacing)");
    I18n::reg("asrc_beam_gl", "グレーティングローブ出現周波数",
              "Grating-lobe onset frequency");
    I18n::reg("asrc_beam_glwarn",
              "評価周波数がグレーティングローブの出現周波数を超えています — "
              "主ビームと同じ高さのローブが別方向に立ちます。素子間隔を "
              "狭めるか、評価周波数を下げてください。",
              "The evaluation frequency is above the grating-lobe onset, so a "
              "lobe as strong as the main beam appears in another direction. "
              "Use a smaller spacing or a lower frequency.");
    I18n::reg("asrc_beam_bad",
              "素子数 (1〜128) か素子間隔が正しくないため合成できません。",
              "The element count (1 to 128) or the spacing is not valid, so "
              "nothing can be synthesised.");
    // ── サブアレイ ───────────────────────────────────────────────────────
    I18n::reg("asrc_sub_single",
              "単発なので指向性は生まれません (低域では無指向)。",
              "A single box has no directivity (omnidirectional at low "
              "frequencies).");
    I18n::reg("asrc_sub_fb",
              "遅延に見合う間隔 %1 m (= c·τ) としたときの前後比 %2 dB "
              "(前方 %3 dB / 後方 %4 dB、%5 Hz)。前方が最大になるのは %6 Hz "
              "(間隔 = λ/4) です。",
              "With the spacing %1 m that matches the delay (= c·tau), the "
              "front-to-back ratio is %2 dB (front %3 dB / back %4 dB at "
              "%5 Hz). The front output peaks at %6 Hz (spacing = lambda/4).");
    I18n::reg("asrc_sub_needrev",
              "後方を全周波数で打ち消すには「リアを逆相にする」が要ります "
              "(同相のままだと打ち消せる周波数が限られます)。",
              "Cancelling the rear at every frequency needs the rear box "
              "reversed in polarity; in phase, only some frequencies cancel.");
    I18n::reg("asrc_sub_bad",
              "リア遅延が数値として読めないため計算できません。",
              "The rear delay is not a number, so nothing can be computed.");
    I18n::reg("asrc_sub_section", "サブウーファアレイ", "Sub array");
    I18n::reg("asrc_layout", "配置", "Layout");
    I18n::reg("asrc_l_single", "単発", "Single");
    I18n::reg("asrc_l_endfire", "エンドファイア", "End-fire");
    I18n::reg("asrc_l_cardioid", "カーディオイド", "Cardioid");
    I18n::reg("asrc_l_gradient", "勾配", "Gradient");
    I18n::reg("asrc_rev_rear", "後方の位相反転", "Polarity invert (rear)");
    I18n::reg("asrc_rev_chk", "ON (前方放射重視)",
              "ON (front radiation priority)");
    I18n::reg("asrc_delay_rear", "後方の遅延", "Delay (rear)");
    // aural
    I18n::reg("asrc_aural_section", "可聴化", "Auralization");
    I18n::reg("asrc_aural_hint",
              "部屋の響き (RIR) と入力 WAV を畳み込んで、その場所で聞こえる音を作ります。RIR は、直方体の室なら観測点を選ぶだけで計算します。測定した RIR や外部ソルバーの RIR も選べます。",
              "Convolves the room response (RIR) with the input WAV to make the sound heard at that place. For a box-shaped room, choose an observation point and the RIR is computed. A measured RIR or one from an external solver can be used too.");
    I18n::reg("asrc_conv_section", "畳み込み設定", "Convolution");
    I18n::reg("asrc_input_wav", "入力WAV", "Input WAV");
    I18n::reg("asrc_recv_calc", "観測点 #%1 (%2, %3, %4) m — 鏡像法で計算",
              "Observation point #%1 (%2, %3, %4) m, computed with image sources");
    I18n::reg("asrc_recv_loaded", "RIR 分析の RIR: %1", "RIR of the RIR analysis: %1");
    I18n::reg("asrc_recv_file", "%1 の RIR: %2", "RIR of %1: %2");
    I18n::reg("asrc_oc_tip", "WAV の RIR を使うときは、出力のチャネル数は RIR と同じです。",
              "With an RIR from a WAV file, the output has as many channels as the RIR.");
    I18n::reg("asrc_hrtf_sphere", "剛な球の頭 (計算)", "Rigid sphere (computed)");
    I18n::reg("asrc_out_tip", "フォルダを書かなければ、プロジェクト (未保存なら入力 WAV) と同じフォルダに書きます。",
              "Without a folder, the file goes next to the project, or next to the input WAV if the project is not saved.");
    I18n::reg("asrc_mix", "音源リストの音源を、それぞれの位置から同時に鳴らす", "Play the listed sources together, each from its own position");
    I18n::reg("asrc_mix_tip",
              "「音源一覧」で有効で、信号に WAV を選んだ音源を使います。音源ごとに RIR を計算して足します。"
              "1 m でのレベルの差は、WAV の平均の強さ (RMS) を合わせてから付けます。レベルが最も大きい音源の大きさは"
              "変えません。前処理 (トリム・ゲイン・ハイパス) は掛けません。",
              "Uses the enabled sources of the source list whose signal is a WAV file. An RIR is computed for each and "
              "the results are added. The WAV files are first brought to the same average level (RMS), then to their "
              "levels at 1 m; the loudest source is left as it is. The trim, gain and high-pass settings are not applied.");
    I18n::reg("asrc_mix_none", "信号に WAV を選んだ有効な音源がありません。「音源一覧」で設定してください。",
              "No enabled source has a WAV signal. Set one in the source list.");
    I18n::reg("asrc_mix_use", "鳴らす音源: %1", "Sources played: %1");
    I18n::reg("asrc_mix_from", ", %1 s から", ", from %1 s");
    I18n::reg("asrc_mix_skip", "鳴らさない音源 (信号が WAV でない): %1", "Not played (no WAV signal): %1");
    I18n::reg("asrc_mix_omni", "%1 個の音源は、この計算で表せない指向性なので無指向とします。",
              "%1 source(s) have a directivity this calculation cannot represent; they are treated as omnidirectional.");
    I18n::reg("asrc_mix_point", "位置ごとに RIR が要るので、受音点には「鏡像法で計算」と書いた観測点を選んでください。",
              "Each position needs its own RIR: choose an observation point marked as computed by the image-source method.");
    I18n::reg("asrc_mix_moves", "動かす音源: %1。それ以外は止まったまま鳴らします。",
              "Moving: %1. The others stay still.");
    I18n::reg("asrc_mix_turns", "頭の動きは全部の音源に効きます。%1 が鳴り始めたときに動き始めます。",
              "The head movement applies to every source. It starts when %1 starts.");
    I18n::reg("asrc_mix_aim", "音源リスト #%1 の向きを読めません。「+X」や「-Z 30°」の形で入れてください。",
              "The aim of source #%1 cannot be read. Enter it like +X or -Z 30°.");
    I18n::reg("asrc_mix_done", "%1 個の音源を混ぜました。大きさの基準は %2 です。", "%1 sources were mixed; %2 is the level reference.");
    I18n::reg("asrc_r_stop", "中止", "Stop");
    I18n::reg("asrc_r_running", "レンダリング中… %1 %", "Rendering… %1 %");
    I18n::reg("asrc_r_done", "書き出しました: %1\n%2ch、%3 s、最大 %4 dBFS。", "Written: %1\n%2 channels, %3 s, peak %4 dBFS.");
    I18n::reg("asrc_r_clip",
              " ⚠ %1 サンプルが頭打ちになっています。可聴化タブのゲインを「推奨ゲイン適用」にするか、32-bit float で書き出してください。",
              " ⚠ %1 samples are clipped. Set the gain on the Auralization tab to the suggested gain, or write 32-bit float.");
    I18n::reg("asrc_r_clip_float", " ⚠ %1 サンプルが 0 dBFS を超えています (再生すると歪みます)。",
              " ⚠ %1 samples exceed 0 dBFS and will distort on playback.");
    I18n::reg("asrc_r_resampled", "RIR のサンプリング周波数を %1 Hz から %2 Hz に変えました。", "The RIR was resampled from %1 Hz to %2 Hz.");
    I18n::reg("asrc_r_nodry", "入力 WAV を選んでください。", "Choose an input WAV.");
    I18n::reg("asrc_r_noout", "出力ファイルの名前を入れてください。", "Enter an output file name.");
    I18n::reg("asrc_r_same", "出力ファイルが入力 WAV か RIR と同じです。別の名前にしてください。",
              "The output file is the same as the input WAV or the RIR. Use another name.");
    I18n::reg("asrc_r_overwrite", "%1 は既にあります。上書きしますか?", "%1 already exists. Overwrite it?");
    I18n::reg("asrc_r_error", "書き出せませんでした (%1)", "Could not render (%1)");
    I18n::reg("asrc_recv_irf",
              "受音点 (RIR)",
              "Receiver (RIR)");
    I18n::reg("asrc_p1", "P1_center (中央前列)", "P1_center (front centre)");
    I18n::reg("asrc_p2", "P2_left  (左サイド)", "P2_left (left side)");
    I18n::reg("asrc_p3", "P3_back  (後方)", "P3_back (rear)");
    I18n::reg("asrc_p4", "P4_balcony (バルコニー)", "P4_balcony (balcony)");
    I18n::reg("asrc_outch", "出力チャネル", "Output channels");
    I18n::reg("smot_row", "音源と頭の動き", "Source and head motion");
    I18n::reg("asrc_hrtf",
              "頭のモデル (HRTF)",
              "Head model (HRTF)");
    I18n::reg("asrc_hrtf_personal", "測定した頭 (SOFA ファイル…)",
              "Measured head (SOFA file…)");
    I18n::reg("asrc_convmode", "畳み込み方式", "Convolution method");
    I18n::reg("asrc_conv_wired",
              "入力 WAV は可聴化タブのドライ音源と同じものです。複数チャネルの WAV は 1ch に混ぜます。室と吸音率は音響タブの設定を使います。",
              "The input WAV is the same as the dry source on the Auralization tab. A multichannel WAV is mixed to one channel. The room and its absorption come from the Acoustics tab.");
    I18n::reg("asrc_hrtf_why",
              "剛な球の頭は計算で求めます。耳介が無いので、上下と前後は聞き分けにくくなります。測定したデータベース (KEMAR / CIPIC / SADIE II) は第三者のもので、同梱していません。配布元の SOFA ファイルを「測定した頭」で選べば使えます。",
              "The rigid-sphere head is computed. It has no outer ear, so up/down and front/back are hard to tell apart. The measured databases (KEMAR / CIPIC / SADIE II) belong to third parties and are not bundled; choose their SOFA file under \"Measured head\".");
    I18n::reg("asrc_cv_why",
              "畳み込みエンジンは FFT の重畳加算で固定です。直接畳み込みと"
              "分割畳み込みの違いは実時間処理の遅延と CPU 負荷で、"
              "オフラインのレンダリングでは結果が変わりません。",
              "The convolution engine always uses FFT overlap-add. Direct and "
              "partitioned convolution differ only in latency and CPU load for "
              "real-time use; for offline rendering the result is the same.");
    I18n::reg("asrc_recv_none",
              "(RIR も観測点もありません)",
              "(no RIR and no observation point)");
    I18n::reg("asrc_cv_direct", "直接畳み込み", "Direct convolution");
    I18n::reg("asrc_cv_fft", "FFT (オフライン)", "FFT (offline)");
    I18n::reg("asrc_cv_part", "分割畳み込み (リアルタイム)",
              "Partitioned convolution (real-time)");
    I18n::reg("asrc_render_section", "出力", "Render");
    I18n::reg("asrc_outfile", "出力ファイル", "Output file");
    I18n::reg("asrc_mic", "マイク", "Microphones");
    I18n::reg("asrc_bits", "ビット深度", "Bit depth");
    I18n::reg("asrc_btn_render", "🎧 レンダリング", "🎧 Render");
    I18n::reg("asrc_btn_listen2", "▶ 試聴 (ヘッドホン推奨)",
              "▶ Listen (headphones recommended)");
    I18n::reg("asrc_btn_ab", "A/B 比較 (素音 vs 残響付)",
              "A/B compare (dry vs reverberant)");
    I18n::reg("asrc_norender",
              "書き出した WAV がまだありません。先に「レンダリング」を押してください。",
              "No rendered WAV yet. Press Render first.");
    I18n::reg("asrc_ab_handoff",
              "A/B 比較 (dry / wet の書き出しと波形比較) は可聴化 "
              "(Auralization) タブで実行します。入力WAV を可聴化タブの dry "
              "ファイルとして設定しました。",
              "A/B comparison (dry / wet rendering and waveform comparison) "
              "runs in the Auralization tab. The input WAV has been handed "
              "over as the Auralization tab's dry file.");
    I18n::reg("asrc_ab_delegate",
              "A/B 比較 (dry / wet の書き出しと波形比較) は可聴化 "
              "(Auralization) タブで実行します。入力WAV に実在するファイルを"
              "指定すると、ここから dry ファイルとして引き渡します。",
              "A/B comparison (dry / wet rendering and waveform comparison) "
              "runs in the Auralization tab. Point the input WAV to an "
              "existing file to hand it over as the dry file.");
    I18n::reg("asrc_ab_section", "聞き比べ (ABX テスト)", "Listening test (ABX)");
    I18n::reg("asrc_quality_section", "可聴化品質指標",
              "Auralization quality metrics");
    I18n::reg("asrc_col_item", "項目", "Item");
    I18n::reg("asrc_col_value", "値", "Value");
    I18n::reg("asrc_col_verdict", "判定", "Verdict");
    I18n::reg("asrc_q_irflen", "IRF長", "IRF length");
    I18n::reg("asrc_q_enough", "十分", "Sufficient");
    I18n::reg("asrc_q_short", "不足 (T30 未満)", "Too short (< T30)");
    I18n::reg("asrc_q_density", "初期反射密度 (0–50 ms)",
              "Early reflection density (0–50 ms)");
    I18n::reg("asrc_q_good", "良好", "Good");
    I18n::reg("asrc_q_lf", "LF (側方音エネルギー)", "LF (lateral energy)");
    I18n::reg("asrc_q_phase", "位相応答", "Phase response");
    // 可聴化品質指標 — 実測 RIR からの実計算 / 未算出の説明
    I18n::reg("asrc_q_btn", "🔄 実測 RIR から算出",
              "🔄 Compute from measured RIR");
    I18n::reg("asrc_q_idle",
              "▸ この表は「RIR 分析」タブで指定した実測 RIR (WAV) から算出"
              "します — 未算出です。LF (側方音エネルギー) は ISO 3382-1 の "
              "2ch 測定 (無指向性 + 双指向性マイク) が必要で、モノ RIR からは"
              "算出できません。",
              "▸ This table is computed from the measured RIR (WAV) selected "
              "in the RIR analysis tab — not computed yet. LF (lateral energy) "
              "requires the ISO 3382-1 two-channel measurement (omni + "
              "figure-of-eight) and cannot be derived from a mono RIR.");
    I18n::reg("asrc_q_done",
              "▸ 実測 RIR %1 の分析結果です。LF は 2ch 測定が必要なので「—」です。",
              "▸ Computed from the measured RIR %1. LF needs a two-channel measurement, hence “—”.");
    I18n::reg("asrc_q_phase_value", "%1 ms (%2 Hz 帯)", "%1 ms (%2 Hz band)");
    I18n::reg("asrc_q_phase_ok", "目安の %1 ms 以下", "within the %1 ms guide");
    I18n::reg("asrc_q_phase_over", "目安の %1 ms を超過", "above the %1 ms guide");
    I18n::reg("asrc_q_phase_short", "直接音の区間が短く、評価できません", "direct-sound window too short");
    I18n::reg("asrc_q_phase_note",
              "▸ 位相応答は、直接音 (後ろ %1 ms) の帯域ごとの遅れから、振幅だけで決まる最小位相の分を"
              "引いた値です。最も早い帯域を 0 とし、目安に対して最も大きい帯域を示します。\n"
              "　帯域ごと: %2\n"
              "　目安は Blauert & Laws (1978) の可聴しきい値です。試聴の条件によっては 0.6 ms ほどでも"
              "聞き分けられたという報告があるので、目安以下でも「聞こえない」とは言い切れません。",
              "▸ Phase response is the per-band delay of the direct sound (%1 ms after it) minus the "
              "minimum-phase part implied by the magnitude. The earliest band is 0; the band "
              "largest relative to its guide value is shown.\n"
              "  Per band: %2\n"
              "  The guide values are the audibility thresholds of Blauert & Laws (1978). Listeners "
              "have been reported to detect about 0.6 ms under some conditions, so staying within "
              "the guide does not prove inaudibility.");
    I18n::reg("asrc_q_phase_peak",
              "⚠ この区間には、反射らしいピークが直接音の %1 ms 後にあります。床などの反射なら、それより"
              "短い長さにしてください。スピーカー自身の遅れなら、このままで構いません。",
              "⚠ This window contains a reflection-like peak %1 ms after the direct sound. If it is a "
              "real reflection (e.g. the floor), use a shorter window. If it is the loudspeaker's own "
              "delay, leave it as is.");
    I18n::reg("asrc_ph_window", "直接音とみなす長さ", "Direct-sound length");
    I18n::reg("asrc_ph_window_unit", "ms (位相応答用、1〜100)", "ms (for the phase response, 1–100)");
    I18n::reg("asrc_ph_btn", "位相を補正した RIR を保存…", "Save phase-corrected RIR…");
    I18n::reg("asrc_ph_tip",
              "直接音が最小位相になるように、振幅を変えない補正を RIR 全体に掛けて WAV に書きます。"
              "元のファイルは変えません。",
              "Applies a magnitude-preserving correction to the whole RIR so that the direct sound "
              "becomes minimum phase, and writes a WAV. The original file is not changed.");
    I18n::reg("asrc_ph_same", "元の RIR と同じファイルには書けません。", "Cannot overwrite the original RIR.");
    I18n::reg("asrc_ph_busy", "位相を補正しています…", "Correcting the phase…");
    I18n::reg("asrc_ph_done",
              "%1 に保存しました (%2 ch)。可聴化に使うには「RIR 分析」タブでこのファイルを選んでください。",
              "Saved to %1 (%2 ch). Select it in the RIR analysis tab to use it for auralization.");
    I18n::reg("asrc_ph_fail", "位相の補正に失敗しました: %1", "Phase correction failed: %1");
    I18n::reg("asrc_q_norir",
              "実測 RIR が未設定です。「RIR 分析」タブで RIR ファイル (WAV) を"
              "指定してください。",
              "No measured RIR is set. Select a RIR file (WAV) in the RIR "
              "analysis tab first.");
    I18n::reg("asrc_q_nofile", "RIR ファイルが見つかりません: %1",
              "RIR file not found: %1");
    I18n::reg("asrc_q_fail", "分析に失敗しました: %1", "Analysis failed: %1");
    I18n::reg("asrc_q_busy", "分析中…", "Analysing…");
    I18n::reg("asrc_q_refl_n", "%1 個", "%1 events");
    I18n::reg("asrc_q_lf_need",
              "音響タブの鏡像法で計算できます (直方体の室)",
              "use Image-Source on the Acoustics tab (box-shaped rooms)");
    I18n::reg("asrc_uw_norm",
              "正規化・遅延・位相のチェックの、ソルバ入力への反映 "
              "(.ofd に対応キーがありません)",
              "the normalisation / delay / phase check boxes");
    I18n::reg("asrc_uw_norm_ok",
              "基準 SPL と、下の「同時駆動の見積り」(3 つのチェックはここに"
              "効きます)",
              "the reference SPL and the estimate below, which the three check "
              "boxes drive");
    I18n::reg("asrc_uw_array",
              "このページの設定 (ソルバ入力に対応するキーがありません)。"
              "画面の「合成された指向性」と「客席に沿ったレベル」は、この設定から "
              "GUI が実計算したものです",
              "the settings on this page (there is no matching key in the "
              "solver input). The synthesised directivity and the level along the seats shown above are "
              "computed by the GUI from these very settings");
    I18n::reg("asrc_uw_conv", "畳み込み設定 (レンダリング品質・HRTF・出力形式)",
              "the convolution settings (render quality, HRTF, output format)");
    I18n::reg("asrc_ax_rel", "相対レベル [dB]", "rel. level [dB]");
    I18n::reg("asrc_beam_steer", "ビームの向き", "Beam steering");
    I18n::reg("asrc_q_itdg", "ITDG (初期時間遅延)",
              "ITDG (Initial Time Delay Gap)");
    I18n::reg("asrc_polar_info",
              "<b>帯域:</b> %1<br><b>-3 dB の幅 (水平 / 垂直):</b> %2 / %3<br><b>-6 dB の幅 (水平 / 垂直):</b> %4 / %5<br>"
              "<b>前後比:</b> %6<br><b>指向係数 Q:</b> %7 (DI %8 dB)",
              "<b>Band:</b> %1<br><b>-3 dB width (horizontal / vertical):</b> %2 / %3<br><b>-6 dB width (horizontal / vertical):</b> "
              "%4 / %5<br><b>Front to back:</b> %6<br><b>Q:</b> %7 (DI %8 dB)");
    I18n::reg("asrc_over", "%1 dB 以上", "over %1 dB");
    return true;
}();

// 音響アクセント色 (mock の var(--acc-acoustic))
const QColor kAcc("#2E8B57");
const QColor kVertical("#D2691E");

// バッジ風 QLabel (badge / badge ok / badge acc 相当, スタイルは最小限)
QLabel *makeBadge(const QString &text, QWidget *parent,
                  const char *color = nullptr)
{
    auto *l = new QLabel(text, parent);
    l->setStyleSheet(QStringLiteral(
        "QLabel { border: 1px solid palette(mid); border-radius: 3px;"
        " padding: 1px 6px; %1 }")
        .arg(color ? QStringLiteral("color: %1;")
                         .arg(QString::fromLatin1(color))
                   : QString()));
    return l;
}

// 読取専用データ表 (q-table 相当) の共通初期化
void setupTable(QTableWidget *t, const QStringList &headers, int minH)
{
    t->setColumnCount(headers.size());
    t->setHorizontalHeaderLabels(headers);
    t->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    t->verticalHeader()->setVisible(false);
    t->verticalHeader()->setDefaultSectionSize(22);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setMinimumHeight(minH);
}

// 値が無いことを表す表示 (捏造値を出さない箇所は必ずこれ)
const QString kDash = QString::fromUtf8("—");

// 座標セル "x, y, z" の解釈 (区切りはカンマ / 空白どちらでも)。
// 3 個の数値として読めたときだけ true を返し、呼び出し側はそのときだけ
// モデルを書き換える (読めない入力でモデルと表示が食い違わないように、
// 呼び出し側は false のときセル表示をモデル値へ戻す)。
bool parsePosText(const QString &text, double *x, double *y, double *z)
{
    const QStringList parts =
        text.split(QRegularExpression("[,\\s]+"), Qt::SkipEmptyParts);
    if (parts.size() != 3) return false;
    bool ok[3] = { false, false, false };
    const double v0 = parts[0].toDouble(&ok[0]);
    const double v1 = parts[1].toDouble(&ok[1]);
    const double v2 = parts[2].toDouble(&ok[2]);
    if (!ok[0] || !ok[1] || !ok[2]) return false;
    *x = v0; *y = v1; *z = v2;
    return true;
}

QString posText(const AcousticSourceRow &r)
{
    return QStringLiteral("%1, %2, %3")
        .arg(QString::number(r.x_m, 'g', 6), QString::number(r.y_m, 'g', 6),
             QString::number(r.z_m, 'g', 6));
}

// 信号欄がファイルらしいか (自由記述 "chirp 3-5kHz" と区別する)。
// パス区切りを含むか、音声ファイルの拡張子で終わるものをファイルとみなす。
bool looksLikeAudioPath(const QString &s)
{
    const QString t = s.trimmed();
    if (t.isEmpty()) return false;
    if (t.contains(QLatin1Char('/')) || t.contains(QLatin1Char('\\')))
        return true;
    static const char *kExt[] = { ".wav", ".flac", ".aiff", ".aif", ".ogg" };
    for (const char *e : kExt)
        if (t.endsWith(QLatin1String(e), Qt::CaseInsensitive)) return true;
    return false;
}

// 信号セルの表示を整える。ファイルは列が狭いのでファイル名だけを表示し、
// ツールチップにフルパスを出す。実在しないパスはグレー + 「見つかりません」
// (存在しないファイルを設定済みのように見せない)。自由記述はそのまま。
void decorateSignalCell(QTableWidgetItem *it, const QString &signal,
                        const QBrush &missingBrush, const QBrush &normalBrush)
{
    if (!looksLikeAudioPath(signal)) {
        it->setText(tabhelp::shownDefault(signal));
        it->setToolTip(QString());
        it->setForeground(normalBrush);
        return;
    }
    const QFileInfo fi(signal.trimmed());
    it->setText(fi.fileName());
    if (fi.exists() && fi.isFile()) {
        it->setToolTip(fi.absoluteFilePath());
        it->setForeground(normalBrush);
    } else {
        it->setToolTip(ofd::I18n::tr("asrc_sig_missing").arg(signal.trimmed()));
        it->setForeground(missingBrush);
    }
}

// 行の位置と一致する feed の番号 (1 始まり)。無ければ 0。
// 許容誤差 1e-9 m の厳密比較 — 反映ボタンの直後に「ソルバ波源 #n」の対応が
// 見えることが目的なので、これで足りる (近接判定は不要)。
int matchingFeedIndex(const ofd::Project &p, const AcousticSourceRow &r)
{
    const QVector<Feed> &fs = p.feeds();
    for (int i = 0; i < fs.size(); ++i) {
        if (std::fabs(fs[i].x - r.x_m) <= 1e-9 &&
            std::fabs(fs[i].y - r.y_m) <= 1e-9 &&
            std::fabs(fs[i].z - r.z_m) <= 1e-9)
            return i + 1;
    }
    return 0;
}

const int kDirBands = 8;
double dirBandHz(int i) { return 125.0 * std::pow(2.0, i); }
QString dirBandName(int i)
{
    const double f = dirBandHz(i);
    return f < 1000.0 ? QStringLiteral("%1 Hz").arg(f, 0, 'f', 0) : QStringLiteral("%1 kHz").arg(f / 1000.0, 0, 'f', 0);
}

// 下がりきらない (幅が決まらない) ときは「—」
QString beamText(double deg)
{
    return deg < 360.0 ? QStringLiteral("%1°").arg(deg, 0, 'f', deg < 10.0 ? 1 : 0) : kDash;
}

// WAV を外部プレイヤーで再生する (QtMultimedia は依存に追加しない)
void playWavExternal(QWidget *parent, const QString &path)
{
    if (!QFileInfo::exists(path)) {
        QMessageBox::warning(parent, ofd::I18n::tr("asrc_listen_title"),
                             ofd::I18n::tr("asrc_play_nofile").arg(path));
        return;
    }
    if (!ofd::playWav(path))
        QMessageBox::information(parent, ofd::I18n::tr("asrc_listen_title"),
                                 ofd::I18n::tr("asrc_play_noplayer"));
}
} // namespace

// ── PolarPatternView — 水平面と垂直面の指向性 [dB] を QPainter で描く ─────────
PolarPatternView::PolarPatternView(QWidget *parent)
    : QWidget(parent)
{
    setFixedSize(270, 270);
}

void PolarPatternView::setBand(const acoustics::SpeakerBand &band)
{
    m_band = band;
    update();
}

void PolarPatternView::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), palette().base());
    p.setPen(QPen(palette().mid().color(), 1));
    p.drawRect(rect().adjusted(0, 0, -1, -1));

    const double range = 30.0;             // 中心は −30 dB
    p.translate(width() / 2.0, height() / 2.0);
    const double s = qMin(width(), height()) / 2.0 - 18.0;
    QPen grid(palette().mid().color(), 1);
    grid.setDashPattern({ 2, 2 });
    p.setPen(grid);
    p.setBrush(Qt::NoBrush);
    for (int db = 0; db < 30; db += 6)
        p.drawEllipse(QPointF(0, 0), s * (1.0 - db / range), s * (1.0 - db / range));
    grid.setDashPattern({ 1, 2 });
    p.setPen(grid);
    for (int a = 0; a < 180; a += 30) {
        const QPointF e(s * std::cos(a * M_PI / 180.0), s * std::sin(a * M_PI / 180.0));
        p.drawLine(-e, e);
    }

    // 正面を上に描く。正の角度 (左、上) は図の左
    const auto curve = [&](const std::vector<double> &c, const QColor &color, bool fill, Qt::PenStyle style) {
        QPainterPath path;
        for (int d = -180; d <= 180; d += 1) {
            const double db = c.empty() ? 0.0 : c[std::size_t(180 + d)];
            const double r = s * std::max(0.0, 1.0 + db / range), th = d * M_PI / 180.0;
            const QPointF pt(-r * std::sin(th), -r * std::cos(th));
            if (d == -180) path.moveTo(pt); else path.lineTo(pt);
        }
        path.closeSubpath();
        QColor inside = color;
        inside.setAlphaF(0.2f);
        p.setPen(QPen(color, 1.6, style));
        p.setBrush(fill ? QBrush(inside) : QBrush(Qt::NoBrush));
        p.drawPath(path);
    };
    curve(m_band.h, kAcc, true, Qt::SolidLine);
    curve(m_band.v, kVertical, false, Qt::DashLine);

    p.setPen(palette().text().color());
    QFont f = p.font();
    f.setPointSizeF(7.5);
    p.setFont(f);
    const auto text = [&](double x, double y, const QString &t) { p.drawText(QRectF(x - 24, y - 7, 48, 14), Qt::AlignCenter, t); };
    text(0, -s - 9, QStringLiteral("0°"));
    text(0, s + 9, QStringLiteral("180°"));
    text(-s - 5, -9, QStringLiteral("90°"));
    text(s + 5, -9, QStringLiteral("90°"));
    for (int db : { 6, 12, 18, 24 })
        text(s * (1.0 - db / range) * std::sin(M_PI / 12.0) + 6, -s * (1.0 - db / range) * std::cos(M_PI / 12.0), QStringLiteral("−%1").arg(db));
}

// ── AcousticSourceTab ───────────────────────────────────────────────────────
AcousticSourceTab::AcousticSourceTab(Project *project, QWidget *parent)
    : QScrollArea(parent), m_p(project)
{
    auto *body = new QWidget(this);
    auto *v = new QVBoxLayout(body);
    v->setContentsMargins(8, 8, 8, 8);
    v->setSpacing(8);

    m_tabs = new QTabWidget(body);
    m_tabs->setDocumentMode(true);
    m_tabs->addTab(buildSourcesPage(),     I18n::tr("asrc_tab_sources"));
    m_tabs->addTab(buildSignalPage(),      I18n::tr("asrc_tab_signal"));
    m_tabs->addTab(buildDirectivityPage(), I18n::tr("asrc_tab_directivity"));
    m_tabs->addTab(buildArrayPage(),       I18n::tr("asrc_tab_array"));
    m_tabs->addTab(buildAuralPage(),       I18n::tr("asrc_tab_aural"));
    v->addWidget(m_tabs);

    v->addStretch(1);
    setWidget(body);
    setWidgetResizable(true);
    setFrameShape(QFrame::NoFrame);

    connect(project, &Project::loaded, this, &AcousticSourceTab::refresh);
    connect(project, &Project::domainChanged,
            this, &AcousticSourceTab::onDomainChanged);
    onDomainChanged();
    refresh();
}

bool AcousticSourceTab::isUnderwater() const
{
    return m_p->activeDomain() == Domain::Underwater;
}

// ── page: sources ───────────────────────────────────────────────────────────
QWidget *AcousticSourceTab::buildSourcesPage()
{
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setSpacing(8);

    auto *s = new SectionBox(I18n::tr("asrc_sources_section"), page);
    m_srcHint = new QLabel(s);
    m_srcHint->setWordWrap(true);
    s->vbox()->addWidget(m_srcHint);

    m_srcTable = new QTableWidget(0, 10, s);   // 8 = ソルバ波源マーカー、9 = 開始
    m_srcTable->setObjectName(QStringLiteral("asrcSourceTable"));
    m_srcTable->horizontalHeader()->setSectionResizeMode(
        QHeaderView::ResizeToContents);
    m_srcTable->horizontalHeader()->setStretchLastSection(true);
    m_srcTable->verticalHeader()->setVisible(false);
    m_srcTable->verticalHeader()->setDefaultSectionSize(22);
    m_srcTable->setMinimumHeight(190);
    s->vbox()->addWidget(m_srcTable);
    // 音源一覧はモデル (.ofdx) と接続済み — どこまで効くかを注記する
    m_srcModelNote = new QLabel(I18n::tr("asrc_src_model_note"), s);
    m_srcModelNote->setWordWrap(true);
    m_srcModelNote->setStyleSheet("font-size:11px; color:palette(mid);");
    s->vbox()->addWidget(m_srcModelNote);
    // 有効な音源の数と、その数が解析にどう効くかを出す。
    // 「音源が多くて大丈夫か」は数が見えないと判断できない。
    m_srcCountNote = new QLabel(s);
    m_srcCountNote->setWordWrap(true);
    m_srcCountNote->setStyleSheet("font-size:11px;");
    s->vbox()->addWidget(m_srcCountNote);

    auto *row = new QHBoxLayout();
    auto *addBtn = new QPushButton(I18n::tr("asrc_btn_addfile"), s);
    auto *delBtn = new QPushButton(I18n::tr("asrc_btn_delrow"), s);
    auto *libBtn = new QPushButton(I18n::tr("asrc_btn_clflib"), s);
    m_presetBtn = new QPushButton(s);
    // CLF / GLL は読めない。無効化だけでは「なぜ押せないのか」が分からないので、
    // ボタンの文言とツールチップの両方に理由と代わりの方法を書く。
    tabhelp::markNotImplemented(libBtn, I18n::tr(tabhelp::notimpl::kParser));
    libBtn->setText(I18n::tr("asrc_btn_clflib_ni"));
    libBtn->setToolTip(I18n::tr("asrc_clflib_note"));
    row->addWidget(addBtn);
    row->addWidget(delBtn);
    row->addStretch(1);
    s->vbox()->addLayout(row);
    // ボタンを 1 行に並べると左ペインの幅で文言が切れて読めないため、
    // ライブラリ/プリセットは 2 行目へ分ける。
    auto *row2 = new QHBoxLayout();
    row2->addWidget(libBtn);
    row2->addWidget(m_presetBtn);
    row2->addStretch(1);
    s->vbox()->addLayout(row2);
    // 無効ボタンの理由と代替手段 (ツールチップは隠れて気付かれにくい)
    auto *clfNote = new QLabel(I18n::tr("asrc_clflib_note"), s);
    clfNote->setWordWrap(true);
    clfNote->setStyleSheet("font-size:11px; color:#B8860B;");
    s->vbox()->addWidget(clfNote);

    // 信号 (WAV) の割り当て — 「信号」列は直接編集もできるが、ファイル選択の
    // 導線が無いと実質設定できないため選択行に対するボタンを置く
    auto *sigRow = new QHBoxLayout();
    m_sigPickBtn = new QPushButton(I18n::tr("asrc_btn_sigpick"), s);
    m_sigPickBtn->setObjectName(QStringLiteral("asrcSigPickBtn"));
    m_sigPickBtn->setToolTip(I18n::tr("asrc_sig_btn_tip"));
    m_sigClearBtn = new QPushButton(I18n::tr("asrc_btn_sigclear"), s);
    m_sigClearBtn->setObjectName(QStringLiteral("asrcSigClearBtn"));
    m_sigClearBtn->setToolTip(I18n::tr("asrc_sig_clear_tip"));
    sigRow->addWidget(m_sigPickBtn);
    sigRow->addWidget(m_sigClearBtn);
    sigRow->addStretch(1);
    s->vbox()->addLayout(sigRow);

    // 音源リスト → ソルバ波源 (feed) への反映導線 (室内音響のみ —
    // 水中は BELLHOP が feed を使わないため onDomainChanged() で隠す)
    auto *syncRow = new QHBoxLayout();
    m_syncBtn = new QPushButton(I18n::tr("asrc_btn_sync"), s);
    syncRow->addWidget(m_syncBtn);
    syncRow->addStretch(1);
    s->vbox()->addLayout(syncRow);
    m_syncNote = new QLabel(I18n::tr("asrc_sync_note"), s);
    m_syncNote->setWordWrap(true);
    m_syncNote->setStyleSheet("font-size:11px; color:palette(mid);");
    s->vbox()->addWidget(m_syncNote);
    v->addWidget(s);

    // 表の編集 → モデル (セル単位。不正入力はセル表示をモデル値へ戻す)
    connect(m_srcTable, &QTableWidget::cellChanged, this,
            [this](int r, int c) {
                if (m_updating) return;
                applySourceCell(r, c);
            });
    // 最終行「＋ 音源を追加…」のクリックで 1 行追加 (mock の追加行)
    connect(m_srcTable, &QTableWidget::cellClicked, this, [this](int r, int) {
        if (r == sourceList().size()) {
            AcousticSourceRow n;
            n.name = I18n::tr("asrc_new_src");
            n.level_dB = isUnderwater() ? m_p->underwater().sonarSL_dB
                                        : m_p->acoustic().srcSPL_dB;
            addSourceRow(n);
        }
    });
    // ファイルから追加: 実ファイルを選び、信号欄にそのファイルを持つ音源を作る
    connect(addBtn, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(
            this, I18n::tr("asrc_btn_addfile"), QString(),
            I18n::tr("asrc_sig_filter"));
        if (path.isEmpty()) return;
        AcousticSourceRow n;
        n.name = QFileInfo(path).completeBaseName();
        n.signal = path;
        n.level_dB = isUnderwater() ? m_p->underwater().sonarSL_dB
                                    : m_p->acoustic().srcSPL_dB;
        addSourceRow(n);
    });
    // 🎵 信号 (WAV) を選択 — 選択行の signal にフルパスを保存する。
    // 行が選ばれていない場合はボタンを無効化せず理由を表示する
    // (行選択の度に有効/無効を持ち回らずに済み、理由も伝わる)。
    connect(m_sigPickBtn, &QPushButton::clicked, this, [this] {
        QVector<AcousticSourceRow> &list = sourceList();
        const int r = m_srcTable->currentRow();
        if (r < 0 || r >= list.size()) {
            QMessageBox::information(this, I18n::tr("asrc_sig_title"),
                                     I18n::tr("asrc_sig_norow"));
            return;
        }
        const QString path = QFileDialog::getOpenFileName(
            this, I18n::tr("asrc_sig_title"), list[r].signal,
            I18n::tr("asrc_sig_filter"));
        if (path.isEmpty()) return;   // キャンセル — モデルは変えない
        list[r].signal = path;
        refreshSourceTable();
        m_p->touch();
    });
    connect(m_sigClearBtn, &QPushButton::clicked, this, [this] {
        QVector<AcousticSourceRow> &list = sourceList();
        const int r = m_srcTable->currentRow();
        if (r < 0 || r >= list.size()) {
            QMessageBox::information(this, I18n::tr("asrc_sig_title"),
                                     I18n::tr("asrc_sig_norow"));
            return;
        }
        if (list[r].signal.isEmpty()) {
            QMessageBox::information(this, I18n::tr("asrc_sig_title"),
                                     I18n::tr("asrc_sig_noclear"));
            return;
        }
        list[r].signal.clear();
        refreshSourceTable();
        m_p->touch();
    });
    connect(delBtn, &QPushButton::clicked, this, [this] {
        const int r = m_srcTable->currentRow();
        QVector<AcousticSourceRow> &list = sourceList();
        if (r >= 0 && r < list.size()) {
            list.removeAt(r);
            refreshSourceTable();
            m_p->touch();
        }
    });
    // プリセット投入: ドメイン既定の構成を追記する (既存行は消さない)
    connect(m_presetBtn, &QPushButton::clicked, this, [this] {
        QVector<AcousticSourceRow> &list = sourceList();
        const QVector<AcousticSourceRow> preset =
            isUnderwater() ? defaultSonarSources() : defaultAcousticSources();
        for (const AcousticSourceRow &r : preset) list.push_back(r);
        refreshSourceTable();
        m_p->touch();
    });
    // 反映: 有効行の位置と指向性を feed へ書き込む (確認ダイアログ付き)。
    // 有効行 0 のときはボタン無効化ではなくメッセージで理由を示す
    // (チェック切替の度の再計算を持ち回らずに済み、理由も伝わる)。
    connect(m_syncBtn, &QPushButton::clicked, this, [this] {
        int enabled = 0;
        for (const AcousticSourceRow &r : m_p->acoustic().sources)
            if (r.enabled) ++enabled;
        if (enabled == 0) {
            QMessageBox::information(this, I18n::tr("asrc_sync_title"),
                                     I18n::tr("asrc_sync_none"));
            return;
        }
        const int nOld = int(m_p->feeds().size());
        QString msg = I18n::tr("asrc_sync_confirm").arg(nOld).arg(enabled);
        // 室外の音源をそのまま feed にするとソルバーが弾く (既定の音源リストは
        // 大ホール向けの座標なので、小さい室では実際にこれで落ちる)。
        // 反映する前にここで気づけるよう、件数と室の範囲を確認文に足す。
        int outside = 0;
        bool meshOk = true;
        for (int a = 0; a < 3; ++a)
            if (!m_p->mesh(a).isValid()) meshOk = false;
        if (meshOk) {
            double lo[3], hi[3];
            for (int a = 0; a < 3; ++a) {
                lo[a] = m_p->mesh(a).min();
                hi[a] = m_p->mesh(a).max();
            }
            // 三角形メッシュの室 (ADR-0019) なら、箱ではなく室の内外で見る
            const roommesh::Model room(m_p->acoustic().roomMesh);
            const bool shaped = room.check().ok();
            if (shaped) {
                std::copy(room.check().lo, room.check().lo + 3, lo);
                std::copy(room.check().hi, room.check().hi + 3, hi);
            }
            for (const AcousticSourceRow &r : m_p->acoustic().sources) {
                if (!r.enabled) continue;
                const double v[3] = { r.x_m, r.y_m, r.z_m };
                bool out = shaped && !room.contains(v[0], v[1], v[2]);
                for (int a = 0; a < 3; ++a)
                    out = out || v[a] < lo[a] || v[a] > hi[a];
                outside += out ? 1 : 0;
            }
            if (outside > 0) {
                const auto n = [](double v) {
                    return QString::number(v, 'g', 6);
                };
                msg += QStringLiteral("\n\n") +
                       I18n::tr(shaped ? "asrc_sync_outside_mesh"
                                       : "asrc_sync_outside")
                           .arg(QString::number(outside))
                           .arg(n(lo[0]), n(hi[0]), n(lo[1]), n(hi[1]),
                                n(lo[2]), n(hi[2]));
            }
        }
        if (QMessageBox::question(this, I18n::tr("asrc_sync_title"), msg,
                QMessageBox::Ok | QMessageBox::Cancel,
                QMessageBox::Cancel) != QMessageBox::Ok)
            return;   // キャンセル — feed は変更しない
        SyncReport rep;
        syncFeedsFromSources(*m_p, &rep);
        m_p->touch();
        refreshSourceTable();   // 「ソルバ波源 #n」マーカーを即時更新
        // 指向性を渡せなかった行は黙らずに伝える (ADR-0014)
        QStringList notes;
        if (rep.unrepresentable > 0)
            notes << I18n::tr("asrc_sync_unrep").arg(rep.unrepresentable);
        if (rep.noAim > 0)
            notes << I18n::tr("asrc_sync_noaim").arg(rep.noAim);
        if (!notes.isEmpty())
            QMessageBox::information(this, I18n::tr("asrc_sync_title"),
                I18n::tr("asrc_sync_dir_report").arg(notes.join('\n')));
    });

    auto *sc = new SectionBox(I18n::tr("asrc_common_section"), page);
    auto *splRow = new QHBoxLayout();
    m_baseSpl = new QLineEdit(sc);
    m_baseSpl->setMaximumWidth(80);
    m_baseSplUnit = new QLabel(sc);
    splRow->addWidget(m_baseSpl);
    splRow->addWidget(m_baseSplUnit);
    splRow->addStretch(1);
    sc->form()->addRow(I18n::tr("asrc_base_spl"), splRow);
    m_clipPrevent = new QCheckBox(I18n::tr("asrc_clip_prevent"), sc);
    m_clipPrevent->setChecked(true);
    sc->form()->addRow(I18n::tr("asrc_normalize"), m_clipPrevent);
    m_distComp = new QCheckBox(I18n::tr("asrc_dist_comp"), sc);
    m_distComp->setChecked(true);
    sc->form()->addRow(I18n::tr("asrc_delay"), m_distComp);
    m_coherence = new QCheckBox(I18n::tr("asrc_coherence"), sc);
    sc->form()->addRow(I18n::tr("asrc_phase"), m_coherence);
    // 3 つのチェックは下の「同時駆動の見積り」で実際に効く。ソルバ入力へは
    // 渡らない (.ofd に対応キーが無い) ので、そこだけ未反映として書く
    sc->vbox()->addWidget(tabhelp::unwiredNote(sc, I18n::tr("asrc_uw_norm"),
                                               I18n::tr("asrc_uw_norm_ok")));
    v->addWidget(sc);

    // ── 同時駆動の見積り (受音点での距離・遅延・レベル) ────────────────────
    auto *sd2 = new SectionBox(I18n::tr("asrc_drive_section"), page);
    auto *dhint = new QLabel(I18n::tr("asrc_drive_hint"), sd2);
    dhint->setWordWrap(true);
    sd2->vbox()->addWidget(dhint);
    m_driveTable = new QTableWidget(0, 6, sd2);
    m_driveTable->setObjectName(QStringLiteral("asrcDrive"));
    m_driveTable->setHorizontalHeaderLabels({ I18n::tr("asrc_dr_src"),
                                              I18n::tr("asrc_dr_dist"),
                                              I18n::tr("asrc_dr_arrive"),
                                              I18n::tr("asrc_dr_delay"),
                                              I18n::tr("asrc_dr_dir"),
                                              I18n::tr("asrc_dr_level") });
    m_driveTable->verticalHeader()->setVisible(false);
    m_driveTable->verticalHeader()->setDefaultSectionSize(24);
    m_driveTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_driveTable->horizontalHeader()->setSectionResizeMode(0,
                                                           QHeaderView::Stretch);
    m_driveTable->setMinimumHeight(150);
    sd2->vbox()->addWidget(m_driveTable);
    m_driveSummary = new QLabel(sd2);
    m_driveSummary->setObjectName(QStringLiteral("asrcDriveSummary"));
    m_driveSummary->setWordWrap(true);
    sd2->vbox()->addWidget(m_driveSummary);
    v->addWidget(sd2);
    v->addStretch(1);

    connect(m_baseSpl, &QLineEdit::editingFinished, this,
            [this] { apply(); });
    for (QCheckBox *c : { m_clipPrevent, m_distComp, m_coherence })
        connect(c, &QCheckBox::toggled, this, [this](bool) { updateDrive(); });
    // 音源リストや受音点が変われば作り直す
    connect(m_p, &Project::changed, this, [this] {
        updateDrive();
        // 指向性の計算は帯域の数だけ重いので、関係する設定が変わったときだけ
        if (!(m_dirShown == m_p->acoustic().sourceDirectivity && m_dirModels == m_p->acoustic().pa.models)) refreshDirectivity();
        if (!(m_arrShown == m_p->acoustic().lineArray)) refreshArray();
        refreshSharedInputs();
        refreshConvBindings();
    });
    updateDrive();
    return page;
}

// 表示中のドメインに対応する音源リスト (室内 / 水中で別リスト)
QVector<AcousticSourceRow> &AcousticSourceTab::sourceList()
{
    return isUnderwater() ? m_p->underwater().sources
                          : m_p->acoustic().sources;
}

// 1 セルの編集をモデルへ書き戻す。数値として読めない入力はモデルを変えず、
// セル表示をモデル値へ戻す (UI と保存内容を乖離させない — gui.md)。
void AcousticSourceTab::applySourceCell(int row, int col)
{
    QVector<AcousticSourceRow> &list = sourceList();
    if (row < 0 || row >= list.size()) return;   // 最終行 = 追加行
    AcousticSourceRow &r = list[row];
    QTableWidgetItem *it = m_srcTable->item(row, col);
    if (!it) return;
    bool restore = false;
    switch (col) {
    case 0: r.enabled = (it->checkState() == Qt::Checked); break;
    case 2: r.name = it->text(); break;
    case 4: {
        double x = 0, y = 0, z = 0;
        if (parsePosText(it->text(), &x, &y, &z)) {
            r.x_m = x; r.y_m = y; r.z_m = z;
        } else {
            restore = true;
        }
        break;
    }
    case 5: r.aim = it->text(); break;
    case 6: {
        // 表示はファイル名だけなので、表示と同じ文字列のまま確定した
        // (実際には編集していない) ときはフルパスを保持する。
        const QString t = it->text();
        const bool unchangedDisplay =
            looksLikeAudioPath(r.signal) && t == QFileInfo(r.signal).fileName();
        if (!unchangedDisplay) r.signal = tabhelp::storedDefault(t);
        // 実在チェックとツールチップを新しい値に合わせる (グレー表示のまま
        // 別のファイルに書き換えられた、等の食い違いを残さない)。
        m_updating = true;   // 再入 (cellChanged) を止める
        decorateSignalCell(it, r.signal, palette().mid(), palette().text());
        m_updating = false;
        break;
    }
    case 7: {
        bool ok = false;
        const double v = it->text().toDouble(&ok);
        if (ok) r.level_dB = v; else restore = true;
        break;
    }
    case 9: {
        bool ok = false;
        const double v = it->text().toDouble(&ok);
        if (ok && v >= 0.0 && v <= AcousticSourceRow::kMaxStart_s) r.start_s = v; else restore = true;
        break;
    }
    default: return;   // 3 = 種別 (QComboBox セルウィジェット)
    }
    if (restore) {
        m_updating = true;
        it->setText(col == 4 ? posText(r)
                             : QString::number(col == 9 ? r.start_s : r.level_dB, 'g', 6));
        m_updating = false;
        return;   // モデルは変わっていない
    }
    m_p->touch();
}

// 音源リスト (モデル) → 表。最終行は mock の「＋ 音源を追加…」行。
// 有効な音源の数を出し、数に応じた注意を添える。
// 室内音響の応答は音源ごとに独立に求めて重ね合わせるので、計算量は
// 音源数に **比例** する (指数的に増えるわけではない)。ただし可聴化は
// 音源ごとに IR 畳み込みが要るので、そこが実際の重さになる。
void AcousticSourceTab::refreshSourceCount()
{
    if (!m_srcCountNote) return;
    int enabled = 0;
    for (const AcousticSourceRow &r : m_p->acoustic().sources)
        if (r.enabled) ++enabled;

    QString text = I18n::tr("asrc_count_fmt")
                       .arg(enabled).arg(m_p->acoustic().sources.size());
    const char *kind = "";
    if (enabled == 0) {
        text += QLatin1Char(' ') + I18n::tr("asrc_count_none");
        kind = "background:#FFF4CE; color:#9D5D00;";
    } else if (enabled > 16) {
        text += QLatin1Char(' ') + I18n::tr("asrc_count_many").arg(enabled);
        kind = "background:#FFF4CE; color:#9D5D00;";
    } else {
        text += QLatin1Char(' ') + I18n::tr("asrc_count_ok");
    }
    m_srcCountNote->setText(text);
    m_srcCountNote->setStyleSheet(
        QStringLiteral("font-size:11px; border-radius:3px; padding:2px 6px; %1")
            .arg(QLatin1String(kind)));
}

void AcousticSourceTab::refreshSourceTable()
{
    // 表を作り直したら件数の注記も必ず更新する (呼び忘れを作らない)
    struct CountSync { AcousticSourceTab *t; ~CountSync() {
        t->refreshSourceCount(); } } sync{ this };
    const bool prevUpdating = m_updating;   // refresh() から入れ子で呼ばれる
    m_updating = true;
    const QVector<AcousticSourceRow> &list = sourceList();
    const int n = list.size();
    m_srcTable->clearSpans();
    m_srcTable->setRowCount(n + 1);
    for (int i = 0; i < n; ++i) {
        const AcousticSourceRow &r = list[i];
        auto *ck = new QTableWidgetItem;
        ck->setCheckState(r.enabled ? Qt::Checked : Qt::Unchecked);
        ck->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
        m_srcTable->setItem(i, 0, ck);
        auto *num = new QTableWidgetItem(QString::number(i + 1));
        num->setFlags(num->flags() & ~Qt::ItemIsEditable);
        m_srcTable->setItem(i, 1, num);
        m_srcTable->setItem(i, 2, new QTableWidgetItem(r.name));
        // 種別はコンボ (Omni / Cardioid / Bipolar / Directional)
        auto *kind = new QComboBox(m_srcTable);
        kind->addItem(I18n::tr("asrc_kind_omni"));
        kind->addItem(I18n::tr("asrc_kind_card"));
        kind->addItem(I18n::tr("asrc_kind_bipolar"));
        kind->addItem(I18n::tr("asrc_kind_directional"));
        kind->setCurrentIndex(qBound(0, r.kind, 3));
        connect(kind, &QComboBox::currentIndexChanged, this,
                [this, i](int idx) {
                    if (m_updating) return;
                    QVector<AcousticSourceRow> &l = sourceList();
                    if (i < 0 || i >= l.size()) return;
                    l[i].kind = idx;
                    m_p->touch();
                });
        m_srcTable->setCellWidget(i, 3, kind);
        m_srcTable->setItem(i, 4, new QTableWidgetItem(posText(r)));
        m_srcTable->setItem(i, 5, new QTableWidgetItem(r.aim));
        // 信号: ファイルならファイル名のみ表示 + ツールチップにフルパス
        // (実在しないパスはグレー + 「見つかりません」)
        auto *sig = new QTableWidgetItem;
        decorateSignalCell(sig, r.signal, palette().mid(), palette().text());
        m_srcTable->setItem(i, 6, sig);
        auto *lv = new QTableWidgetItem(QString::number(r.level_dB, 'g', 6));
        lv->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_srcTable->setItem(i, 7, lv);
        // ソルバ波源マーカー: この行の位置と一致する feed があれば
        // 「ソルバ波源 #n」— 反映結果 (どの行がソルバに効くか) を可視化する
        const int fi = matchingFeedIndex(*m_p, r);
        auto *sv = new QTableWidgetItem(
            fi > 0 ? I18n::tr("asrc_solver_feed").arg(fi) : kDash);
        sv->setFlags(Qt::ItemIsEnabled);   // 読取専用 (表示のみ)
        if (fi > 0) sv->setForeground(QBrush(kAcc));
        m_srcTable->setItem(i, 8, sv);
        auto *start = new QTableWidgetItem(QString::number(r.start_s, 'g', 6));
        start->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        start->setToolTip(I18n::tr("asrc_col_start_tip").arg(AcousticSourceRow::kMaxStart_s));
        m_srcTable->setItem(i, 9, start);
    }
    // 追加行 (＋ 音源を追加…) — クリックで 1 行増える
    m_srcTable->setCellWidget(n, 3, nullptr);
    auto *blank = new QTableWidgetItem;
    blank->setFlags(Qt::ItemIsEnabled);
    m_srcTable->setItem(n, 0, blank);
    auto *add = new QTableWidgetItem(I18n::tr("asrc_add_row"));
    QFont f = add->font();
    f.setItalic(true);
    add->setFont(f);
    add->setForeground(palette().mid());
    add->setFlags(Qt::ItemIsEnabled);
    m_srcTable->setItem(n, 1, add);
    m_srcTable->setSpan(n, 1, 1, 9);
    m_updating = prevUpdating;
}

void AcousticSourceTab::addSourceRow(const AcousticSourceRow &row)
{
    sourceList().push_back(row);
    refreshSourceTable();
    m_p->touch();
}

// ── page: signal ────────────────────────────────────────────────────────────
QWidget *AcousticSourceTab::buildSignalPage()
{
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setSpacing(8);

    auto *sw = new SectionBox(I18n::tr("asrc_wav_section"), page);
    auto *fileRow = new QHBoxLayout();
    // 実在しないファイル名を初期値に置かない (「選択済み」に見えてしまう) —
    // 例はプレースホルダで示す
    m_wavFile = new QLineEdit(sw);
    m_wavFile->setPlaceholderText("anechoic_speech_48k.wav");
    auto *browse = new QPushButton(I18n::tr("asrc_browse"), sw);
    auto *listen = new QPushButton(I18n::tr("asrc_listen"), sw);
    fileRow->addWidget(m_wavFile, 1);
    fileRow->addWidget(browse);
    fileRow->addWidget(listen);
    sw->form()->addRow(I18n::tr("asrc_file"), fileRow);

    sw->form()->addRow(I18n::tr("asrc_formats"), new QLabel(I18n::tr("asrc_formats_v"), sw));
    // ファイル未解析の間は値を出さない
    // (プレビューで実読込に成功したら実測値へ置き換える)
    m_srateValue = new QLabel(I18n::tr("asrc_srate_none"), sw);
    m_srateValue->setObjectName(QStringLiteral("asrc_wav_format"));
    sw->form()->addRow(I18n::tr("asrc_srate"), m_srateValue);

    // ── 前処理 (トリム / ゲイン / HPF) — モデル (.ofdx acoustic.source_wav) の
    //    View。波形プレビューと可聴化へ渡すドライ音源の両方に効く。
    const AcousticOpts &a0 = m_p->acoustic();
    auto *trimRow = new QHBoxLayout();
    m_wavTrim0 = new QLineEdit(QString::number(a0.wavTrimStart_s, 'g', 6), sw);
    m_wavTrim0->setMaximumWidth(60);
    m_wavTrim1 = new QLineEdit(QString::number(a0.wavTrimEnd_s, 'g', 6), sw);
    m_wavTrim1->setMaximumWidth(60);
    trimRow->addWidget(m_wavTrim0);
    trimRow->addWidget(new QLabel(QString::fromUtf8("〜"), sw));
    trimRow->addWidget(m_wavTrim1);
    trimRow->addWidget(new QLabel("s", sw));
    trimRow->addStretch(1);
    sw->form()->addRow(I18n::tr("asrc_trim"), trimRow);

    auto *gainRow = new QHBoxLayout();
    m_wavGain = new QLineEdit(QString::number(a0.wavGain_dB, 'g', 6), sw);
    m_wavGain->setMaximumWidth(60);
    gainRow->addWidget(m_wavGain);
    gainRow->addWidget(new QLabel("dB", sw));
    gainRow->addStretch(1);
    sw->form()->addRow(I18n::tr("asrc_gain"), gainRow);

    auto *hpfRow = new QHBoxLayout();
    m_wavHpf = new QCheckBox(I18n::tr("asrc_hpf_chk"), sw);
    m_wavHpf->setChecked(a0.wavHighPass);
    m_wavHpfHz = new QLineEdit(QString::number(a0.wavHighPassHz, 'g', 6), sw);
    m_wavHpfHz->setMaximumWidth(60);
    hpfRow->addWidget(m_wavHpf);
    hpfRow->addWidget(m_wavHpfHz);
    hpfRow->addWidget(new QLabel("Hz", sw));
    hpfRow->addStretch(1);
    sw->form()->addRow(I18n::tr("asrc_hpf"), hpfRow);
    auto *prepNote = new QLabel(I18n::tr("asrc_prep_note") + QLatin1Char('\n') + I18n::tr("asrc_ch_note"), sw);
    prepNote->setWordWrap(true);
    prepNote->setStyleSheet("font-size:11px; color:palette(mid);");
    sw->vbox()->addWidget(prepNote);
    for (QLineEdit *e : { m_wavTrim0, m_wavTrim1, m_wavGain, m_wavHpfHz })
        connect(e, &QLineEdit::editingFinished, this,
                &AcousticSourceTab::applyWavPrep);
    connect(m_wavHpf, &QCheckBox::toggled, this,
            &AcousticSourceTab::applyWavPrep);
    v->addWidget(sw);

    auto *sl = new SectionBox(I18n::tr("asrc_lib_section"), page);
    auto *libHint = new QLabel(I18n::tr("asrc_lib_hint"), sl);
    libHint->setWordWrap(true);
    sl->vbox()->addWidget(libHint);
    m_libTable = new QTableWidget(8, 4, sl);
    setupTable(m_libTable, { I18n::tr("asrc_col_bundled"),
                             I18n::tr("asrc_col_material"),
                             I18n::tr("asrc_col_len"),
                             I18n::tr("asrc_col_use") }, 200);
    // レイアウトへの追加漏れがあると、表が親の左上に素置きされて
    // 上のヒントラベルに重なる (実際に表示崩れを起こしていた)
    sl->vbox()->addWidget(m_libTable);
    // 音源データは同梱していない — 入手先と登録方法を案内する (絶対規則 5)
    auto *libNote = new QLabel(I18n::tr("asrc_lib_note"), sl);
    libNote->setWordWrap(true);
    libNote->setStyleSheet("font-size:11px; color:palette(mid);");
    sl->vbox()->addWidget(libNote);
    auto *libRegRow = new QHBoxLayout();
    auto *libReg = new QPushButton(I18n::tr("asrc_lib_register"), sl);
    libRegRow->addWidget(libReg);
    libRegRow->addStretch(1);
    sl->vbox()->addLayout(libRegRow);
    v->addWidget(sl);

    auto *sp = new SectionBox(I18n::tr("asrc_preview_section"), page);
    m_wavePlot = new MiniPlot(sp);
    m_wavePlot->setLabels("t [s]", "amplitude");
    m_wavePlot->setMinimumHeight(110);
    // ファイル未選択時のプレースホルダ波形。
    // モックは 440 Hz 搬送波だったが、5 s を 200 点 (= 40 Hz) で描くと
    // sin(2π·440·t) は全サンプルが節に当たって恒等的に 0 になり (実測 1e-13)、
    // 数値誤差だけの意味のない線が出ていた。描画点数で表現できる搬送波
    // (12 Hz) と点数 (1000) にして、波形として読める見本にする。
    MiniSeries wave;
    wave.color = kAcc;
    const int kPts = 1000;
    for (int i = 0; i < kPts; ++i) {
        const double t = i / double(kPts) * 5.0;
        const double env = std::exp(-std::pow((t - 1.5) / 0.6, 2.0));
        const double y = env * std::sin(2 * M_PI * 12 * t)
                       * (0.5 + 0.4 * std::sin(2 * M_PI * 1.5 * t));
        wave.pts.push_back({ t, y });
    }
    m_wavePlot->setSeries({ wave });
    sp->vbox()->addWidget(m_wavePlot);
    // 未読込のうちは数値を出さない (実測値と誤認させない — 絶対規則 5)
    m_wavStats = new QLabel(I18n::tr("asrc_preview_none"), sp);
    sp->vbox()->addWidget(m_wavStats);
    // ファイル未選択の状態表示 (実読込に成功したら隠す)
    m_previewNote = new QLabel(I18n::tr("asrc_preview_placeholder"), sp);
    m_previewNote->setWordWrap(true);
    m_previewNote->setStyleSheet("font-size:11px; color:palette(mid);");
    sp->vbox()->addWidget(m_previewNote);
    v->addWidget(sp);
    v->addStretch(1);

    connect(browse, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(
            this, I18n::tr("asrc_wav_section"), QString(),
            I18n::tr("asrc_sig_filter"));
        if (path.isEmpty()) return;
        m_wavFile->setText(path);
        loadWavPreview(path);
    });
    // 手入力パスも、確定時に実在すればプレビューへ反映する
    connect(m_wavFile, &QLineEdit::editingFinished, this, [this] {
        const QString path = m_wavFile->text();
        if (path != m_previewPath && QFileInfo::exists(path))
            loadWavPreview(path);
    });
    // 試聴: 外部 CLI プレイヤ (ffplay/aplay/afplay) に委ねる
    connect(listen, &QPushButton::clicked, this, [this] {
        playWavExternal(this, m_wavFile->text());
    });
    // ライブラリ: 同梱音源が無いので、入手した実ファイルを入力信号として
    // 登録する導線を用意する (選択と同時に実読込プレビューも更新)
    connect(libReg, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(
            this, I18n::tr("asrc_lib_register"), QString(),
            I18n::tr("asrc_sig_filter"));
        if (path.isEmpty()) return;
        m_wavFile->setText(path);
        loadWavPreview(path);
    });
    return page;
}

// 選択 WAV を実読込し、包絡線 (min/max) と RMS/Peak/Crest を実計算して表示。
// 読込と解析は QThread で非同期 (gui.md: 秒単位処理を GUI スレッドで同期
// 実行しない)。失敗時は見本表示のまま、エラーだけ統計行へ出す。
// 前処理の設定 (モデル → AudioEditEngine の入力)
audioedit::SourcePrep AcousticSourceTab::wavPrep() const
{
    return tabhelp::sourcePrep(m_p->acoustic());
}

// 前処理の widgets → model。プレビュー済みなら同じファイルを再解析して
// 波形と指標を新しい設定で出し直す (設定と表示が乖離しないように)。
void AcousticSourceTab::applyWavPrep()
{
    if (m_updating || !m_wavTrim0) return;
    AcousticOpts a = m_p->acoustic();
    auto num = [](QLineEdit *e, double fallback) {
        bool ok = false;
        const double v = e->text().trimmed().toDouble(&ok);
        return ok ? v : fallback;
    };
    const AcousticOpts d;
    a.wavTrimStart_s = qMax(0.0, num(m_wavTrim0, d.wavTrimStart_s));
    a.wavTrimEnd_s   = qMax(0.0, num(m_wavTrim1, d.wavTrimEnd_s));
    a.wavGain_dB     = num(m_wavGain, d.wavGain_dB);
    a.wavHighPass    = m_wavHpf->isChecked();
    a.wavHighPassHz  = qMax(0.0, num(m_wavHpfHz, d.wavHighPassHz));
    if (a.wavTrimStart_s == m_p->acoustic().wavTrimStart_s
        && a.wavTrimEnd_s == m_p->acoustic().wavTrimEnd_s
        && a.wavGain_dB == m_p->acoustic().wavGain_dB
        && a.wavHighPass == m_p->acoustic().wavHighPass
        && a.wavHighPassHz == m_p->acoustic().wavHighPassHz)
        return;                                   // 変化なし (再解析しない)
    m_p->acoustic() = a;
    m_p->touch();

    if (!m_previewPath.isEmpty()) {
        const QString path = m_previewPath;
        m_previewPath.clear();                    // 再読込ガードを外す
        loadWavPreview(path);
    }
}

void AcousticSourceTab::loadWavPreview(const QString &path)
{
    if (m_previewBusy || path.trimmed().isEmpty()) return;
    m_previewBusy = true;

    struct PreviewData {
        bool ok = false;
        QString err;
        double fs = 0.0;
        std::vector<double> mono;          // 平均モノ (包絡線用)
        audioedit::LevelMetrics lv;
        bool prepped = false;              // 前処理を適用したか (注記用)
        bool prepEmpty = false;            // 前処理で空になった (トリム範囲が外)
    };
    auto d = std::make_shared<PreviewData>();
    // プレビューは前処理 (トリム/HPF/ゲイン) を適用した後の信号を出す —
    // 設定を変えたら波形と RMS/Peak/Crest がその場で追従する。
    const audioedit::SourcePrep prep = wavPrep();
    QThread *th = createWorker([path, d, prep] {
        const acoustics::AcousticResult<acoustics::AudioBuffer> res =
            QtAcousticAdapter::readWav(path);
        if (!res.success()) {
            d->err = QString::fromStdString(res.message());
            return;
        }
        d->fs = res.value().sampleRateHz;
        // 平均モノにしてから前処理する (指標と包絡線を同じ信号で測る)
        acoustics::AudioBuffer mb;
        mb.sampleRateHz = d->fs;
        mb.channels.push_back(QtAcousticAdapter::selectChannel(res.value(), 2));
        mb = audioedit::prepareSource(mb, prep);
        if (mb.channels.empty() || mb.channels[0].empty()) {
            d->err = QString();
            d->prepEmpty = true;
            return;
        }
        d->mono = mb.channels[0];
        d->lv = audioedit::analyzeLevels(mb, 0, 0);   // a >= z → 全範囲
        d->prepped = !prep.isIdentity();
        d->ok = true;
    });
    connect(th, &QThread::finished, this, [this, th, d, path] {
        th->deleteLater();
        m_previewBusy = false;
        if (!d->ok) {
            m_wavStats->setText(d->prepEmpty
                ? I18n::tr("asrc_prep_empty")
                : I18n::tr("asrc_preview_fail").arg(d->err));
            return;   // 見本波形と注記はそのまま
        }
        QVector<QPointF> top, bottom;
        tabhelp::envelopeSeries(d->mono, d->fs, 1200,
                                tabhelp::TimeUnit::Seconds, top, bottom);
        MiniSeries hi;  hi.pts = top;     hi.color = kAcc;
        MiniSeries lo;  lo.pts = bottom;  lo.color = kAcc;
        m_wavePlot->setSeries({ hi, lo });
        m_wavStats->setText(
            I18n::tr("asrc_preview_stats")
                .arg(QString::number(d->lv.rmsDbfs, 'f', 1),
                     QString::number(d->lv.peakDbfs, 'f', 1),
                     QString::number(d->lv.crestDb, 'f', 1))
            + QStringLiteral(" · %1 s")
                  .arg(QString::number(d->lv.durationSec, 'f', 2))
            + (d->prepped ? QStringLiteral(" · ") + I18n::tr("asrc_prep_applied")
                          : QString()));
        m_srateValue->setText(QStringLiteral("%1 Hz").arg(qRound(d->fs)));
        m_previewNote->setVisible(false);   // 実データ表示 — 見本注記を外す
        m_previewPath = path;
    });
    th->start();
}

// ── page: directivity ───────────────────────────────────────────────────────
QWidget *AcousticSourceTab::buildDirectivityPage()
{
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setSpacing(8);

    auto *s = new SectionBox(I18n::tr("asrc_dir_section"), page);
    auto *hint = new QLabel(I18n::tr("asrc_dir_hint"), s);
    hint->setWordWrap(true);
    s->vbox()->addWidget(hint);
    v->addWidget(s);

    // ── 形 ──
    auto *sm = new SectionBox(I18n::tr("asrc_model_section"), page);
    m_dirKind = new QComboBox(sm);
    m_dirKind->setObjectName(QStringLiteral("asrcDirKind"));
    for (const char *k : { "asrc_dk0", "asrc_dk1", "asrc_dk2", "asrc_dk3", "asrc_dk4" }) m_dirKind->addItem(I18n::tr(k));
    sm->form()->addRow(I18n::tr("asrc_dk"), m_dirKind);
    m_dirForm = new QFormLayout();                 // 選んだ形の寸法だけを見せる
    m_dirForm->setContentsMargins(0, 0, 0, 0);
    const auto spin = [sm](const char *name, double lo, double hi, int decimals, const QString &unit) {
        auto *b = new QDoubleSpinBox(sm);
        b->setObjectName(QLatin1String(name));
        b->setRange(lo, hi);
        b->setDecimals(decimals);
        b->setSuffix(QLatin1Char(' ') + unit);
        b->setKeyboardTracking(false);
        return b;
    };
    m_dirModel = new QComboBox(sm);
    m_dirModel->setObjectName(QStringLiteral("asrcDirPattern"));
    for (const char *k : { "asrc_m_omni", "asrc_m_card", "asrc_m_super", "asrc_m_hyper", "asrc_m_fig8" }) m_dirModel->addItem(I18n::tr(k));
    m_dirDiameter = spin("asrcDirDiameter", 1.0, 10000.0, 0, QStringLiteral("mm"));
    m_dirH = spin("asrcDirH", 1.0, 360.0, 0, QStringLiteral("°"));
    m_dirV = spin("asrcDirV", 1.0, 360.0, 0, QStringLiteral("°"));
    m_dirHeight = spin("asrcDirHeight", 1.0, 10000.0, 0, QStringLiteral("mm"));
    m_dirData = new QComboBox(sm);
    m_dirData->setObjectName(QStringLiteral("asrcDirData"));
    m_dirLoad = new QPushButton(I18n::tr("asrc_dp_load"), sm);
    auto *data = new QWidget(sm);
    auto *dataRow = new QHBoxLayout(data);
    dataRow->setContentsMargins(0, 0, 0, 0);
    dataRow->addWidget(m_dirData, 1);
    dataRow->addWidget(m_dirLoad);
    m_dirInfo = new QLabel(sm);
    m_dirInfo->setObjectName(QStringLiteral("asrcDirInfo"));
    m_dirInfo->setWordWrap(true);
    m_dirInfo->setStyleSheet("font-size:11px; color:palette(mid);");
    // 行ごとに、どの形で使うか (形の番号のビット)
    const auto row = [&](const char *label, QWidget *w, int kinds) {
        auto *l = new QLabel(label ? I18n::tr(label) : QString(), sm);
        m_dirForm->addRow(l, w);
        m_dirRows.push_back({ l, w, kinds });
    };
    row("asrc_dp_pattern", m_dirModel, 1);
    row("asrc_dp_dia", m_dirDiameter, 2);
    row("asrc_dp_height", m_dirHeight, 8);
    row("asrc_dp_h", m_dirH, 4 | 8);
    row("asrc_dp_v", m_dirV, 4);
    row("asrc_dp_data", data, 16);
    row(nullptr, m_dirInfo, 16);
    sm->vbox()->addLayout(m_dirForm);
    m_dirNote = new QLabel(sm);
    m_dirNote->setWordWrap(true);
    sm->vbox()->addWidget(m_dirNote);
    v->addWidget(sm);

    // ── 図 ──
    auto *sp = new SectionBox(I18n::tr("asrc_polar_section"), page);
    m_dirBand = new QComboBox(sp);
    m_dirBand->setObjectName(QStringLiteral("asrcDirBand"));
    for (int i = 0; i < kDirBands; ++i) m_dirBand->addItem(dirBandName(i));
    sp->form()->addRow(I18n::tr("asrc_dp_band"), m_dirBand);
    auto *polarRow = new QHBoxLayout();
    m_polar = new PolarPatternView(sp);
    polarRow->addWidget(m_polar);
    m_polarInfo = new QLabel(sp);
    m_polarInfo->setObjectName(QStringLiteral("asrcDirSummary"));
    m_polarInfo->setTextFormat(Qt::RichText);
    m_polarInfo->setWordWrap(true);
    m_polarInfo->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    polarRow->addSpacing(12);
    polarRow->addWidget(m_polarInfo, 1);
    sp->vbox()->addLayout(polarRow);
    auto *polarHint = new QLabel(I18n::tr("asrc_polar_hint"), sp);
    polarHint->setWordWrap(true);
    polarHint->setStyleSheet("font-size:11px; color:palette(mid);");
    sp->vbox()->addWidget(polarHint);
    v->addWidget(sp);

    // ── 帯域ごとの表 ──
    auto *sb = new SectionBox(I18n::tr("asrc_band_section"), page);
    m_bandTable = new QTableWidget(kDirBands, 5, sb);
    m_bandTable->setObjectName(QStringLiteral("asrcDirBands"));
    setupTable(m_bandTable, { I18n::tr("asrc_col_band"), I18n::tr("asrc_col_h6"), I18n::tr("asrc_col_v6"), I18n::tr("asrc_col_q"),
                              QStringLiteral("DI [dB]") }, 30 + 22 * kDirBands);
    m_bandTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    sb->vbox()->addWidget(m_bandTable);
    auto *csvRow = new QHBoxLayout();
    auto *csv = new QPushButton(I18n::tr("asrc_dp_csv"), sb);
    m_dirSaved = new QLabel(sb);
    m_dirSaved->setWordWrap(true);
    csvRow->addWidget(csv);
    csvRow->addWidget(m_dirSaved, 1);
    sb->vbox()->addLayout(csvRow);
    v->addWidget(sb);

    // ── 正面の周波数特性 ──
    auto *sr = new SectionBox(I18n::tr("asrc_fr_section"), page);
    m_freqResp = new MiniPlot(sr);
    m_freqResp->setXTickPow10(true);
    m_freqResp->setMinimumHeight(140);
    sr->vbox()->addWidget(m_freqResp);
    m_frNote = new QLabel(sr);
    m_frNote->setWordWrap(true);
    m_frNote->setStyleSheet("font-size:11px; color:palette(mid);");
    sr->vbox()->addWidget(m_frNote);
    v->addWidget(sr);
    v->addStretch(1);

    for (QComboBox *c : { m_dirKind, m_dirModel, m_dirData, m_dirBand })
        connect(c, &QComboBox::currentIndexChanged, this, &AcousticSourceTab::storeDirectivity);
    for (QDoubleSpinBox *b : { m_dirDiameter, m_dirH, m_dirV, m_dirHeight })
        connect(b, &QDoubleSpinBox::valueChanged, this, &AcousticSourceTab::storeDirectivity);
    connect(m_dirLoad, &QPushButton::clicked, this, [this] {
        const QStringList f = QFileDialog::getOpenFileNames(this, I18n::tr("asrc_dk4"), QString(), I18n::tr("asrc_dp_filter"));
        if (!f.isEmpty()) loadDirectivity(f);
    });
    connect(csv, &QPushButton::clicked, this, [this] {
        const QString f = QFileDialog::getSaveFileName(this, I18n::tr("asrc_dp_csv"), QStringLiteral("directivity.csv"),
                                                       QStringLiteral("CSV (*.csv)"));
        if (f.isEmpty()) return;
        QString err;
        m_dirSaved->setText(saveDirectivity(f, &err) ? I18n::tr("asrc_dp_csv_ok").arg(QDir::toNativeSeparators(f))
                                                     : I18n::tr("asrc_dp_csv_ng").arg(err));
    });
    refreshDirectivity();
    return page;
}

// widgets → model
void AcousticSourceTab::storeDirectivity()
{
    if (m_updating) return;
    AcousticOpts::SourceDirectivity &d = m_p->acoustic().sourceDirectivity;
    const AcousticOpts::SourceDirectivity was = d;
    d.kind = m_dirKind->currentIndex();
    d.pattern = m_dirModel->currentIndex();
    // 表示の桁で丸めた値で、変えていない寸法を書き換えない
    const auto take = [](double *value, const QDoubleSpinBox *b, double scale) {
        if (std::fabs(b->value() - *value * scale) > 0.5) *value = b->value() / scale;
    };
    take(&d.diameter_m, m_dirDiameter, 1000.0);
    take(&d.height_m, m_dirHeight, 1000.0);
    take(&d.coverageH, m_dirH, 1.0);
    take(&d.coverageV, m_dirV, 1.0);
    d.band = m_dirBand->currentIndex();
    const QStringList names = m_p->acoustic().pa.models.keys();
    if (d.kind == AcousticOpts::SourceDirectivity::Measured && m_dirData->currentIndex() >= 0 && m_dirData->currentIndex() < names.size())
        d.model = names[m_dirData->currentIndex()];
    if (d == was) return;
    m_p->touch();                                  // changed → refreshDirectivity と見積りの更新
}

// model → widgets
void AcousticSourceTab::refreshDirectivity()
{
    if (!m_dirKind) return;
    const AcousticOpts &a = m_p->acoustic();
    const AcousticOpts::SourceDirectivity &d = a.sourceDirectivity;
    m_dirShown = d;
    m_dirModels = a.pa.models;
    const bool outer = m_updating;
    m_updating = true;
    m_dirKind->setCurrentIndex(d.kind);
    m_dirModel->setCurrentIndex(d.pattern);
    m_dirDiameter->setValue(d.diameter_m * 1000.0);
    m_dirHeight->setValue(d.height_m * 1000.0);
    m_dirH->setValue(d.coverageH);
    m_dirV->setValue(d.coverageV);
    m_dirBand->setCurrentIndex(d.band);
    QStringList names = a.pa.models.keys();
    const int at = int(names.indexOf(d.model));
    if (at < 0) names << (d.model.isEmpty() ? I18n::tr("asrc_dp_nodata") : d.model);    // 選んだ測定値が無い
    m_dirData->clear();
    m_dirData->addItems(names);
    m_dirData->setCurrentIndex(at >= 0 ? at : int(names.size()) - 1);
    m_updating = outer;
    for (const DirRow &r : m_dirRows) {
        const bool on = r.kinds >> d.kind & 1;
        r.label->setVisible(on);
        r.field->setVisible(on);
    }
    updateDirectivity();
}

bool AcousticSourceTab::loadDirectivity(const QStringList &paths)
{
    QString name, err;
    acoustics::SpeakerPolar polar;
    if (!readSpeakerPolar(paths, &name, &polar, &err)) {
        m_dirInfo->setText(err);
        return false;
    }
    m_p->acoustic().pa.models.insert(name, polar);
    m_p->acoustic().sourceDirectivity.kind = AcousticOpts::SourceDirectivity::Measured;
    m_p->acoustic().sourceDirectivity.model = name;
    m_p->touch();
    return true;
}

bool AcousticSourceTab::saveDirectivity(const QString &path, QString *err) const
{
    std::vector<double> hz;
    std::vector<acoustics::SpeakerBand> bands;
    for (int i = 0; i < kDirBands; ++i) {
        hz.push_back(dirBandHz(i));
        bands.push_back(pa::sourceBand(m_p->acoustic(), hz.back()));
    }
    const QByteArray text = QByteArray::fromStdString(acoustics::polarTableText(hz, bands));
    QSaveFile f(path);
    if (f.open(QIODevice::WriteOnly) && f.write(text) == text.size() && f.commit()) return true;
    if (err) *err = f.errorString();
    return false;
}

// ── アレイページ: 設定 → 遠方界パターン (acoustics/ArrayDirectivity) ────────
// ソルバは要らない。素子位置と遅延が決まれば遠方界は和で書ける。
// ── 同時駆動の見積り ────────────────────────────────────────────────────────
// 有効な音源と 1 番目の有効な受音点から、直接音の距離・到達時刻・受音レベルを
// 出す。室の反射は含まない (直接音のみ — 画面にもそう書いてある)。
// 畳み込み設定の受音点リストと入力 WAV を、モデルの実データで埋める。
// (受音点はプロジェクトの受音点リスト、入力 WAV は可聴化のドライ音源)
void AcousticSourceTab::refreshConvBindings()
{
    if (m_convRecv) {
        // 使える RIR だけを並べる。項目の data は WAV のパス、計算するものは観測点の番号
        const QVariant keep = m_convRecv->currentData();
        const bool was = m_updating;
        m_updating = true;
        m_convRecv->clear();
        // 新しく読み込んだ (か計算した) RIR があれば、それを選ぶ
        const QString loaded = m_p->operaAcoustic().rirPath.trimmed();
        const bool fresh = loaded != m_convRir;
        m_convRir = loaded;
        if (!loaded.isEmpty())
            m_convRecv->addItem(I18n::tr("asrc_recv_loaded").arg(QFileInfo(loaded).fileName()), loaded);
        for (int i = 0; i < m_p->probes().size(); ++i) {
            const Probe &r = m_p->probes().at(i);
            m_convRecv->addItem(I18n::tr("asrc_recv_calc").arg(i + 1).arg(r.x).arg(r.y).arg(r.z), i);
        }
        const QVector<ReceiverRow> &rx = m_p->acoustic().receivers;
        for (int i = 0; i < rx.size(); ++i) {
            if (rx[i].rirFile.isEmpty()) continue;
            const QString name = rx[i].name.isEmpty() ? QStringLiteral("#%1").arg(i + 1) : rx[i].name;
            m_convRecv->addItem(I18n::tr("asrc_recv_file").arg(name, QFileInfo(rx[i].rirFile).fileName()), rx[i].rirFile);
        }
        if (m_convRecv->count() == 0)
            m_convRecv->addItem(I18n::tr("asrc_recv_none"));
        const AcousticOpts::ImageSource &s = m_p->acoustic().imageSource;
        const bool calc = keep.userType() == QMetaType::Int || (!keep.isValid() && loaded.isEmpty());
        const int at = fresh && !loaded.isEmpty() ? 0 : m_convRecv->findData(calc ? QVariant(s.probe) : keep);
        m_convRecv->setCurrentIndex(qMax(0, at));
        const bool computed = m_convRecv->currentData().userType() == QMetaType::Int;
        m_outChannels->setCurrentIndex(s.format);
        m_outChannels->setEnabled(computed);
        m_headModel->setItemText(4, s.hrtf.isEmpty() ? I18n::tr("asrc_hrtf_personal") : I18n::tr("srir_h_file").arg(QFileInfo(s.hrtf).fileName()));
        m_headModel->setCurrentIndex(s.hrtf.isEmpty() ? 0 : 4);
        m_headModel->setEnabled(computed && s.format == int(acoustics::SpatialFormat::Binaural));
        const bool mix = s.mixSources;
        m_mix->setChecked(mix);
        m_convDry->setEnabled(!mix);
        m_convPick->setEnabled(!mix);
        m_mixNote->setVisible(mix);
        if (mix) {
            AuralRenderJob job;
            QStringList skipped, names;
            QVector<int> used;
            SyncReport rep;
            collectVoices(&job, &used, &skipped, &rep);
            for (const AuralVoice &v : job.voices)
                names << QStringLiteral("%1 (%2, %3 dB%4)").arg(v.name, QFileInfo(v.path).fileName()).arg(v.level_dB)
                             .arg(v.start_s > 0.0 ? I18n::tr("asrc_mix_from").arg(v.start_s) : QString());
            QString text = names.isEmpty() ? I18n::tr("asrc_mix_none") : I18n::tr("asrc_mix_use").arg(names.join(QStringLiteral(" / ")));
            if (!skipped.isEmpty()) text += QLatin1Char('\n') + I18n::tr("asrc_mix_skip").arg(skipped.join(QStringLiteral(" / ")));
            if (rep.unrepresentable > 0) text += QLatin1Char('\n') + I18n::tr("asrc_mix_omni").arg(rep.unrepresentable);
            if (!computed) text += QLatin1Char('\n') + I18n::tr("asrc_mix_point");
            QStringList moving;
            for (int i = 0; i < used.size(); ++i) {
                const AcousticSourceRow &r = m_p->acoustic().sources[used[i]];
                names[i] = job.voices[std::size_t(i)].name;
                if ((r.hasMotion ? r.motion.kind : i == 0 ? s.motion.kind : int(SourceMotion::Still)) != SourceMotion::Still) moving << names[i];
            }
            if (computed && !moving.isEmpty()) text += QLatin1Char('\n') + I18n::tr("asrc_mix_moves").arg(moving.join(QStringLiteral(" / ")));
            if (computed && !names.isEmpty() && s.motion.headTurns)
                text += QLatin1Char('\n') + I18n::tr("asrc_mix_turns").arg(names[0]);
            m_mixNote->setText(text);
            m_motion->setSources(used, names);
        } else {
            m_motion->setSources({}, {});
        }
        m_motion->setEnabled(computed);
        m_headMic->refresh(computed && s.format == int(acoustics::SpatialFormat::Binaural), computed);
        m_updating = was;
    }
    if (m_convDry) {
        const QString dry = m_p->operaAcoustic().auralizationDryFile;
        if (m_convDry->text() != dry) {
            const bool was = m_updating;
            m_updating = true;
            m_convDry->setText(dry);
            m_updating = was;
        }
    }
}

void AcousticSourceTab::updateDrive()
{
    if (!m_driveTable || !m_driveSummary) return;
    const double c = 343.0;                 // 20 °C の空気

    // 受音点: 有効な先頭 1 点
    const QVector<ReceiverRow> &rx = m_p->acoustic().receivers;
    int ri = -1;
    for (int i = 0; i < rx.size(); ++i)
        if (rx[i].enabled) { ri = i; break; }

    struct Row { QString name; double dist, arrive, level, dir; bool known; };
    QVector<Row> rows;
    if (ri >= 0) {
        const acoustics::SpeakerBand shape = pa::sourceBand(m_p->acoustic(), dirBandHz(m_p->acoustic().sourceDirectivity.band));
        const bool shaped = !shape.h.empty();      // 測定値を選んだのに無ければ false
        const double q[3] = { rx[ri].x, rx[ri].y, rx[ri].z };
        for (const AcousticSourceRow &s : m_p->acoustic().sources) {
            if (!s.enabled) continue;
            const double dx = s.x_m - rx[ri].x;
            const double dy = s.y_m - rx[ri].y;
            const double dz = s.z_m - rx[ri].z;
            const double d = std::sqrt(dx * dx + dy * dy + dz * dz);
            Row r;
            r.name = s.name.isEmpty() ? QStringLiteral("—") : s.name;
            r.dist = d;
            r.arrive = d / c * 1000.0;      // [ms]
            r.dir = pa::sourceGainDb(s, shape, q, &r.known);
            if (s.kind == AcousticSourceRow::Directional && !shaped) r.known = false;
            r.level = s.level_dB + levelsum::spreadingLoss_db(d) + r.dir;
            rows.push_back(r);
        }
    }
    if (rows.isEmpty()) {
        m_driveTable->setRowCount(0);
        m_driveSummary->setText(I18n::tr("asrc_dr_none"));
        return;
    }

    // 距離補正: 一番遠い音源に合わせて他を遅らせる (負の遅延は作れない)
    double maxArrive = rows[0].arrive;
    for (const Row &r : rows) maxArrive = std::max(maxArrive, r.arrive);
    const bool align = m_distComp && m_distComp->isChecked();

    auto item = [](const QString &t, bool right) {
        auto *it = new QTableWidgetItem(t);
        it->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        if (right) it->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        return it;
    };
    m_driveTable->setRowCount(rows.size());
    std::vector<double> levels;
    for (int i = 0; i < rows.size(); ++i) {
        const Row &r = rows[i];
        m_driveTable->setItem(i, 0, item(r.name, false));
        m_driveTable->setItem(i, 1, item(QString::number(r.dist, 'f', 2), true));
        m_driveTable->setItem(i, 2,
                              item(QString::number(r.arrive, 'f', 2), true));
        m_driveTable->setItem(i, 3,
                              item(align ? QString::number(maxArrive - r.arrive,
                                                           'f', 2)
                                         : QStringLiteral("—"), true));
        m_driveTable->setItem(i, 4, item(r.known ? QString::number(r.dir, 'f', 1) : QStringLiteral("—"), true));
        m_driveTable->setItem(i, 5,
                              item(QString::number(r.level, 'f', 1), true));
        levels.push_back(r.level);
    }

    const levelsum::Result inc = levelsum::energySum(levels);
    const levelsum::SumResult coh = levelsum::coherentSum(levels);
    double loudest = levels[0];
    for (double v : levels) loudest = std::max(loudest, v);

    QString msg = I18n::tr("asrc_dr_sum")
                      .arg(rx[ri].name.isEmpty() ? QString::number(ri + 1)
                                                 : rx[ri].name,
                           QString::number(inc.total_db, 'f', 1),
                           QString::number(coh.total_db, 'f', 1),
                           QString::number(loudest, 'f', 1));
    // クリップ防止: 位相が揃った最悪ケースで 1 本ぶんへ収める余裕を出す
    if (m_clipPrevent && m_clipPrevent->isChecked() && coh.valid) {
        const double trim = coh.total_db - loudest;
        if (trim > 0.05)
            msg += I18n::tr("asrc_dr_clip").arg(QString::number(trim, 'f', 1));
    }
    if (align)
        msg += I18n::tr("asrc_dr_aligned")
                   .arg(QString::number(maxArrive, 'f', 2));
    else if (rows.size() >= 2) {
        double minArrive = rows[0].arrive;
        for (const Row &r : rows) minArrive = std::min(minArrive, r.arrive);
        msg += I18n::tr("asrc_dr_nodelay")
                   .arg(QString::number(maxArrive - minArrive, 'f', 2));
    }
    for (const Row &r : rows)
        if (!r.known) { msg += I18n::tr("asrc_dr_noaim"); break; }
    QStringList away;
    for (const Row &r : rows)
        if (r.known && r.dir < -12.0) away << r.name;
    if (!away.isEmpty()) msg += I18n::tr("asrc_dr_away").arg(away.join(QStringLiteral(", ")));
    m_driveSummary->setText(msg);
}

// widgets → model
void AcousticSourceTab::storeArray()
{
    if (m_updating || !m_arrCovTable) return;
    AcousticOpts::LineArray &s = m_p->acoustic().lineArray;
    const AcousticOpts::LineArray was = s;
    // 読めない欄は前の値のまま (画面には理由が出る)
    const auto number = [](const QLineEdit *e, double *value, double lo, double hi) {
        bool ok = false;
        const double v = e->text().trimmed().toDouble(&ok);
        if (ok && v >= lo && v <= hi) *value = v;
    };
    double n = s.elements;
    number(m_arrElems, &n, 1.0, 128.0);
    s.elements = int(n);
    number(m_arrSpacing, &s.spacing_m, 0.01, 10.0);
    s.curve = m_arrCurve->currentIndex();
    QVector<double> splay;
    for (const QString &p : m_arrSplay->text().split(QRegularExpression("[,\\s]+"), Qt::SkipEmptyParts)) {
        bool ok = false;
        const double v = p.toDouble(&ok);
        if (ok && splay.size() < 128) splay.push_back(qBound(-180.0, v, 180.0));
    }
    s.splay_deg = splay;
    s.steerAuto = m_arrSteer->isChecked();
    if (!s.steerAuto) number(m_arrSteerDeg, &s.steer_deg, -90.0, 90.0);
    s.near_m = m_arrNear->value();
    s.far_m = m_arrFar->value();
    s.uniform_dB = m_arrUniform->value();
    s.gratingWarn = m_arrGrating->isChecked();
    s.airCompensation = m_arrAir->isChecked();
    s.top_m = m_arrTop->value();
    s.earNear_m = m_arrEar0->value();
    s.earFar_m = m_arrEar1->value();
    s.temperature_C = m_arrTemp->value();
    s.humidity_pct = m_arrHum->value();
    s.band = m_arrFreq->currentIndex();
    s.subLayout = m_subLayout->currentIndex();
    s.subReverse = m_subRev->isChecked();
    number(m_subDelay, &s.subDelay_ms, 0.0, 1000.0);
    updateArray();
    if (!(s == was)) m_p->touch();
}

// model → widgets
void AcousticSourceTab::refreshArray()
{
    if (!m_arrCovTable) return;
    const AcousticOpts::LineArray &s = m_p->acoustic().lineArray;
    // 客席の計算は 7 帯域で 0.2 秒かかるので、同じ設定なら計算し直さない (起動で 3 回、
    // ドメインを切り替えるたびに 1 回呼ばれる)
    const bool same = m_arrFromModel && m_arrShown == s;
    const bool outer = m_updating;
    m_updating = true;
    const auto text = [](double v) { return QString::number(v, 'g', 6); };
    m_arrElems->setText(QString::number(s.elements));
    m_arrSpacing->setText(text(s.spacing_m));
    m_arrCurve->setCurrentIndex(s.curve);
    QStringList splay;
    for (double v : s.splay_deg) splay << text(v);
    m_arrSplay->setText(splay.join(QStringLiteral(", ")));
    m_arrSteer->setChecked(s.steerAuto);
    if (!(same && s.steerAuto))              // 自動のときは計算した向きが入っている
        m_arrSteerDeg->setText(text(s.steer_deg));
    m_arrNear->setValue(s.near_m);
    m_arrFar->setValue(s.far_m);
    m_arrUniform->setValue(s.uniform_dB);
    m_arrGrating->setChecked(s.gratingWarn);
    m_arrAir->setChecked(s.airCompensation);
    m_arrTop->setValue(s.top_m);
    m_arrEar0->setValue(s.earNear_m);
    m_arrEar1->setValue(s.earFar_m);
    m_arrTemp->setValue(s.temperature_C);
    m_arrHum->setValue(s.humidity_pct);
    m_arrFreq->setCurrentIndex(s.band);
    m_subLayout->setCurrentIndex(s.subLayout);
    m_subRev->setChecked(s.subReverse);
    m_subDelay->setText(text(s.subDelay_ms));
    m_updating = outer;
    if (same) return;
    updateArray();
    m_arrFromModel = true;
}

namespace {
acoustics::AudienceLine audienceOf(const AcousticOpts::LineArray &s)
{
    acoustics::AudienceLine l;
    l.topHeight_m = s.top_m;
    l.near_m = s.near_m;
    l.far_m = s.far_m;
    l.earNear_m = s.earNear_m;
    l.earFar_m = s.earFar_m;
    return l;
}
} // namespace

// 箱の傾きを受聴範囲から求めて、入力欄 (0.1° 単位) へ入れる
void AcousticSourceTab::fitArrayCurve()
{
    const AcousticOpts::LineArray &s = m_p->acoustic().lineArray;
    const std::vector<double> fit = acoustics::fitSplay(s.elements, s.spacing_m, audienceOf(s), s.curve != 2);
    m_arrFitNote->setText(fit.empty() ? I18n::tr("asrc_fit_ng") : QString());
    m_arrFitNote->setVisible(fit.empty());
    if (fit.empty()) return;
    QStringList text;
    double sum = 0.0, shown = 0.0;                    // 丸めた値の和が、丸める前の和から離れないようにする
    for (double v : fit) {
        sum += v;
        const double r = std::round((sum - shown) * 10.0) / 10.0;
        shown += r;
        text << QString::number(r + 0.0, 'g', 6);
    }
    m_arrSplay->setText(text.join(QStringLiteral(", ")));
    storeArray();
}

void AcousticSourceTab::updateArray()
{
    if (!m_arrPlot || !m_arrTable || !m_arrCovTable) return;
    const AcousticOpts::LineArray &s = m_p->acoustic().lineArray;
    m_arrShown = s;
    m_arrFromModel = false;                  // 入力欄から来たとき。モデルからなら呼んだ側が立てる
    const acoustics::AudienceLine seats = audienceOf(s);
    acoustics::ArrayAir air;
    air.temperature_C = s.temperature_C;
    air.humidity_pct = s.humidity_pct;
    const double c = air.soundSpeed();                // 20 °C で 343 m/s

    auto rowItem = [](const QString &t, bool right) {
        auto *it = new QTableWidgetItem(t);
        it->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        if (right) it->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        return it;
    };
    struct Line { QString name, value; };
    QVector<Line> lines;

    bool okN = false, okD = false;
    const int nEl = m_arrElems->text().trimmed().toInt(&okN);
    const double spacing = m_arrSpacing->text().trimmed().toDouble(&okD);
    const double table[7] = { 125, 250, 500, 1000, 2000, 4000, 8000 };
    const double freq = table[qBound(0, m_arrFreq->currentIndex(), 6)];
    m_arrSteerDeg->setReadOnly(m_arrSteer->isChecked());
    m_arrFit->setEnabled(m_arrCurve->currentIndex() != 0);

    if (!okN || !okD || nEl <= 0 || nEl > 128 || spacing < 0.01 || spacing > 10.0) {
        m_arrPlot->setSeries({});
        m_arrTable->clearContents();
        m_arrTable->setRowCount(1);
        m_arrTable->setItem(0, 0, rowItem(I18n::tr("asrc_beam_bad"), false));
        m_arrTable->setItem(0, 1, rowItem(QStringLiteral("—"), true));
        m_arrNote->setVisible(false);
        m_arrSteerNote->clear();
        m_arrCovPlot->setSeries({});
        m_arrCovTable->setRowCount(0);
        m_arrCovNote->setText(I18n::tr("asrc_beam_bad"));
        return;
    }

    // splay: ストレートを選んだら 0、それ以外は入力欄の並びを読む
    std::vector<double> splay;
    if (s.curve != 0) splay.assign(s.splay_deg.constBegin(), s.splay_deg.constEnd());
    double steer = s.steer_deg;
    if (s.steerAuto) {
        steer = acoustics::bestSteering(acoustics::buildLineArray(nEl, spacing, splay, 0.0, c), spacing, seats, air,
                                        s.airCompensation);
        const QSignalBlocker hold(m_arrSteerDeg);
        m_arrSteerDeg->setText(QString::number(steer, 'f', 1));
    }
    m_arrSteerNote->setText(s.steerAuto && seats.valid() ? I18n::tr("asrc_steer_note").arg(steer, 0, 'f', 1) : QString());

    const std::vector<acoustics::ArrayElement> els =
        acoustics::buildLineArray(nEl, spacing, splay, steer, c);
    std::vector<acoustics::ArrayElement> driven = els;        // 補償を入れた箱ごとのゲイン
    if (s.airCompensation) {
        const std::vector<double> g = acoustics::airCompensationDb(els, seats, air, freq);
        for (std::size_t k = 0; k < g.size(); ++k) driven[k].gain = std::pow(10.0, g[k] / 20.0);
    }
    const acoustics::ArrayPattern pat =
        acoustics::beamPattern(driven, freq, c, spacing, -90.0, 90.0, 1801);
    const acoustics::BeamMetrics bm = acoustics::beamMetrics(pat);

    QVector<QPointF> pts;
    pts.reserve(int(pat.deg.size()));
    for (std::size_t i = 0; i < pat.deg.size(); ++i)
        pts.push_back(QPointF(pat.deg[i], std::max(-30.0, pat.db[i])));
    MiniSeries ms;
    ms.pts = pts;
    ms.color = QColor("#0078D4");
    m_arrPlot->setSeries({ ms });

    const QString dash = QStringLiteral("—");
    auto deg = [](double v) { return QString::number(v, 'f', 1)
                                     + QString::fromUtf8("°"); };
    lines.push_back({ I18n::tr("asrc_beam_peak"),
                      pat.valid ? deg(pat.peakDeg) : dash });
    lines.push_back({ I18n::tr("asrc_beam_hpbw"),
                      bm.hasHpbw ? deg(bm.hpbwDeg) : dash });
    lines.push_back({ I18n::tr("asrc_beam_cov"),
                      bm.hasCoverage
                          ? (deg(bm.coverageMinDeg) + QStringLiteral(" … ")
                             + deg(bm.coverageMaxDeg))
                          : dash });
    lines.push_back({ I18n::tr("asrc_beam_sll"),
                      bm.hasSll ? (QString::number(bm.sllDb, 'f', 1)
                                   + QStringLiteral(" dB @ ")
                                   + deg(bm.sllDeg))
                                : dash });
    lines.push_back({ I18n::tr("asrc_beam_len"),
                      QString::number(nEl * spacing, 'f', 2)
                          + QStringLiteral(" m") });
    const double fg = acoustics::gratingLobeFreq(spacing, steer, c);
    lines.push_back({ I18n::tr("asrc_beam_gl"),
                      fg > 0.0 ? (QString::number(fg, 'f', 0)
                                  + QStringLiteral(" Hz"))
                               : dash });

    m_arrTable->clearContents();
    m_arrTable->setRowCount(lines.size());
    for (int i = 0; i < lines.size(); ++i) {
        m_arrTable->setItem(i, 0, rowItem(lines[i].name, false));
        m_arrTable->setItem(i, 1, rowItem(lines[i].value, true));
    }
    // 「グレーティングローブ抑制」を入れているのに超えているなら言う
    const bool over = (fg > 0.0 && freq >= fg);
    m_arrNote->setVisible(over && m_arrGrating->isChecked());
    if (over) m_arrNote->setText(I18n::tr("asrc_beam_glwarn"));

    // ── 客席に沿ったレベル ──────────────────────────────────────────────
    m_arrCovTable->setRowCount(0);
    m_arrCovPlot->setSeries({});
    if (!seats.valid()) {
        m_arrCovNote->setText(I18n::tr("asrc_cov_bad"));
    } else {
        m_arrCovTable->setRowCount(7);
        for (int b = 0; b < 7; ++b) {
            std::vector<double> g;
            if (s.airCompensation) g = acoustics::airCompensationDb(els, seats, air, table[b]);
            clearVectorState();
            const acoustics::AudienceLevels a = acoustics::audienceLevels(els, spacing, seats, air, table[b], g);
            const double dx = seats.far_m - els.front().x, dz = seats.topHeight_m - seats.earFar_m;
            const bool ok = a.spreadDb() <= s.uniform_dB;
            const QString cell[6] = { m_arrFreq->itemText(b), QString::number(a.spreadDb(), 'f', 1),
                                      QString::number(a.farMinusNearDb(), 'f', 1),
                                      QString::number(air.absorption(table[b]) * std::sqrt(dx * dx + dz * dz), 'f', 1),
                                      g.empty() ? QStringLiteral("—") : QString::number(*std::max_element(g.begin(), g.end()), 'f', 1),
                                      I18n::tr(ok ? "asrc_cov_ok" : "asrc_cov_ng") };
            for (int k = 0; k < 6; ++k) m_arrCovTable->setItem(b, k, rowItem(cell[k], k > 0 && k < 5));
            m_arrCovTable->item(b, 5)->setForeground(QColor(ok ? "#16A34A" : "#B45309"));
            if (b != m_arrFreq->currentIndex()) continue;
            MiniSeries level, lo, hi;
            level.color = QColor("#0078D4");
            lo.color = hi.color = QColor("#8A8886");
            lo.dashed = hi.dashed = true;
            for (std::size_t i = 0; i < a.db.size(); ++i) level.pts.push_back(QPointF(a.x_m[i], a.db[i]));
            const double mid = 0.5 * (a.maxDb + a.minDb);
            lo.pts = { QPointF(seats.near_m, mid - s.uniform_dB), QPointF(seats.far_m, mid - s.uniform_dB) };
            hi.pts = { QPointF(seats.near_m, mid + s.uniform_dB), QPointF(seats.far_m, mid + s.uniform_dB) };
            m_arrCovPlot->setSeries({ level, lo, hi });
            m_arrCovNote->setText(I18n::tr("asrc_cov_legend").arg(m_arrFreq->itemText(b)).arg(s.uniform_dB, 0, 'g', 3));
        }
    }

    // ── サブアレイ ──────────────────────────────────────────────────────
    if (!m_subInfo) return;
    if (m_subLayout->currentIndex() == 0) {          // 単発
        m_subInfo->setText(I18n::tr("asrc_sub_single"));
        return;
    }
    bool okT = false;
    const double tauMs = m_subDelay->text().trimmed().toDouble(&okT);
    if (!okT || tauMs <= 0.0) {
        m_subInfo->setText(I18n::tr("asrc_sub_bad"));
        return;
    }
    const double tau = tauMs * 1e-3;
    const double dSub = c * tau;                     // 遅延に見合う間隔
    const bool rev = m_subRev->isChecked();
    // 上の評価周波数 (125 Hz〜8 kHz) はサブの帯域ではないので、前方が最大になる周波数で見る
    const double subHz = std::min(120.0, std::max(30.0, c / (4.0 * dSub)));
    const acoustics::EndfireResult ef =
        acoustics::endfire(dSub, tau, subHz, c, rev);
    QString text = I18n::tr("asrc_sub_fb")
                       .arg(QString::number(dSub, 'f', 2),
                            ef.frontBackDb > 60.0 ? QStringLiteral("> 60") : QString::number(ef.frontBackDb, 'f', 1),
                            QString::number(ef.frontDb, 'f', 1),
                            ef.backDb < -60.0 ? QStringLiteral("< -60") : QString::number(ef.backDb, 'f', 1),
                            QString::number(subHz, 'f', 0),
                            QString::number(ef.bestFreqHz, 'f', 0));
    if (!rev) text += QStringLiteral(" ") + I18n::tr("asrc_sub_needrev");
    m_subInfo->setText(text);
}

// 図・表・正面の特性を、モデルの設定から作り直す
void AcousticSourceTab::updateDirectivity()
{
    typedef AcousticOpts::SourceDirectivity D;
    const AcousticOpts &a = m_p->acoustic();
    const D &d = a.sourceDirectivity;
    bool ok = true;
    const acoustics::SpeakerBand band = pa::sourceBand(a, dirBandHz(d.band), &ok);
    m_polar->setBand(band);
    static const char *const kNote[5] = { "asrc_dn0", "asrc_dn1", "asrc_dn2", "asrc_dn3", "asrc_dn4" };
    m_dirNote->setText(I18n::tr(ok ? kNote[d.kind] : "asrc_dn4_none"));
    QString info = I18n::tr("asrc_dp_formats");
    const auto model = a.pa.models.constFind(d.model);
    const bool measured = d.kind == D::Measured && ok;
    if (measured)
        info = I18n::tr("asrc_dp_info").arg(model->horizontal.angle_deg.size())
                   .arg(model->vertical.angle_deg.empty() ? I18n::tr("asrc_dp_v0") : I18n::tr("asrc_dp_vn").arg(model->vertical.angle_deg.size()))
                   .arg(model->freqHz.front(), 0, 'f', 0).arg(model->freqHz.back(), 0, 'f', 0) + QLatin1Char('\n') + info;
    m_dirInfo->setText(info);

    const double back = band.h.empty() ? 0.0 : -band.h[0];
    m_polarInfo->setText(I18n::tr("asrc_polar_info")
        .arg(dirBandName(d.band), beamText(band.coverage_deg(false, 3.0)), beamText(band.coverage_deg(true, 3.0)),
             beamText(band.coverage_deg(false)), beamText(band.coverage_deg(true)),
             back > 59.0 ? I18n::tr("asrc_over").arg(59) : QStringLiteral("%1 dB").arg(back, 0, 'f', 1))
        .arg(band.q, 0, 'f', 1).arg(10.0 * std::log10(band.q), 0, 'f', 1));

    for (int r = 0; r < kDirBands; ++r) {
        const acoustics::SpeakerBand b = r == d.band ? band : pa::sourceBand(a, dirBandHz(r));
        const QString cells[5] = { dirBandName(r), beamText(b.coverage_deg(false)), beamText(b.coverage_deg(true)),
                                   QString::number(b.q, 'f', 1), QString::number(10.0 * std::log10(b.q), 'f', 1) };
        for (int c = 0; c < 5; ++c) m_bandTable->setItem(r, c, new QTableWidgetItem(ok || c == 0 ? cells[c] : kDash));
    }

    MiniSeries fr;
    fr.color = kAcc;
    double lo = -12.0, hi = 12.0;
    if (measured) {
        const std::vector<double> level = acoustics::polarOnAxis(*model);
        for (std::size_t i = 0; i < level.size(); ++i) fr.pts.push_back({ std::log10(model->freqHz[i]), level[i] });
        lo = 5.0 * std::floor(*std::min_element(level.begin(), level.end()) / 5.0) - 5.0;
        hi = 5.0 * std::ceil(*std::max_element(level.begin(), level.end()) / 5.0) + 5.0;
    } else if (ok) {
        fr.pts = { { std::log10(20.0), 0.0 }, { std::log10(20000.0), 0.0 } };
    }
    m_freqResp->setLabels(I18n::tr("ax_freq_log"), measured ? QStringLiteral("dB") : I18n::tr("asrc_ax_rel"));
    m_freqResp->setYRange(lo, hi);
    m_freqResp->setSeries({ fr });
    m_frNote->setText(I18n::tr(measured ? "asrc_fr_note_file" : "asrc_fr_note_model"));
}

// ── page: array ─────────────────────────────────────────────────────────────
QWidget *AcousticSourceTab::buildArrayPage()
{
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setSpacing(8);

    auto *s = new SectionBox(I18n::tr("asrc_array_section"), page);
    auto *hint = new QLabel(I18n::tr("asrc_array_hint"), s);
    hint->setWordWrap(true);
    s->vbox()->addWidget(hint);
    m_arrElems = new QLineEdit("12", s);
    m_arrElems->setMaximumWidth(60);
    s->form()->addRow(I18n::tr("asrc_elems"), m_arrElems);
    auto *spacingRow = new QHBoxLayout();
    m_arrSpacing = new QLineEdit("0.35", s);
    m_arrSpacing->setMaximumWidth(60);
    spacingRow->addWidget(m_arrSpacing);
    spacingRow->addWidget(new QLabel("m", s));
    spacingRow->addStretch(1);
    s->form()->addRow(I18n::tr("asrc_spacing"), spacingRow);
    m_arrCurve = new QComboBox(s);
    m_arrCurve->addItem(I18n::tr("asrc_c_straight"));
    m_arrCurve->addItem(I18n::tr("asrc_c_j"));
    m_arrCurve->addItem(I18n::tr("asrc_c_banana"));
    m_arrCurve->addItem(I18n::tr("asrc_c_custom"));
    m_arrCurve->setCurrentIndex(1);   // mock: value="jcurve"
    s->form()->addRow(I18n::tr("asrc_curve"), m_arrCurve);
    auto *splayRow = new QHBoxLayout();
    m_arrSplay = new QLineEdit("0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 12, 14", s);
    splayRow->addWidget(m_arrSplay, 1);
    splayRow->addWidget(new QLabel(I18n::tr("asrc_splay_unit"), s));
    s->form()->addRow(I18n::tr("asrc_splay"), splayRow);
    m_arrFit = new QPushButton(I18n::tr("asrc_fit"), s);
    m_arrFit->setToolTip(I18n::tr("asrc_fit_tip"));
    connect(m_arrFit, &QPushButton::clicked, this, &AcousticSourceTab::fitArrayCurve);
    auto *fitRow = new QHBoxLayout();
    fitRow->addWidget(m_arrFit);
    fitRow->addStretch(1);
    s->form()->addRow(QString(), fitRow);
    m_arrFitNote = new QLabel(s);
    m_arrFitNote->setWordWrap(true);
    m_arrFitNote->setStyleSheet("color:#B45309;");
    m_arrFitNote->setVisible(false);
    s->vbox()->addWidget(m_arrFitNote);
    v->addWidget(s);

    auto *sd = new SectionBox(I18n::tr("asrc_dg_section"), page);
    auto *steerRow = new QHBoxLayout();
    m_arrSteer = new QCheckBox(I18n::tr("asrc_steer_auto"), sd);
    m_arrSteer->setChecked(true);
    m_arrSteerDeg = new QLineEdit("0", sd);
    m_arrSteerDeg->setMaximumWidth(60);
    steerRow->addWidget(m_arrSteer);
    steerRow->addWidget(m_arrSteerDeg);
    steerRow->addWidget(new QLabel(I18n::tr("asrc_steer_unit"), sd));
    steerRow->addStretch(1);
    sd->form()->addRow(I18n::tr("asrc_beam_steer"), steerRow);
    const auto spin = [](QWidget *parent, double lo, double hi, double step, int digits, const char *unit) {
        auto *b = new QDoubleSpinBox(parent);
        b->setRange(lo, hi);
        b->setSingleStep(step);
        b->setDecimals(digits);
        b->setSuffix(QLatin1Char(' ') + QString::fromUtf8(unit));
        b->setKeyboardTracking(false);
        return b;
    };
    const auto pair = [sd](const char *key, QWidget *a, const char *between, QWidget *b) {
        auto *row = new QHBoxLayout();
        row->addWidget(a);
        if (b) {
            row->addWidget(new QLabel(QString::fromUtf8(between), sd));
            row->addWidget(b);
        }
        row->addStretch(1);
        sd->form()->addRow(I18n::tr(key), row);
    };
    m_arrSteerNote = new QLabel(sd);
    m_arrSteerNote->setWordWrap(true);
    sd->form()->addRow(m_arrSteerNote);
    m_arrNear = spin(sd, 0.5, 1000.0, 1.0, 1, "m");
    m_arrFar = spin(sd, 0.5, 1000.0, 1.0, 1, "m");
    pair("asrc_coverage", m_arrNear, "〜", m_arrFar);
    m_arrTop = spin(sd, 0.0, 100.0, 0.5, 2, "m");
    pair("asrc_top", m_arrTop, "", nullptr);
    m_arrEar0 = spin(sd, -100.0, 100.0, 0.1, 2, "m");
    m_arrEar1 = spin(sd, -100.0, 100.0, 0.1, 2, "m");
    pair("asrc_ear", m_arrEar0, "/", m_arrEar1);
    m_arrTemp = spin(sd, -20.0, 50.0, 1.0, 1, "℃");
    m_arrHum = spin(sd, 10.0, 100.0, 5.0, 0, "%");
    pair("asrc_airstate", m_arrTemp, "/", m_arrHum);
    m_arrUniform = spin(sd, 0.1, 30.0, 0.5, 1, "dB");
    m_arrUniform->setPrefix(QString::fromUtf8("±"));
    pair("asrc_uniform", m_arrUniform, "", nullptr);
    auto *chkRow = new QHBoxLayout();
    m_arrGrating = new QCheckBox(I18n::tr("asrc_grating"), sd);
    m_arrGrating->setChecked(true);
    m_arrAir = new QCheckBox(I18n::tr("asrc_airabs"), sd);
    m_arrAir->setToolTip(I18n::tr("asrc_air_tip"));
    chkRow->addWidget(m_arrGrating);
    chkRow->addWidget(m_arrAir);
    chkRow->addStretch(1);
    sd->vbox()->addLayout(chkRow);
    v->addWidget(sd);

    // ── 合成された指向性 (実計算) ────────────────────────────────────────
    auto *sr = new SectionBox(I18n::tr("asrc_beam_section"), page);
    auto *beamHint = new QLabel(I18n::tr("asrc_beam_hint"), sr);
    beamHint->setWordWrap(true);
    sr->vbox()->addWidget(beamHint);
    m_arrFreq = new QComboBox(sr);
    m_arrFreq->addItems({ "125 Hz", "250 Hz", "500 Hz", "1 kHz", "2 kHz",
                          "4 kHz", "8 kHz" });
    m_arrFreq->setCurrentIndex(3);
    m_arrFreq->setMaximumWidth(120);
    sr->form()->addRow(I18n::tr("asrc_beam_freq"), m_arrFreq);
    m_arrPlot = new MiniPlot(sr);
    m_arrPlot->setLabels(I18n::tr("asrc_beam_x"), "dB");
    m_arrPlot->setYRange(-30.0, 3.0);
    m_arrPlot->setMinimumHeight(170);
    sr->vbox()->addWidget(m_arrPlot);
    m_arrTable = new QTableWidget(0, 2, sr);
    m_arrTable->setHorizontalHeaderLabels({ I18n::tr("asrc_beam_item"),
                                            I18n::tr("asrc_beam_value") });
    m_arrTable->verticalHeader()->setVisible(false);
    m_arrTable->verticalHeader()->setDefaultSectionSize(24);
    m_arrTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_arrTable->horizontalHeader()->setSectionResizeMode(0,
                                                         QHeaderView::Stretch);
    m_arrTable->horizontalHeader()
        ->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_arrTable->setMinimumHeight(160);
    sr->vbox()->addWidget(m_arrTable);
    m_arrNote = new QLabel(sr);
    m_arrNote->setWordWrap(true);
    m_arrNote->setStyleSheet("color:#B45309;");
    m_arrNote->setVisible(false);
    sr->vbox()->addWidget(m_arrNote);
    v->addWidget(sr);

    auto *sa = new SectionBox(I18n::tr("asrc_cov_section"), page);
    auto *covHint = new QLabel(I18n::tr("asrc_cov_hint"), sa);
    covHint->setWordWrap(true);
    sa->vbox()->addWidget(covHint);
    m_arrCovPlot = new MiniPlot(sa);
    m_arrCovPlot->setLabels(I18n::tr("asrc_cov_x"), "dB");
    m_arrCovPlot->setMinimumHeight(170);
    sa->vbox()->addWidget(m_arrCovPlot);
    m_arrCovNote = new QLabel(sa);
    m_arrCovNote->setWordWrap(true);
    sa->vbox()->addWidget(m_arrCovNote);
    m_arrCovTable = new QTableWidget(0, 6, sa);
    m_arrCovTable->setObjectName("arrayCoverageTable");
    m_arrCovTable->setHorizontalHeaderLabels({ I18n::tr("asrc_cov_band"), I18n::tr("asrc_cov_spread"), I18n::tr("asrc_cov_fn"),
                                               I18n::tr("asrc_cov_air"), I18n::tr("asrc_cov_comp"), I18n::tr("asrc_cov_judge") });
    m_arrCovTable->verticalHeader()->setVisible(false);
    m_arrCovTable->verticalHeader()->setDefaultSectionSize(24);
    m_arrCovTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_arrCovTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_arrCovTable->setMinimumHeight(210);
    sa->vbox()->addWidget(m_arrCovTable);
    v->addWidget(sa);

    auto *ss = new SectionBox(I18n::tr("asrc_sub_section"), page);
    m_subLayout = new QComboBox(ss);
    m_subLayout->addItem(I18n::tr("asrc_l_single"));
    m_subLayout->addItem(I18n::tr("asrc_l_endfire"));
    m_subLayout->addItem(I18n::tr("asrc_l_cardioid"));
    m_subLayout->addItem(I18n::tr("asrc_l_gradient"));
    m_subLayout->setCurrentIndex(2);   // mock: value="cardioid"
    ss->form()->addRow(I18n::tr("asrc_layout"), m_subLayout);
    m_subRev = new QCheckBox(I18n::tr("asrc_rev_chk"), ss);
    m_subRev->setChecked(true);
    ss->form()->addRow(I18n::tr("asrc_rev_rear"), m_subRev);
    auto *delayRow = new QHBoxLayout();
    m_subDelay = new QLineEdit("3.5", ss);
    m_subDelay->setMaximumWidth(60);
    delayRow->addWidget(m_subDelay);
    delayRow->addWidget(new QLabel("ms", ss));
    delayRow->addStretch(1);
    ss->form()->addRow(I18n::tr("asrc_delay_rear"), delayRow);
    m_subInfo = new QLabel(ss);
    m_subInfo->setWordWrap(true);
    ss->vbox()->addWidget(m_subInfo);
    v->addWidget(ss);
    // 画面の合成結果は実計算だが、アレイの設定そのものはソルバ入力へは
    // 渡らない (.ofd/.ofdx に対応キーが無い) — そこを明示する
    v->addWidget(tabhelp::unwiredNote(page, I18n::tr("asrc_uw_array")));
    v->addStretch(1);

    // 入力が変わったら保存して合成し直す
    for (QLineEdit *e : { m_arrElems, m_arrSpacing, m_arrSplay, m_arrSteerDeg, m_subDelay })
        connect(e, &QLineEdit::editingFinished, this, &AcousticSourceTab::storeArray);
    for (QComboBox *b : { m_arrCurve, m_arrFreq, m_subLayout })
        connect(b, &QComboBox::currentIndexChanged, this, &AcousticSourceTab::storeArray);
    for (QCheckBox *b : { m_arrSteer, m_arrGrating, m_arrAir, m_subRev })
        connect(b, &QCheckBox::toggled, this, &AcousticSourceTab::storeArray);
    for (QDoubleSpinBox *b : { m_arrNear, m_arrFar, m_arrUniform, m_arrTop, m_arrEar0, m_arrEar1, m_arrTemp, m_arrHum })
        connect(b, &QDoubleSpinBox::valueChanged, this, &AcousticSourceTab::storeArray);
    m_arrElems->setObjectName("arrayElements");
    m_arrCurve->setObjectName("arrayCurve");
    m_arrSplay->setObjectName("arraySplay");
    m_arrFit->setObjectName("arrayFit");
    m_arrSteer->setObjectName("arraySteerAuto");
    m_arrSteerDeg->setObjectName("arraySteer");
    m_arrFar->setObjectName("arrayFar");
    m_arrUniform->setObjectName("arrayUniform");
    m_arrAir->setObjectName("arrayAir");
    m_arrTable->setObjectName("arrayBeamTable");
    refreshArray();
    return page;
}

// ── page: aural ─────────────────────────────────────────────────────────────
QWidget *AcousticSourceTab::buildAuralPage()
{
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setSpacing(8);

    auto *s = new SectionBox(I18n::tr("asrc_aural_section"), page);
    auto *hint = new QLabel(I18n::tr("asrc_aural_hint"), s);
    hint->setWordWrap(true);
    hint->setTextFormat(Qt::RichText);
    s->vbox()->addWidget(hint);
    v->addWidget(s);

    auto *sc = new SectionBox(I18n::tr("asrc_conv_section"), page);
    auto *inRow = new QHBoxLayout();
    auto *inWav = new QLineEdit(sc);
    inWav->setPlaceholderText("anechoic_speech_48k.wav");
    m_convDry = inWav;
    auto *inBtn = new QPushButton("📁", sc);
    inBtn->setMaximumWidth(36);
    inRow->addWidget(inWav, 1);
    inRow->addWidget(inBtn);
    sc->form()->addRow(I18n::tr("asrc_input_wav"), inRow);
    m_convPick = inBtn;
    m_mix = new QCheckBox(I18n::tr("asrc_mix"), sc);
    m_mix->setObjectName(QStringLiteral("auralMix"));
    m_mix->setToolTip(I18n::tr("asrc_mix_tip"));
    sc->form()->addRow(QString(), m_mix);
    m_mixNote = new QLabel(sc);
    m_mixNote->setObjectName(QStringLiteral("auralMixNote"));
    m_mixNote->setWordWrap(true);
    m_mixNote->hide();
    sc->vbox()->addWidget(m_mixNote);
    connect(m_mix, &QCheckBox::toggled, this, [this](bool on) {
        if (m_updating) return;
        m_p->acoustic().imageSource.mixSources = on;
        m_p->touch();
        refreshConvBindings();
    });
    // 入力 WAV は可聴化のドライ音源そのもの (同じモデルを編集する)
    connect(inWav, &QLineEdit::editingFinished, this, [this, inWav] {
        if (m_updating) return;
        const QString wav = inWav->text().trimmed();
        if (m_p->operaAcoustic().auralizationDryFile == wav) return;
        m_p->operaAcoustic().auralizationDryFile = wav;
        m_p->touch();
    });
    // RIR: 読み込んだ WAV か、観測点を選んで鏡像法で計算する
    m_convRecv = tabhelp::contentsCombo(sc);
    m_convRecv->setObjectName(QStringLiteral("auralReceiver"));
    sc->form()->addRow(I18n::tr("asrc_recv_irf"), m_convRecv);
    // 出力チャネルは計算するときだけ選べる (音響タブの Image-Source と同じ設定)
    m_outChannels = new QComboBox(sc);
    m_outChannels->setObjectName(QStringLiteral("auralChannels"));
    m_outChannels->addItems(SpatialRirPanel::formatNames());
    m_outChannels->setToolTip(I18n::tr("asrc_oc_tip"));
    sc->form()->addRow(I18n::tr("asrc_outch"), m_outChannels);
    for (QComboBox *c : { m_convRecv, m_outChannels }) {
        connect(c, &QComboBox::currentIndexChanged, this, [this] {
            if (m_updating) return;
            AcousticOpts::ImageSource &s = m_p->acoustic().imageSource;
            if (m_convRecv->currentData().userType() == QMetaType::Int) s.probe = m_convRecv->currentData().toInt();
            s.format = m_outChannels->currentIndex();
            m_p->touch();
        });
    }
    m_headModel = new QComboBox(sc);
    m_headModel->addItem(I18n::tr("asrc_hrtf_sphere"));
    m_headModel->addItem("KEMAR (MIT)");
    m_headModel->addItem("CIPIC (UC Davis)");
    m_headModel->addItem("SADIE II (York)");
    m_headModel->addItem(I18n::tr("asrc_hrtf_personal"));
    m_headModel->setToolTip(I18n::tr("asrc_hrtf_why"));
    tabhelp::disableComboItems(m_headModel, { 1, 2, 3 }, I18n::tr("asrc_hrtf_why"));
    m_headModel->setObjectName(QStringLiteral("auralHead"));
    connect(m_headModel, &QComboBox::activated, this, [this](int i) {
        AcousticOpts::ImageSource &s = m_p->acoustic().imageSource;
        QString file;
        if (i == 4) {
            file = SpatialRirPanel::askHead(this, s.hrtf);
            if (file.isEmpty()) file = s.hrtf;
        }
        s.hrtf = file;
        m_p->touch();
        refreshConvBindings();
    });
    sc->form()->addRow(I18n::tr("asrc_hrtf"), m_headModel);
    m_motion = new SourceMotionBox(m_p, sc);
    sc->form()->addRow(I18n::tr("smot_row"), m_motion);
    m_headMic = new HeadMicBox(m_p, sc);
    sc->form()->addRow(I18n::tr("asrc_mic"), m_headMic);
    connect(m_headMic, &HeadMicBox::presetApplied, this, [this] {
        refreshConvBindings();
        m_motion->refresh();
    });
    // 畳み込みは FFT 重畳加算で固定 (差が出るのは実時間処理だけ)
    auto *conv = new QComboBox(sc);
    conv->addItem(I18n::tr("asrc_cv_direct"));
    conv->addItem(I18n::tr("asrc_cv_fft"));
    conv->addItem(I18n::tr("asrc_cv_part"));
    conv->setCurrentIndex(1);    // FFT (実装どおり)
    tabhelp::disableComboItems(conv, { 0, 2 }, I18n::tr("asrc_cv_why"));
    sc->form()->addRow(I18n::tr("asrc_convmode"), conv);
    {
        auto *note = new QLabel(I18n::tr("asrc_conv_wired"), sc);
        note->setWordWrap(true);
        note->setStyleSheet("color:#7A7A7A; font-size:11px;");
        sc->vbox()->addWidget(note);
    }
    v->addWidget(sc);

    auto *sr = new SectionBox(I18n::tr("asrc_render_section"), page);
    m_renderFile = new QLineEdit(QStringLiteral("auralized.wav"), sr);
    m_renderFile->setObjectName(QStringLiteral("auralOutput"));
    m_renderFile->setToolTip(I18n::tr("asrc_out_tip"));
    sr->form()->addRow(I18n::tr("asrc_outfile"), m_renderFile);
    m_renderRate = new QComboBox(sr);
    m_renderRate->addItems({ "44.1 kHz", "48 kHz", "96 kHz", "192 kHz" });
    m_renderRate->setCurrentIndex(1);   // mock: value="48"
    sr->form()->addRow(I18n::tr("asrc_srate"), m_renderRate);
    m_renderBits = new QComboBox(sr);
    m_renderBits->setObjectName(QStringLiteral("auralBits"));
    m_renderBits->addItems({ "16-bit", "24-bit", "32-bit float" });
    m_renderBits->setCurrentIndex(1);   // mock: value="24"
    sr->form()->addRow(I18n::tr("asrc_bits"), m_renderBits);
    auto *btnRow = new QHBoxLayout();
    m_renderBtn = new QPushButton(I18n::tr("asrc_btn_render"), sr);
    m_renderBtn->setObjectName(QStringLiteral("auralRender"));
    auto *listenBtn = new QPushButton(I18n::tr("asrc_btn_listen2"), sr);
    auto *abBtn     = new QPushButton(I18n::tr("asrc_btn_ab"), sr);
    connect(m_renderBtn, &QPushButton::clicked, this, &AcousticSourceTab::renderAuralWav);
    btnRow->addWidget(m_renderBtn);
    btnRow->addWidget(listenBtn);
    btnRow->addWidget(abBtn);
    btnRow->addStretch(1);
    sr->vbox()->addLayout(btnRow);
    m_renderStatus = new QLabel(sr);
    m_renderStatus->setObjectName(QStringLiteral("auralStatus"));
    m_renderStatus->setWordWrap(true);
    m_renderStatus->setTextInteractionFlags(Qt::TextSelectableByMouse);
    sr->vbox()->addWidget(m_renderStatus);
    v->addWidget(sr);

    auto *sa = new SectionBox(I18n::tr("asrc_ab_section"), page);
    sa->vbox()->addWidget(new AbxPanel(m_p, sa));
    v->addWidget(sa);

    // ── 可聴化品質指標 — 実測 RIR (RIR 分析タブで設定) からの実計算 ──
    auto *sq = new SectionBox(I18n::tr("asrc_quality_section"), page);
    m_qualTable = new QTableWidget(5, 3, sq);
    setupTable(m_qualTable,
               { I18n::tr("asrc_col_item"), I18n::tr("asrc_col_value"),
                 I18n::tr("asrc_col_verdict") }, 150);
    sq->vbox()->addWidget(m_qualTable);
    auto *qBtnRow = new QHBoxLayout();
    auto *qBtn = new QPushButton(I18n::tr("asrc_q_btn"), sq);
    qBtn->setObjectName(QStringLiteral("asrc_q_btn"));
    qBtnRow->addWidget(qBtn);
    qBtnRow->addWidget(new QLabel(I18n::tr("asrc_ph_window"), sq));
    m_phaseWindow = new QLineEdit(QString::number(m_p->operaAcoustic().phaseWindowMs), sq);
    m_phaseWindow->setObjectName(QStringLiteral("asrc_ph_window"));
    m_phaseWindow->setMaximumWidth(60);
    qBtnRow->addWidget(m_phaseWindow);
    qBtnRow->addWidget(new QLabel(I18n::tr("asrc_ph_window_unit"), sq));
    connect(m_phaseWindow, &QLineEdit::editingFinished, this, [this] {
        bool ok = false;
        const double ms = m_phaseWindow->text().toDouble(&ok);
        double &v = m_p->operaAcoustic().phaseWindowMs;
        if (ok && ms >= 1.0 && ms <= 100.0 && ms != v) {
            v = ms;
            m_p->operaAcoustic().enabled = true;   // 無効のままだと保存されない
            if (!m_qualBusy) clearAuralQuality();   // 前の長さでの結果を残さない
            m_p->touch();
        }
        m_phaseWindow->setText(QString::number(v));   // 範囲外は元に戻す
    });
    m_phaseBtn = new QPushButton(I18n::tr("asrc_ph_btn"), sq);
    m_phaseBtn->setObjectName(QStringLiteral("asrc_ph_btn"));
    m_phaseBtn->setToolTip(I18n::tr("asrc_ph_tip"));
    qBtnRow->addWidget(m_phaseBtn);
    qBtnRow->addStretch(1);
    sq->vbox()->addLayout(qBtnRow);
    m_qualNote = new QLabel(I18n::tr("asrc_q_idle"), sq);
    m_qualNote->setObjectName(QStringLiteral("asrc_q_note"));
    m_qualTable->setObjectName(QStringLiteral("asrc_q_table"));
    m_qualNote->setWordWrap(true);
    m_qualNote->setStyleSheet("font-size:11px; color:palette(mid);");
    sq->vbox()->addWidget(m_qualNote);
    clearAuralQuality();
    v->addWidget(sq);
    v->addStretch(1);

    connect(qBtn, &QPushButton::clicked, this,
            [this] { computeAuralQuality(); });
    connect(m_phaseBtn, &QPushButton::clicked, this, &AcousticSourceTab::saveCorrectedRir);

    // 入力WAV の参照ボタン (隣の QLineEdit にパスを反映)
    connect(inBtn, &QPushButton::clicked, this, [this, inWav] {
        const QString path = QFileDialog::getOpenFileName(
            this, I18n::tr("asrc_input_wav"), QString(),
            I18n::tr("asrc_sig_filter"));
        if (!path.isEmpty()) inWav->setText(path);
    });
    connect(m_renderRate, &QComboBox::currentIndexChanged, this,
            [this] { apply(); });
    // 試聴: 可聴化タブがレンダリングした出力 WAV を外部プレイヤで再生。
    // まだ出力が無い場合は明示的にその旨を伝える (虚偽の動作表示をしない)
    connect(listenBtn, &QPushButton::clicked, this, [this] {
        const QString out =
            m_p->operaAcoustic().auralizationOutputFile.trimmed();
        if (out.isEmpty() || !QFileInfo::exists(out)) {
            QMessageBox::information(this, I18n::tr("asrc_listen_title"),
                                     I18n::tr("asrc_norender"));
            return;
        }
        playWavExternal(this, out);
    });
    // A/B 比較: dry/wet の書き出し・比較は可聴化タブで実装済み —
    // 入力WAV を dry ファイルとして引き渡し、実行場所を案内する
    connect(abBtn, &QPushButton::clicked, this, [this, inWav] {
        const QString wav = inWav->text().trimmed();
        if (!wav.isEmpty() && QFileInfo::exists(wav)) {
            m_p->operaAcoustic().auralizationDryFile = wav;
            m_p->operaAcoustic().enabled = true;
            m_p->touch();
            QMessageBox::information(this, I18n::tr("asrc_btn_ab"),
                                     I18n::tr("asrc_ab_handoff"));
        } else {
            QMessageBox::information(this, I18n::tr("asrc_btn_ab"),
                                     I18n::tr("asrc_ab_delegate"));
        }
    });
    return page;
}

AcousticSourceTab::~AcousticSourceTab()
{
    if (m_renderCancel) *m_renderCancel = true;   // スレッドは写しだけを使うので待たない
}

std::vector<SpatialVoice> AcousticSourceTab::collectVoices(AuralRenderJob *job, QVector<int> *used, QStringList *skipped,
                                                           SyncReport *rep) const
{
    std::vector<SpatialVoice> out;
    const QVector<AcousticSourceRow> &rows = m_p->acoustic().sources;
    for (int i = 0; i < rows.size(); ++i) {
        const AcousticSourceRow &r = rows[i];
        if (!r.enabled) continue;
        const QString name = r.name.isEmpty() ? QStringLiteral("#%1").arg(i + 1) : r.name;
        if (!looksLikeAudioPath(r.signal)) { *skipped << name; continue; }
        SpatialVoice v;
        v.pos[0] = r.x_m; v.pos[1] = r.y_m; v.pos[2] = r.z_m;
        v.drive = driveOf(*m_p, r, rep);
        out.push_back(v);
        AuralVoice a;
        a.path = r.signal.trimmed();
        a.name = name;
        a.level_dB = r.level_dB;
        a.start_s = r.start_s;
        out.back().hasMotion = r.hasMotion;
        out.back().motion = r.motion;
        job->voices.push_back(a);
        used->push_back(i);
    }
    return out;
}

// 選んだ RIR (WAV か、観測点から計算) と入力 WAV を畳み込んで書き出す
void AcousticSourceTab::renderAuralWav()
{
    if (m_renderCancel) {                 // 実行中 → 中止
        *m_renderCancel = true;
        m_renderCancel.reset();
        m_renderBtn->setText(I18n::tr("asrc_btn_render"));
        m_renderStatus->setText(SpatialRirPanel::statusText(SpatialRirStatus::Cancelled, 0));
        return;
    }
    OperaAcousticSettings &o = m_p->operaAcoustic();
    AuralRenderJob job;
    const bool mix = m_p->acoustic().imageSource.mixSources;
    QVector<int> used;
    std::vector<SpatialVoice> voices;
    if (mix) {
        QStringList skipped;
        SyncReport rep;
        voices = collectVoices(&job, &used, &skipped, &rep);
        if (voices.empty()) { m_renderStatus->setText(I18n::tr("asrc_mix_none")); return; }
        if (m_convRecv->currentData().userType() == QMetaType::QString) { m_renderStatus->setText(I18n::tr("asrc_mix_point")); return; }
        job.dryPath = job.voices[0].path;     // 保存先のフォルダを決めるのに使う
    } else {
        job.dryPath = o.auralizationDryFile.trimmed();
    }
    const QString name = m_renderFile->text().trimmed();
    if (job.dryPath.isEmpty()) { m_renderStatus->setText(I18n::tr("asrc_r_nodry")); return; }
    if (name.isEmpty()) { m_renderStatus->setText(I18n::tr("asrc_r_noout")); return; }
    const QFileInfo base(m_p->filePath().isEmpty() ? job.dryPath : m_p->filePath());
    job.outPath = QDir::cleanPath(base.absoluteDir().absoluteFilePath(name));
    const QVariant rir = m_convRecv->currentData();
    if (rir.userType() == QMetaType::Int || !rir.isValid()) {
        const QString motion = m_motion->problem();
        if (!motion.isEmpty()) { m_renderStatus->setText(motion); return; }
        const SpatialRirStatus s = prepareSpatialRir(*m_p, &job.spatial, true, voices);
        if (s != SpatialRirStatus::Ok) {
            // 音源の番号は、音源リストの行番号で言う
            const bool source = s == SpatialRirStatus::SourceOutside || s == SpatialRirStatus::SourceInHead || s == SpatialRirStatus::BadDirectivity;
            if (mix && s == SpatialRirStatus::BadDirectivity)
                m_renderStatus->setText(I18n::tr("asrc_mix_aim").arg(used[job.spatial.number - 1] + 1));
            else
                m_renderStatus->setText(SpatialRirPanel::statusText(s, mix && source ? used[job.spatial.number - 1] + 1 : job.spatial.number));
            return;
        }
    } else {
        job.rirPath = rir.toString();
    }
    QStringList inputs{ job.dryPath, job.rirPath };
    for (const AuralVoice &v : job.voices) inputs << v.path;
    for (const QString &in : inputs) {
        // 無いファイルどうしの QFileInfo は「同じ」になる
        if (QFileInfo::exists(in) && QFileInfo(in) == QFileInfo(job.outPath)) {
            m_renderStatus->setText(I18n::tr("asrc_r_same"));
            return;
        }
    }
    if (QFileInfo::exists(job.outPath) && job.outPath != o.auralizationOutputFile
        && QMessageBox::question(this, I18n::tr("asrc_btn_render"), I18n::tr("asrc_r_overwrite").arg(job.outPath))
               != QMessageBox::Yes)
        return;
    job.prep = tabhelp::sourcePrep(m_p->acoustic());
    job.gainMode = o.auralizationGainMode;
    job.mic = m_p->acoustic().imageSource.microphone;
    static const double kRates[4] = { 44100, 48000, 96000, 192000 };
    job.rate = kRates[qBound(0, m_renderRate->currentIndex(), 3)];
    const int bits = m_renderBits->currentIndex();
    job.format = bits == 0 ? acoustics::WavSampleFormat::Pcm16 : bits == 1 ? acoustics::WavSampleFormat::Pcm24
                                                                           : acoustics::WavSampleFormat::Float32;

    auto out = std::make_shared<AuralRenderResult>();
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    m_renderCancel = cancel;
    m_renderBtn->setText(I18n::tr("asrc_r_stop"));
    m_renderStatus->setText(I18n::tr("asrc_r_running").arg(0));
    const QPointer<AcousticSourceTab> self(this);
    QThread *th = createWorker([job, out, cancel, self] {
        int shown = 0;
        const auto progress = [&](double q) {
            const int pct = int(100.0 * q);
            if (pct < shown + 5) return;
            shown = pct;
            QMetaObject::invokeMethod(qApp, [self, cancel, pct] {
                if (self && self->m_renderCancel == cancel)
                    self->m_renderStatus->setText(I18n::tr("asrc_r_running").arg(pct));
            }, Qt::QueuedConnection);
        };
        // 例外 (メモリ不足など) をスレッドの外へ漏らさない
        try { *out = renderAural(job, cancel.get(), progress); } catch (...) { out->status = SpatialRirStatus::Failed; }
    });
    connect(th, &QThread::finished, th, &QObject::deleteLater);
    connect(th, &QThread::finished, this, [this, out, cancel, job] {
        if (m_renderCancel != cancel) return;
        m_renderCancel.reset();
        m_renderBtn->setText(I18n::tr("asrc_btn_render"));
        const AuralRenderResult &r = *out;
        if (r.moving && r.motion.problem != acoustics::MotionProblem::None) {
            const QString why = SourceMotionBox::problemText(r.motion);
            m_renderStatus->setText(job.voices.empty() ? why : I18n::tr("smot_for").arg(job.voices[std::size_t(r.movingVoice)].name, why));
            return;
        }
        if (!r.ok) {
            m_renderStatus->setText(r.status != SpatialRirStatus::Ok ? SpatialRirPanel::statusText(r.status, r.rir.job.number)
                                                                    : I18n::tr("asrc_r_error").arg(r.error));
            return;
        }
        QString text = I18n::tr("asrc_r_done").arg(job.outPath).arg(r.channels).arg(QString::number(r.seconds, 'f', 2),
                                                  QString::number(r.info.outputPeakDbfs, 'f', 1));
        if (!job.voices.empty())
            text += QLatin1Char('\n') + I18n::tr("asrc_mix_done").arg(job.voices.size()).arg(job.voices[std::size_t(r.reference)].name);
        if (r.info.clipped)
            text += I18n::tr(job.format == acoustics::WavSampleFormat::Float32 ? "asrc_r_clip_float" : "asrc_r_clip")
                        .arg(r.info.clippedSampleCount);
        if (r.note.fromHz > 0.0 && r.note.fromHz != r.note.toHz)
            text += QLatin1Char('\n') + I18n::tr("asrc_r_resampled").arg(r.note.fromHz).arg(r.note.toHz);
        if (job.rirPath.isEmpty()) {
            const QString w = SpatialRirPanel::warnings(r.rir);
            if (!w.isEmpty()) text += QLatin1Char('\n') + w;
            if (r.moving) text += QLatin1Char('\n') + SourceMotionBox::resultText(r.motion, r.tailPoints, bool(job.spatial.turn));
            if (r.microphone) text += QLatin1Char('\n') + HeadMicBox::resultText(r, job.mic);
        }
        m_renderStatus->setText(text);
        if (m_p->operaAcoustic().auralizationOutputFile != job.outPath) {
            m_p->operaAcoustic().auralizationOutputFile = job.outPath;
            m_p->operaAcoustic().enabled = true;
            m_p->touch();
        }
    });
    th->start();
}

// 可聴化品質指標を「未算出」状態にする。値は出さず ("—")、LF は
// 算出できない理由を判定欄に書く (絶対規則 5・6: 偽の値を出さない)。
void AcousticSourceTab::clearAuralQuality()
{
    const QString items[5] = {
        I18n::tr("asrc_q_irflen"), I18n::tr("asrc_q_density"),
        I18n::tr("asrc_q_itdg"),
        I18n::tr("asrc_q_lf"), I18n::tr("asrc_q_phase"),
    };
    const QString verdicts[5] = {
        kDash, kDash, kDash,
        I18n::tr("asrc_q_lf_need"),   // ISO 3382-1 の 2ch 測定が必要
        kDash,
    };
    for (int r = 0; r < 5; ++r) {
        m_qualTable->setItem(r, 0, new QTableWidgetItem(items[r]));
        m_qualTable->setItem(r, 1, new QTableWidgetItem(kDash));
        m_qualTable->setItem(r, 2, new QTableWidgetItem(verdicts[r]));
    }
    if (m_qualNote) m_qualNote->setText(I18n::tr("asrc_q_idle"));
}

// 実測 RIR (OperaAcousticSettings::rirPath) を分析し、IRF長・初期反射密度・
// ITDG を実計算して表へ入れる。分析は QThread で非同期 (gui.md)。
// LF (側方音エネルギー) は ISO 3382-1 で無指向性 + 双指向性マイクの 2ch 測定を
// 要求するためモノ RIR からは求まらない → 「—」のまま。
void AcousticSourceTab::computeAuralQuality()
{
    if (m_qualBusy) return;
    const OperaAcousticSettings settings = m_p->operaAcoustic();
    const QString path = settings.rirPath.trimmed();
    if (path.isEmpty()) {
        m_qualNote->setText(I18n::tr("asrc_q_norir"));
        return;
    }
    if (!QFileInfo::exists(path)) {
        m_qualNote->setText(I18n::tr("asrc_q_nofile").arg(path));
        return;
    }

    struct QualData {
        bool ok = false;
        QString err;
        double duration = 0.0;      // IRF 長 [s]
        bool   haveT30 = false;
        double t30 = 0.0;           // 有効帯域の最大 T30 [s]
        int    early = 0;           // 直接音後 0–50 ms の反射数
        bool   haveItdg = false;
        double itdgSec = 0.0;       // 直接音→初反射 [s]
        acoustics::ExcessPhaseResult phase;   // 直接音の位相のずれ
        double peakMs = 0.0;        // 区間の中の反射らしいピーク [ms]
    };
    auto d = std::make_shared<QualData>();
    m_qualBusy = true;
    m_qualNote->setText(I18n::tr("asrc_q_busy"));

    QThread *th = createWorker([settings, d] {
        std::vector<double> x;
        double fs = 0.0;
        const acoustics::AcousticResult<acoustics::RirAnalysisResult> res =
            QtAcousticAdapter::analyzeFile(settings, &x, &fs);
        if (!res.success()) {
            d->err = QString::fromStdString(res.message());
            return;
        }
        const acoustics::RirAnalysisResult &r = res.value();
        d->duration = r.preprocess.durationSeconds;
        // IRF 長の判定基準に使う T30 (有効な帯域の最大値)
        for (const acoustics::BandMetricsResult &b : r.bands) {
            if (!b.metrics.t30.valid) continue;
            if (!d->haveT30 || b.metrics.t30.value > d->t30) {
                d->t30 = b.metrics.t30.value;
                d->haveT30 = true;
            }
        }
        // 反射は時刻昇順 — 最初の正遅延が ITDG、0–50 ms の個数が初期反射密度
        for (const acoustics::ReflectionEvent &e : r.reflections) {
            if (e.delayFromDirect <= 0.0) continue;
            if (!d->haveItdg) {
                d->haveItdg = true;
                d->itdgSec = e.delayFromDirect;
            }
            if (e.delayFromDirect <= 0.05) ++d->early;
        }
        d->peakMs = 1000.0 * peakInsideWindow(r, settings);
        const auto phase = acoustics::analyzeExcessPhase(
            acoustics::ArrayView<const double>(x.data(), x.size()), fs, r.directSound.sampleIndex, directWindow(settings));
        if (phase.success()) d->phase = phase.value();
        d->ok = true;
    });
    connect(th, &QThread::finished, this, [this, th, d, path, settings] {
        th->deleteLater();
        m_qualBusy = false;
        if (!d->ok) {
            clearAuralQuality();
            m_qualNote->setText(I18n::tr("asrc_q_fail").arg(d->err));
            return;
        }
        clearAuralQuality();
        auto setCell = [this](int row, const QString &value,
                              const QString &verdict, bool positive) {
            m_qualTable->setItem(row, 1, new QTableWidgetItem(value));
            auto *ver = new QTableWidgetItem(verdict);
            if (positive) ver->setForeground(QBrush(kAcc));
            m_qualTable->setItem(row, 2, ver);
        };
        // IRF 長: 減衰を最後まで含むか (T30 に満たない収録は評価に不足)
        const bool longEnough = d->haveT30 && d->duration >= d->t30;
        setCell(0, QStringLiteral("%1 s")
                       .arg(QString::number(d->duration, 'f', 2)),
                d->haveT30 ? I18n::tr(longEnough ? "asrc_q_enough"
                                                 : "asrc_q_short")
                           : kDash,
                longEnough);
        // 初期反射密度: 直接音後 0–50 ms に検出した反射の個数 (実測)
        setCell(1, I18n::tr("asrc_q_refl_n").arg(d->early), kDash, false);
        // ITDG: Beranek の親密感の目安 (≲20 ms) を満たすかだけを述べる
        // (L. L. Beranek, "Concert Halls and Opera Houses", 2nd ed.)
        if (d->haveItdg) {
            const double ms = d->itdgSec * 1000.0;
            setCell(2, QStringLiteral("%1 ms").arg(QString::number(ms, 'f', 1)),
                    ms <= 20.0 ? I18n::tr("asrc_q_good") : kDash, ms <= 20.0);
        }
        QString note = I18n::tr("asrc_q_done").arg(QFileInfo(path).fileName());
        if (d->phase.worst >= 0) {
            QStringList each;
            for (const acoustics::ExcessPhaseBand &b : d->phase.bands)
                if (b.valid)
                    each << QStringLiteral("%1 Hz %2 ms").arg(b.centerHz).arg(1000 * b.delaySeconds, 0, 'f', 2);
            const acoustics::ExcessPhaseBand &w = d->phase.bands[size_t(d->phase.worst)];
            setCell(4, I18n::tr("asrc_q_phase_value").arg(1000 * w.delaySeconds, 0, 'f', 2).arg(w.centerHz),
                    I18n::tr(d->phase.belowThreshold ? "asrc_q_phase_ok" : "asrc_q_phase_over")
                        .arg(1000 * w.thresholdSeconds, 0, 'f', 1), d->phase.belowThreshold);
            note += QLatin1Char('\n') + I18n::tr("asrc_q_phase_note")
                .arg(QString::number(settings.phaseWindowMs), each.join(QStringLiteral(" / ")));
            if (d->peakMs > 0.0)
                note += QLatin1Char('\n') + I18n::tr("asrc_q_phase_peak").arg(d->peakMs, 0, 'f', 1);
        } else {
            setCell(4, kDash, I18n::tr("asrc_q_phase_short"), false);
        }
        m_qualNote->setText(note);
    });
    th->start();
}

// 位相を補正した RIR を別の WAV に書く (元のファイルと設定は変えない)
void AcousticSourceTab::saveCorrectedRir()
{
    if (m_qualBusy) return;
    const OperaAcousticSettings settings = m_p->operaAcoustic();
    const QString path = settings.rirPath.trimmed();
    if (path.isEmpty() || !QFileInfo::exists(path)) {
        m_qualNote->setText(path.isEmpty() ? I18n::tr("asrc_q_norir") : I18n::tr("asrc_q_nofile").arg(path));
        return;
    }
    const QFileInfo in(path);
    QString out = QFileDialog::getSaveFileName(this, I18n::tr("asrc_ph_btn"),
        in.absoluteDir().filePath(in.completeBaseName() + QStringLiteral("_minphase.wav")), QStringLiteral("WAV (*.wav)"));
    if (out.isEmpty()) return;
    if (QFileInfo(out).suffix().isEmpty()) {   // 補った名前は上書きの確認を通っていない
        out += QStringLiteral(".wav");
        if (QFileInfo::exists(out)
            && QMessageBox::question(this, I18n::tr("asrc_ph_btn"), I18n::tr("asrc_r_overwrite").arg(out)) != QMessageBox::Yes)
            return;
    }
    if (QFileInfo(out) == in) {
        m_qualNote->setText(I18n::tr("asrc_ph_same"));
        return;
    }
    struct Data { bool ok = false; int channels = 0; QString error; };
    auto d = std::make_shared<Data>();
    m_qualBusy = true;
    m_phaseBtn->setEnabled(false);
    m_qualNote->setText(I18n::tr("asrc_ph_busy"));
    QThread *th = createWorker([settings, out, d] {
        try { d->ok = writeCorrectedRir(settings, out, &d->channels, &d->error); }
        catch (const std::exception &e) { d->error = QString::fromUtf8(e.what()); }
    });
    connect(th, &QThread::finished, th, &QObject::deleteLater);
    connect(th, &QThread::finished, this, [this, d, out] {
        m_qualBusy = false;
        m_phaseBtn->setEnabled(true);
        m_qualNote->setText(d->ok ? I18n::tr("asrc_ph_done").arg(out).arg(d->channels)
                                  : I18n::tr("asrc_ph_fail").arg(d->error));
    });
    th->start();
}

// ── domain switch (音響 ⇔ 水中) ─────────────────────────────────────────────
void AcousticSourceTab::onDomainChanged()
{
    const bool uw = isUnderwater();
    m_srcHint->setText(I18n::tr(uw ? "asrc_src_hint_uw" : "asrc_src_hint_room"));
    m_presetBtn->setText(QStringLiteral("%1 (%2)")
        .arg(I18n::tr("asrc_btn_preset"),
             I18n::tr(uw ? "asrc_preset_sonar" : "asrc_preset_speaker")));
    m_baseSplUnit->setText(uw ? QStringLiteral("dB re μPa·m")
                              : QStringLiteral("dB SPL"));
    // 表示単位はドメインで変わる (室内 = SPL@1m / 水中 = SL)
    m_srcTable->setHorizontalHeaderLabels({
        "", "#", I18n::tr("asrc_col_name"), I18n::tr("asrc_col_kind"),
        I18n::tr("asrc_col_pos"), I18n::tr("asrc_col_dir"),
        I18n::tr("asrc_col_sig"),
        I18n::tr(uw ? "asrc_col_spl_uw" : "asrc_col_spl_room"),
        I18n::tr("asrc_col_solver"), I18n::tr("asrc_col_start") });
    m_srcTable->horizontalHeaderItem(9)->setToolTip(I18n::tr("asrc_col_start_tip").arg(AcousticSourceRow::kMaxStart_s));
    m_srcTable->setColumnHidden(9, uw);
    // 反映導線は室内音響のみ (水中は BELLHOP — .ofd の feed を使わない)
    m_syncBtn->setVisible(!uw);
    m_syncNote->setVisible(!uw);
    refreshSourceTable();

    // ライブラリ表 (最終行のみドメイン依存)。音源ファイルは 1 つも同梱して
    // いないので「同梱」列は全行 "—" (○/● は同梱の誤認を招く)。
    const struct { const char *mat, *len, *use; } kLib[8] = {
        { "asrc_lib1", "15s",  "asrc_lib1u" },
        { "asrc_lib2", "15s",  "asrc_lib2u" },
        { "asrc_lib3", "30s",  "asrc_lib3u" },
        { "asrc_lib4", "20s",  "asrc_lib4u" },
        { "asrc_lib5", "1ms",  "asrc_lib5u" },
        { "asrc_lib6", "1-10s","asrc_lib6u" },
        { "asrc_lib7", "10s",  "asrc_lib7u" },
        { nullptr,     nullptr, nullptr },
    };
    for (int r = 0; r < 8; ++r) {
        const bool last = (r == 7);
        m_libTable->setItem(r, 0, new QTableWidgetItem(kDash));
        m_libTable->setItem(r, 1, new QTableWidgetItem(
            last ? I18n::tr(uw ? "asrc_lib8_uw" : "asrc_lib8_room")
                 : I18n::tr(kLib[r].mat)));
        m_libTable->setItem(r, 2, new QTableWidgetItem(
            last ? QString::fromUtf8(uw ? "5s" : "100ms")
                 : QString::fromUtf8(kLib[r].len)));
        m_libTable->setItem(r, 3, new QTableWidgetItem(
            last ? I18n::tr(uw ? "asrc_lib8u_uw" : "asrc_lib8u_room")
                 : I18n::tr(kLib[r].use)));
    }
    refresh();
}

// ── model ⇔ widgets ────────────────────────────────────────────────────────
void AcousticSourceTab::apply()
{
    if (m_updating) return;
    if (isUnderwater())
        m_p->underwater().sonarSL_dB = m_baseSpl->text().toDouble();
    else
        m_p->acoustic().srcSPL_dB = m_baseSpl->text().toDouble();
    static const int kRates[4] = { 44100, 48000, 96000, 192000 };
    m_p->acoustic().sampleRate =
        kRates[qBound(0, m_renderRate->currentIndex(), 3)];
    m_p->touch();
}

// 他のタブからも変えられる値。古い表示のままだと、ここの apply() が書き戻してしまう
void AcousticSourceTab::refreshSharedInputs()
{
    const bool was = m_updating;
    m_updating = true;
    const double spl = isUnderwater() ? m_p->underwater().sonarSL_dB
                                      : m_p->acoustic().srcSPL_dB;
    m_baseSpl->setText(QString::number(spl, 'g', 6));
    const int sr = m_p->acoustic().sampleRate;
    m_renderRate->setCurrentIndex(
        sr == 44100 ? 0 : sr == 96000 ? 2 : sr == 192000 ? 3 : 1);
    m_updating = was;
}

void AcousticSourceTab::refresh()
{
    refreshSharedInputs();
    m_updating = true;
    // 入力信号の前処理 (.ofdx acoustic.source_wav) を読み直す
    if (m_wavTrim0) {
        const AcousticOpts &a = m_p->acoustic();
        m_wavTrim0->setText(QString::number(a.wavTrimStart_s, 'g', 6));
        m_wavTrim1->setText(QString::number(a.wavTrimEnd_s, 'g', 6));
        m_wavGain->setText(QString::number(a.wavGain_dB, 'g', 6));
        m_wavHpf->setChecked(a.wavHighPass);
        m_wavHpfHz->setText(QString::number(a.wavHighPassHz, 'g', 6));
    }
    // 音源リスト (.ofdx) を読み直す
    refreshSourceTable();
    refreshDirectivity();
    refreshArray();
    if (m_phaseWindow) m_phaseWindow->setText(QString::number(m_p->operaAcoustic().phaseWindowMs));
    // 別プロジェクトが読み込まれたら、前の RIR の分析結果は無効 — 未算出へ
    if (!m_qualBusy) clearAuralQuality();
    m_updating = false;
}
