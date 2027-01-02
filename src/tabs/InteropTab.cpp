// InteropTab.cpp
#include "InteropTab.h"
#include "TabHelpers.h"
#include "../core/Project.h"
#include "SpatialRirPanel.h"
#include "../io/AcousticExport.h"
#include "../io/ImpulseText.h"
#include "../io/Touchstone.h"
#include "../kernel/ExternalTool.h"
#include "../widgets/SectionBox.h"
#include "../I18n.h"
#include "../Theme.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QFrame>
#include <QInputDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QScrollBar>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

using namespace ofd;

namespace {
// タブ専用語彙 (接頭辞 iop_) — file-local 登録
const bool s_i18n = [] {
    ofd::I18n::reg("iop_detect_title", "🧰 インストール済みツール検出", "🧰 Detected tools");
    ofd::I18n::reg("iop_detect_hint",
        "手元に入っているツールを探します。見つかったものは、ここから起動できます。"
        "見つからなくても、下の表のファイルの読み書きは使えます。",
        "Looks for the tools installed on this computer. The ones found can be "
        "started from here; the file import/export below works either way.");
    ofd::I18n::reg("iop_h_tool", "ツール", "Tool");
    ofd::I18n::reg("iop_h_kind", "種別", "Type");
    ofd::I18n::reg("iop_h_found", "検出", "Detected");
    ofd::I18n::reg("iop_h_alt", "未検出時の代替", "Fallback when not detected");
    ofd::I18n::reg("iop_found", "✓ 検出", "✓ Detected");
    ofd::I18n::reg("iop_found_manual", "✓ 検出 (手動)", "✓ Detected (manual)");
    ofd::I18n::reg("iop_notfound", "未検出", "Not found");
    ofd::I18n::reg("iop_notimpl", "未実装", "Not implemented");
    ofd::I18n::reg("iop_watch_ph", "監視フォルダを選択…",
                   "Choose a folder to watch…");
    ofd::I18n::reg("iop_probe_tip",
        "PATH と標準のインストール先の実行ファイル、Python モジュール (importlib) で検出します。"
        "GUI 専用の商用ツールは自動検出できないため、実行体を手動設定 (📁) "
        "しない限り「未検出」表示です",
        "Detected via executables on PATH and in the standard install locations, and "
        "Python modules (importlib). "
        "GUI-only commercial tools cannot be auto-detected and show "
        "\"Not found\" unless their executable is set manually (📁)");
    ofd::I18n::reg("iop_kind_oss", "OSS", "OSS");
    ofd::I18n::reg("iop_kind_free", "無償", "Freeware");
    ofd::I18n::reg("iop_kind_comm", "商用", "Commercial");
    ofd::I18n::reg("iop_kind_cloud", "商用クラウド", "Commercial cloud");
    ofd::I18n::reg("iop_rescan", "↻ 再スキャン", "↻ Rescan");
    ofd::I18n::reg("iop_setpath", "📁 ツールパスを手動設定…",
                   "📁 Set tool paths manually…");
    ofd::I18n::reg("iop_setpath_tip",
        "表で選択したツールの実行ファイルを直接指定します "
        "(自動検出より優先、QSettings に保存)",
        "Pick the executable for the tool selected in the table "
        "(takes precedence over auto-detection; stored in QSettings)");
    ofd::I18n::reg("iop_clearpath", "✕ 手動パスを解除", "✕ Clear manual path");
    ofd::I18n::reg("iop_clearpath_tip",
        "選択したツールの手動パス指定を解除します",
        "Remove the manual path override for the selected tool");
    ofd::I18n::reg("iop_pick_exe", "%1 の実行ファイルを選択",
                   "Choose the executable for %1");
    ofd::I18n::reg("iop_manual_at", "手動設定: %1", "Manually set: %1");
    ofd::I18n::reg("iop_manual_missing",
        "手動設定パスが見つかりません: %1",
        "Manually set path not found: %1");
    ofd::I18n::reg("iop_policy",
        "▸ 方針: 商用ツールがなくても全ワークフローが内蔵ソルバで完結する設計。"
        "外部ツールは「あれば相互検証に使う」位置づけ。"
        "ファイル取込・書出は相手ツールのインストール不要 (形式を直接パース)。",
        "▸ Policy: every workflow can be completed with the built-in solvers even "
        "without commercial tools. External tools are there \"for cross-validation "
        "if available\". Import/export needs no installation of the other tool "
        "(the formats are parsed directly).");

    ofd::I18n::reg("iop_bridge_title", "🔗 外部ツール連携", "🔗 Tool interoperability");
    ofd::I18n::reg("iop_bridge_hint",
        "サードパーティ製ツールとの入出力ブリッジ。すべてローカルファイル経由 "
        "(オフライン運用前提)。",
        "Import/export bridges to third-party tools — all through local files "
        "(offline operation assumed).");
    ofd::I18n::reg("iop_import", "⬅ インポート", "⬅ Import");
    ofd::I18n::reg("iop_export", "➡ エクスポート", "➡ Export");
    ofd::I18n::reg("iop_h_fmt", "形式", "Format");
    ofd::I18n::reg("iop_h_target", "対象ツール", "Target tool");
    ofd::I18n::reg("iop_h_what", "内容", "Contents");
    ofd::I18n::reg("iop_h_support", "対応", "Support");
    ofd::I18n::reg("iop_sup_ok", "対応", "Supported");
    ofd::I18n::reg("iop_sup_other", "別のタブ", "Other tab");
    ofd::I18n::reg("iop_sup_none", "未対応", "Not yet");
    ofd::I18n::reg("iop_go", "→ 開く", "→ Open");
    ofd::I18n::reg("iop_go_geometry", "形状タブを開きます。モデルを取り込んで「室にする」を押します。",
                   "Opens the geometry tab. Import the model and turn it into the room there.");
    ofd::I18n::reg("iop_go_acoustic",
        "音響タブを開きます。鏡像法の欄で出力を Ambisonics にして計算し、WAV を保存します "
        "(チャネルの順は ACN、規格化は SN3D)。",
        "Opens the acoustics tab. In the image-source section, set the output to "
        "Ambisonics, run it and save the WAV (ACN order, SN3D normalisation).");
    ofd::I18n::reg("iop_why_mesh",
        "読み手がありません。元のツールで STL・OBJ・COLLADA (.dae) に書き出せば、形状タブで読めます",
        "there is no reader. Export STL, OBJ or COLLADA (.dae) from that tool and load it on the "
        "geometry tab");
    ofd::I18n::reg("iop_go_sofa",
        "音響タブを開きます。鏡像法の欄で出力を Ambisonics か両耳にして「SOFA に保存」を押すと、"
        "音源と受音点の全部の組を 1 つのファイルに書きます。",
        "Opens the acoustics tab. In the image-source section, set the output to Ambisonics or binaural and press "
        "Save SOFA: every pair of source and receiver goes into one file.");
    ofd::I18n::reg("iop_why_etx",
        "書式の決まりを確かめられていません。.wav で渡してください",
        "the layout of the format could not be confirmed. Use .wav instead");
    ofd::I18n::reg("iop_why_elsewhere_3382",
        "この画面からは実行できません (実測RIR分析タブで CSV / JSON を書き出せます)",
        "it cannot be run from this screen (the RIR analysis tab writes CSV / JSON)");
    ofd::I18n::reg("iop_rir_in", "RIR の取込", "Import RIR");
    ofd::I18n::reg("iop_rir_in_tip",
        "REW や ARTA で書き出したインパルス応答を、実測 RIR に設定します。.wav のほか、テキスト (時刻と振幅の列、振幅だけの 1 列、"
        "REW の Impulse Response as text) も読み、.wav に直して使います。",
        "Uses an impulse response exported from REW or ARTA as the measured RIR. Besides .wav it reads text (columns of time and "
        "amplitude, a single column of amplitude, or Impulse Response as text from REW), which is converted to .wav.");
    ofd::I18n::reg("iop_rir_filter", "インパルス応答 (*.wav *.txt *.csv *.dat)", "Impulse responses (*.wav *.txt *.csv *.dat)");
    ofd::I18n::reg("iop_txt_save", "直した .wav の保存先", "Save the converted .wav");
    ofd::I18n::reg("iop_txt_rate", "サンプリング周波数がファイルに書いてありません。[Hz]",
                   "The file does not state its sampling rate. [Hz]");
    ofd::I18n::reg("iop_txt_ms", "時刻の列は ms とみなしました。", "The time column was taken as ms.");
    ofd::I18n::reg("iop_txt_s", "時刻の列は s とみなしました。", "The time column was taken as s.");
    ofd::I18n::reg("iop_txt_level", "REW の書き出しのように、最大が 1 にそろえてあるファイルでは、元の大きさは分かりません。",
                   "If the file was normalised to a peak of 1, as REW can do, the original level is unknown.");
    ofd::I18n::reg("iop_txt_e_open", "ファイルを開けません。", "The file cannot be opened.");
    ofd::I18n::reg("iop_txt_e_big", "ファイルが大きすぎます (400 MB まで)。", "The file is too large (up to 400 MB).");
    ofd::I18n::reg("iop_txt_e_empty", "数の行が 2 行以上ありません。", "There are fewer than two lines of numbers.");
    ofd::I18n::reg("iop_txt_e_columns", "%1 行目の列の数が、前の行と違います。", "Line %1 has a different number of columns.");
    ofd::I18n::reg("iop_txt_e_number", "%1 行目を数として読めません。", "Line %1 cannot be read as numbers.");
    ofd::I18n::reg("iop_txt_e_time", "1 列目が等間隔の時刻になっていません (%1 行目)。", "The first column is not evenly spaced time (line %1).");
    ofd::I18n::reg("iop_txt_e_rate", "サンプリング周波数が 4 kHz〜1 MHz に入りません。", "The sampling rate is outside 4 kHz to 1 MHz.");
    ofd::I18n::reg("iop_rir_in_ok",
        "実測 RIR に設定しました: %1\n%2 チャネル / %3 Hz / %4 秒。\n"
        "実測RIR分析タブと可聴化タブで使えます。",
        "Set as the measured RIR: %1\n%2 channel(s) / %3 Hz / %4 s.\n"
        "The RIR analysis and auralization tabs can use it.");
    ofd::I18n::reg("iop_rir_out", "RIR の書出", "Export RIR");
    ofd::I18n::reg("iop_rir_out_tip",
        "今の RIR を 32 bit 浮動小数点の .wav に書きます。REW では Import Impulse Response、"
        "DAW では畳み込みリバーブで読みます。大きさは変えません。",
        "Writes the current RIR as a 32-bit float .wav. Load it with Import Impulse "
        "Response in REW or a convolution reverb in a DAW. The level is unchanged.");
    ofd::I18n::reg("iop_txt_out_tip",
        "今の RIR をテキストに書きます (先頭に % の注釈 1 行、続けて時刻 [ms] と振幅)。REW の Import Impulse Response で読む形です。"
        "チャネルが 2 つ以上なら列が増え、REW では読めないことがあります。",
        "Writes the current RIR as text: one % comment line, then time [ms] and amplitude, the layout that Import Impulse Response in "
        "REW reads. More than one channel adds columns, which REW may not read.");
    ofd::I18n::reg("iop_rir_out_none",
        "書き出す RIR がまだありません。計算するか、実測の .wav を取り込んでください。",
        "There is no RIR to export yet. Compute one or import a measured .wav.");
    ofd::I18n::reg("iop_room_out", "室の形の書出", "Export room shape");
    ofd::I18n::reg("iop_room_out_tip",
        "室と障害物の形を .obj (単位 m、Z が上) に書きます。Blender が見つかっていれば、"
        "そのまま開けます。",
        "Writes the room and the objects as .obj (metres, Z up). If Blender was found, "
        "it can open the file right away.");
    ofd::I18n::reg("iop_room_out_ok",
        "書き出しました: %1 (室と、障害物 %2 個)\n\n"
        "Blender で読み書きするときは、Forward を Y、Up を Z にしてください。",
        "Written: %1 (the room and %2 object(s))\n\n"
        "When importing or exporting in Blender, set Forward to Y and Up to Z.");
    ofd::I18n::reg("iop_room_out_open", "\n\nBlender で開きますか。", "\n\nOpen it in Blender?");
    ofd::I18n::reg("iop_py_out", "pyroomacoustics の台本", "pyroomacoustics script");
    ofd::I18n::reg("iop_py_out_tip",
        "同じ室・障害物・吸音率・音源・受音点で RIR を計算する Python の台本を書きます。"
        "pyroomacoustics と scipy が入っていれば、続けて計算もできます。",
        "Writes a Python script that computes the RIR for the same room, objects, "
        "absorption, sources and receivers. With pyroomacoustics and scipy installed it can also be "
        "run right away.");
    ofd::I18n::reg("iop_py_out_ok",
        "書き出しました: %1 (障害物 %2 個)\n\n台本に入らないもの: 回折、面ごとの散乱係数、"
        "室からはみ出す障害物 (この計算では %3 個)。",
        "Written: %1 (%2 object(s))\n\nNot in the script: diffraction, per-surface scattering "
        "and objects that stick out of the room (%3 here).");
    ofd::I18n::reg("iop_py_run", "\n\n続けて計算しますか。", "\n\nRun it now?");
    ofd::I18n::reg("iop_py_busy", "pyroomacoustics で計算しています…", "Running pyroomacoustics…");
    ofd::I18n::reg("iop_py_stop", "■ 中止", "■ Stop");
    ofd::I18n::reg("iop_py_ng", "計算できませんでした。\n%1", "The run failed.\n%1");
    ofd::I18n::reg("iop_py_done",
        "計算しました。\n%1\n\n受音点 1 の RIR を、実測 RIR に設定しますか。",
        "Done.\n%1\n\nUse the RIR of receiver 1 as the measured RIR?");
    ofd::I18n::reg("iop_ng", "できませんでした: %1", "Failed: %1");
    ofd::I18n::reg("iop_e_write", "%1 に書けません", "cannot write %1");
    ofd::I18n::reg("iop_e_room", "計算領域 (メッシュ) がありません", "there is no computational domain (mesh)");
    ofd::I18n::reg("iop_e_badroom", "三角形メッシュの室が閉じていません (形状タブで確かめてください)",
                   "the triangle-mesh room is not closed (check the geometry tab)");
    ofd::I18n::reg("iop_e_fill",
        "「室の一部」の物体で形を作った室は、台本に書けません。形状タブで三角形メッシュの室に"
        "すれば書けます",
        "a room shaped by objects marked as part of the room cannot be written. Use a "
        "triangle-mesh room (geometry tab) instead");
    ofd::I18n::reg("iop_e_nosrc", "波源 (feed) がありません", "there is no feed");
    ofd::I18n::reg("iop_e_norcv", "観測点 (point) がありません", "there is no observation point");
    ofd::I18n::reg("iop_e_srcout", "波源 %1 が室の外にあります", "feed %1 is outside the room");
    ofd::I18n::reg("iop_e_rcvout", "観測点 %1 が室の外にあります", "observation point %1 is outside the room");
    ofd::I18n::reg("iop_e_dir", "波源 %1 の指向性が読めないか、向きがありません (音響ソルバ連携タブ)",
        "the directivity of feed %1 cannot be read or has no direction (acoustic solver tab)");
    ofd::I18n::reg("iop_e_abs", "使える吸音率がありません (ホール解析タブの吸音表)",
                   "there is no usable absorption (table on the hall analysis tab)");
    ofd::I18n::reg("iop_h_launch", "起動", "Launch");
    ofd::I18n::reg("iop_launch", "▶ 起動", "▶ Launch");
    ofd::I18n::reg("iop_launch_ng", "%1 を起動できませんでした。", "Could not start %1.");
    ofd::I18n::reg("iop_found_at", "場所: %1", "Location: %1");
    ofd::I18n::reg("iop_do_import", "📁 取込…", "📁 Import…");
    ofd::I18n::reg("iop_do_export", "💾 書出…", "💾 Export…");
    // 行ごとの「できない理由」。実装がある機能は「どこでできるか」まで書く
    ofd::I18n::reg("iop_why_elsewhere_snp",
        "この画面からは実行できません (ポスト処理が書いた Touchstone を"
        "「ファイル」メニューの Touchstone 出力で保存できます)",
        "it cannot be run from this screen (save the Touchstone file written "
        "by the post step from the File menu instead)");
    ofd::I18n::reg("iop_why_elsewhere_spice",
        "この画面からは実行できません (回路系電磁解析タブの「結果」ページに "
        "SPICE サブサーキット書出があります)",
        "it cannot be run from this screen (the circuit solvers tab has the "
        "SPICE subcircuit export on its results page)");
    ofd::I18n::reg("iop_why_elsewhere_board",
        "この画面からは実行できません (回路系電磁解析タブの「モデル/ポート」で"
        "読み込めます)",
        "it cannot be run from this screen (load it on the model / ports page of "
        "the circuit solvers tab)");
    ofd::I18n::reg("iop_why_elsewhere_tidy3d",
        "この画面からは実行できません (tidy3d タブで .json を書き出せます)",
        "it cannot be run from this screen (the tidy3d tab writes the .json)");
    ofd::I18n::reg("iop_why_elsewhere_gds",
        "この画面からは実行できません (レイアウト GDS タブで取込・書出ができます)",
        "it cannot be run from this screen (the layout GDS tab imports and "
        "exports it)");
    ofd::I18n::reg("iop_why_nospec",
        "書き出す書式の公開仕様を確認できていません (推測で書くと、開ける"
        "けれど中身が違うファイルになります)",
        "the published specification of the output format could not be "
        "confirmed (guessing would produce a file that opens but is wrong)");
    ofd::I18n::reg("iop_snp_tip",
        "実測・他ソルバの .sNp を読み、検証タブで比較できる参照系列 CSV "
        "(freq_Hz, S11_dB, …) に変換します。",
        "Reads a measured or third-party .sNp and converts it to a reference "
        "series CSV (freq_Hz, S11_dB, …) for the verification tab.");
    ofd::I18n::reg("iop_snp_title", "Touchstone の取込", "Import Touchstone");
    ofd::I18n::reg("iop_snp_filter",
        "Touchstone (*.s1p *.s2p *.s3p *.s4p *.snp);;すべてのファイル (*)",
        "Touchstone (*.s1p *.s2p *.s3p *.s4p *.snp);;All files (*)");
    ofd::I18n::reg("iop_snp_ng", "読めませんでした: %1", "Could not read: %1");
    ofd::I18n::reg("iop_snp_ok",
        "取り込みました: %1\n%2 ポート / %3 点 (%4 〜 %5 Hz) / 基準 %6 Ω。\n"
        "参照系列 CSV として保存しました: %7\n"
        "検証タブの参照データとして読み込めます (1・2 列目が周波数と S11 の dB)。",
        "Imported: %1\n%2 port(s) / %3 points (%4 to %5 Hz) / reference %6 ohm.\n"
        "Saved as a reference series CSV: %7\n"
        "The verification tab can load it (columns 1 and 2 are frequency and "
        "S11 in dB).");
    ofd::I18n::reg("iop_snp_col1",
        "\nこのファイルは第 1 列 (S_n1) だけが計算されています。"
        "残りの要素は列にしていません。",
        "\nOnly the first column (S_n1) was computed in this file, so the "
        "other elements are not written as columns.");
    ofd::I18n::reg("iop_bridge_note",
        "▸ 対応列が「対応」の行は、この画面から実行できます。「別のタブ」は実装のある"
        "場所を、「未対応」は理由を、ボタンのツールチップに書いています。ファイルの"
        "読み書きに、相手のツールは要りません。",
        "▸ Rows marked Supported run from this screen. For Other tab, the button "
        "tooltip says where the feature is; for Not yet, it gives the reason. Reading "
        "and writing files does not need the other tool.");

    ofd::I18n::reg("iop_batch_title", "一括変換", "Batch conversion");
    ofd::I18n::reg("iop_watch", "監視フォルダ", "Watch folder");
    ofd::I18n::reg("iop_browse", "📁 参照…", "📁 Browse…");
    ofd::I18n::reg("iop_auto_detect",
        "フォルダ内の対応形式を自動検出して取込キューへ",
        "Auto-detect supported formats in the folder and queue them for import");
    ofd::I18n::reg("iop_save_log", "取込後に変換ログを保存",
                   "Save a conversion log after importing");
    ofd::I18n::reg("iop_run_batch", "▶ 一括変換実行", "▶ Run batch conversion");

    ofd::I18n::reg("iop_script_title", "スクリプトAPI連携", "Scripting bridges");
    ofd::I18n::reg("iop_bd_matlab", "MATLAB (.mat 読書き)", "MATLAB (.mat read/write)");
    ofd::I18n::reg("iop_bd_jupyter", "Jupyter (HDF5経由)", "Jupyter (via HDF5)");
    ofd::I18n::reg("iop_script_note",
        "▸ 詳細はスクリプトタブ参照。全結果は HDF5 (.h5) が正本 — "
        "外部ツールはそこから読むのが最も確実。",
        "▸ See the Script tab for details. HDF5 (.h5) is the master copy of every "
        "result — reading from there is the most reliable route for external tools.");

    ofd::I18n::reg("iop_oss_title", "OSS代替スタック",
                   "Free && open-source alternatives");
    ofd::I18n::reg("iop_oss_hint",
        "商用ツールを持たない環境向けの推奨無償スタック (相互検証・後処理用)。",
        "Recommended free stack for environments without commercial tools "
        "(cross-validation and post-processing).");
    ofd::I18n::reg("iop_h_commercial", "商用ツール", "Commercial tool");
    ofd::I18n::reg("iop_h_oss", "OSS代替", "OSS alternative");
    ofd::I18n::reg("iop_h_role", "本体での位置づけ", "Role in OpenFDTD-X");
    return true;
}();

// ── バッジ (VerificationTab と同じ流儀) ─────────────────────────────────────
QLabel *makeBadge(const QString &text, const char *kind, QWidget *parent)
{
    auto *b = new QLabel(text, parent);
    QString css = "border-radius:3px; padding:1px 6px; font-size:11px;";
    if (qstrcmp(kind, "ok") == 0)        css += "background:#DFF6DD; color:#0F7B0F;";
    else if (qstrcmp(kind, "warn") == 0) css += "background:#FFF4CE; color:#9D5D00;";
    else if (qstrcmp(kind, "acc") == 0)  css += "background:#DEECF9; color:#0078D4;";
    else                                  css += "background:palette(midlight);";
    b->setStyleSheet(css);
    return b;
}

// 表の中のバッジ。ウィジェットを置くと、まだ画面に出ていない間の大きさで列の幅が
// 決まって文字が切れるので、色を付けた項目にする
QTableWidgetItem *badgeItem(const QString &text, const char *kind)
{
    auto *it = new QTableWidgetItem(text);
    it->setTextAlignment(Qt::AlignCenter);
    if (qstrcmp(kind, "ok") == 0) {
        it->setBackground(QColor("#DFF6DD")); it->setForeground(QColor("#0F7B0F"));
    } else if (qstrcmp(kind, "warn") == 0) {
        it->setBackground(QColor("#FFF4CE")); it->setForeground(QColor("#9D5D00"));
    } else if (qstrcmp(kind, "acc") == 0) {
        it->setBackground(QColor("#DEECF9")); it->setForeground(QColor("#0078D4"));
    }
    return it;
}

// 行の高さを今の列の幅に合わせ、表の高さを中身ちょうどにする
void fitRows(QTableWidget *t)
{
    t->resizeRowsToContents();
    int h = t->horizontalHeader()->height() + 2 * t->frameWidth();
    for (int r = 0; r < t->rowCount(); ++r) h += t->rowHeight(r);
    if (t->horizontalScrollBar()->maximum() > 0) h += t->horizontalScrollBar()->sizeHint().height();
    if (t->height() != h || t->minimumHeight() != h) t->setFixedHeight(h);
}

QLabel *hintLabel(const QString &text, QWidget *parent)
{
    auto *l = new QLabel(text, parent);
    l->setWordWrap(true);
    return l;
}

// ── mock の DATA / 検出表 / OSS表を転記 (検出列のみ実機スキャンに変更) ──────
// 取込/書出の実処理。既定は無し (無効化 + 理由)
// Go… は、実装のあるタブを開く
enum class BridgeAction { None = 0, TouchstoneImport,
                          RirImport, HeadImport, RirExport, RirText, RoomExport, PyroomExport,
                          GoGeometry, GoAcoustic, GoSofa };
// why: この行だけの「できない理由」(I18n キー)。nullptr なら汎用の理由。
// **行ごとに事情が違う**ので、全部まとめて「パーサが無い」にしない
// (実際にはパーサを持っている書式が混ざっていた)
struct BridgeRow { const char *fmt, *tool, *what;
                   const char *why = nullptr;
                   BridgeAction action = BridgeAction::None; };
// exe: PATH から探す実行ファイル名の候補 (';' 区切り)。pymod: python の
// import で探すモジュール名。どちらも nullptr のツール (GUI 専用の商用製品
// 等) は自動検出できず常に「未検出」表示になる — モックの固定 true/false は
// 使わない (実機と異なる「✓検出」を見せない)。
// app / vst: 標準の置き場所で探す形 (';' 区切り。exttool::findUnder の書き方)。
struct ToolRow   { const char *name; const char *kindKey;
                   const char *exe;  const char *pymod; const char *alt;
                   const char *app = nullptr; const char *vst = nullptr; };
struct OssRow    { const char *commercial, *oss, *role; };

// EM
const BridgeRow kEmIn[] = {
    { ".hfss / .aedt",   "Ansys HFSS/AEDT", "形状・材料・ポート" },
    { ".cst",            "CST Studio",      "形状・境界条件" },
    { ".pre / .cfx",     "FEKO",            "形状・MoM設定" },
    { ".kicad_pcb",      "KiCad",           "PCB導体層 → FDTD",
      "iop_why_elsewhere_board" },
    { "Gerber / ドリル",  "Altium/Eagle",    "PCB導体層 → FDTD",
      "iop_why_elsewhere_board" },
    { "ODB++",           "Altium/Eagle",    "PCBスタックアップ" },
    { ".s*p Touchstone", "VNA実測/他ソルバ", "測定Sパラ (検証比較)",
      nullptr, BridgeAction::TouchstoneImport },
};
const BridgeRow kEmOut[] = {
    { ".s*p Touchstone",   "ADS / AWR / QUCS",   "Sパラメータ",
      "iop_why_elsewhere_snp" },
    { ".ffe / .ffs",       "FEKO / CST",         "遠方界パターン",
      "iop_why_nospec" },
    { ".msi (MSI Planet)", "電波伝搬ツール",      "アンテナパターン" },
    { ".cir / .subckt",    "SPICE系",            "等価回路 (PEEC)",
      "iop_why_elsewhere_spice" },
    { ".uan",              "Savant/EMIT",        "3D放射パターン" },
    { "EMC report",        "CISPR32/FCC測定所",  "放射エミッション比較表" },
};
const ToolRow kEmTools[] = {
    { "ngspice",   "iop_kind_oss",  "ngspice",          nullptr, "— (内蔵)" },
    { "KiCad",     "iop_kind_oss",  "kicad;kicad-cli",  nullptr, ".kicad_pcb 直接パース" },
    { "Ansys HFSS","iop_kind_comm", nullptr,            nullptr, "内蔵FEM波動ソルバで代替 / .aedtは形状のみ取込" },
    { "CST Studio","iop_kind_comm", nullptr,            nullptr, "本体FDTDで同等解析 / .cst形状取込" },
    { "openEMS",   "iop_kind_oss",  "openEMS",          nullptr, "インストール推奨 (相互検証用の無償FDTD)" },
    { "scikit-rf", "iop_kind_oss",  nullptr,            "skrf",  "— (Touchstone処理)" },
};
const OssRow kEmOss[] = {
    { "HFSS / CST", "openEMS, gprMax, scikit-rf", "相互検証 (本体FDTDが主)" },
    { "ADS / AWR",  "QUCS-S + ngspice",           "回路側の共シミュレーション" },
    { "Altium",     "KiCad",                      "PCB取込元として全対応" },
};

// Optical
const BridgeRow kOptIn[] = {
    { ".zmx / .zar", "Zemax OpticStudio",   "レンズ系 → Lens Editor" },
    { ".agf / .xml", "Zemax/CODE V ガラス", "ガラスカタログ (取込済)" },
    { ".seq",        "CODE V",              "順次光学系" },
    { ".fsp",        "Lumerical FDTD",      "形状・波源・モニター" },
    { ".py (MEEP)",  "MEEP",                "Python形状定義の解釈" },
    { "GDSII/OASIS", "KLayout/SiEPIC",      "フォトニックICレイアウト",
      "iop_why_elsewhere_gds" },
};
const BridgeRow kOptOut[] = {
    { ".json (td.Simulation)", "tidy3d",              "クラウド解析 (専用タブ)",
      "iop_why_elsewhere_tidy3d" },
    { ".zmx",                  "Zemax OpticStudio",   "設計逆輸出 (レンズ)" },
    { ".s*p / .dat",           "INTERCONNECT/Aspic",  "光Sパラ・コンパクトモデル" },
    { ".fsp",                  "Lumerical",           "相互検証用" },
    { "GDSII",                 "ファウンドリ (AMF等)", "製造テープアウト (DRC済)",
      "iop_why_elsewhere_gds" },
    { ".mat / .npz",           "MATLAB / Python",     "場データ・スペクトル" },
};
const ToolRow kOptTools[] = {
    { "tidy3d client",       "iop_kind_cloud", nullptr, "tidy3d",
      "ローカルFDTDで縮小モデル検証→後日送信用 .json を保存" },
    { "Lumerical",           "iop_kind_comm",  nullptr, nullptr,
      "本体FDTD/RCWAで同等解析 / .fspは形状のみ取込" },
    { "Zemax OpticStudio",   "iop_kind_comm",  nullptr, nullptr,
      "内蔵 Lens Editor (順次光線追跡) で代替" },
    { "MEEP",                "iop_kind_oss",   nullptr, "meep",
      "インストール推奨 (相互検証用)" },
    { "KLayout",             "iop_kind_oss",   "klayout", nullptr,
      "— (GDS確認に使用可)" },
    { "RayOptics (Python)",  "iop_kind_oss",   nullptr, "rayoptics", "—" },
};
const OssRow kOptOss[] = {
    { "Lumerical",       "MEEP, Tidy3D無償枠, EMpy",
      "相互検証 (本体FDTD/RCWAが主)" },
    { "Zemax / CODE V",  "RayOptics, ray-optics (Python), Goptical",
      "内蔵Lens Editorの検証" },
    { "INTERCONNECT",    "SAX (Python S-matrix), Simphony", "回路レベル検証" },
};

// Acoustic
const BridgeRow kAcIn[] = {
    { ".wav / .txt (IR)", "REW / ARTA / 測定器",     "測ったインパルス応答 → 実測RIR分析",
      nullptr, BridgeAction::RirImport },
    { ".glb / .dae / .obj …", "Blender / SketchUp", "室・障害物の形 (形状タブ)",
      nullptr, BridgeAction::GoGeometry },
    { ".sofa",       "HRTF DB / 測った頭",      "頭の伝達関数 (鏡像法・可聴化で使う)",
      nullptr, BridgeAction::HeadImport },
    { ".xhn / .frd", "AFMG EASE",              "ホールモデル・スピーカー設定" },
    { ".par / .odm", "Odeon",                   "室形状・材料割当" },
    { ".geo / .md9", "CATT-Acoustic",           "室形状" },
    { ".ifc",        "Revit / ArchiCAD (BIM)",  "建築モデル+材料属性", "iop_why_mesh" },
    { ".skp",        "SketchUp",                "ホール3D形状", "iop_why_mesh" },
    { ".gll / .clf", "スピーカーメーカー",       "指向性 (音源タブ)" },
};
const BridgeRow kAcOut[] = {
    { ".wav (IR)",        "REW / Smaart / DAW",   "インパルス応答 (比較・畳込リバーブ)",
      nullptr, BridgeAction::RirExport },
    { ".obj",             "Blender / FreeCAD",    "室と障害物の形 (部位は材料名)",
      nullptr, BridgeAction::RoomExport },
    { ".py",              "pyroomacoustics",      "同じ室の RIR を計算する台本 (相互検証)",
      nullptr, BridgeAction::PyroomExport },
    { ".wav (AmbiX)",     "SPARTA / Reaper",      "Ambisonics 1〜3 次の空間 IR (音響タブの鏡像法)",
      nullptr, BridgeAction::GoAcoustic },
    { ".sofa",            "SPARTA / SOFA Toolbox", "室の空間 IR (全部の音源 × 受音点、音響タブの鏡像法)",
      nullptr, BridgeAction::GoSofa },
    { ".txt (IR)",        "REW / Python / 表計算", "インパルス応答 (時刻 ms と振幅)",
      nullptr, BridgeAction::RirText },
    { ".etx",             "EASERA",               "実測解析ツールとの比較", "iop_why_etx" },
    { ".xhn",             "AFMG EASE",            "モデル逆輸出", "iop_why_nospec" },
    { "ISO 3382 report",  "報告書 (CSV/JSON)",    "全指標の表", "iop_why_elsewhere_3382" },
};
const ToolRow kAcTools[] = {
    { "REW",           "iop_kind_free", "roomeqwizard;rew", nullptr,
      "— (RIR は .wav で受け渡し)",
      "REW/roomeqwizard.exe;REW/roomeqwizard;REW/REW.app;REW.app" },
    { "Blender",       "iop_kind_oss",  "blender", nullptr,
      "— (室の形は .obj で受け渡し)",
      "Blender Foundation/Blender*/blender.exe;Blender.app;blender*/blender" },
    { "FreeCAD",       "iop_kind_oss",  "freecad;FreeCAD", nullptr,
      "— (室の形は .obj / .stl で受け渡し)",
      "FreeCAD*/bin/freecad.exe;FreeCAD*/bin/FreeCAD.exe;FreeCAD.app" },
    { "pyroomacoustics", "iop_kind_oss", nullptr, "pyroomacoustics",
      "内蔵の鏡像法・外部ソルバー (入れ方は、書き出した台本の先頭に書いてあります)" },
    { "SPARTA (VST)",  "iop_kind_oss",  nullptr, nullptr,
      "内蔵バイノーラルレンダラで可聴化 (Reaper などの中で使うので、ここからは起動しない)", nullptr,
      "sparta_*;SPARTA*/sparta_*" },
    { "AFMG EASE",     "iop_kind_comm", nullptr, nullptr,
      "内蔵幾何音響+電気音響タブで代替" },
    { "Odeon",         "iop_kind_comm", nullptr, nullptr,
      "内蔵レイトレース/ISMで同等解析" },
    { "SketchUp",      "iop_kind_comm", nullptr, nullptr,
      "SketchUp から .dae か STL で書き出して、形状タブで読む" },
};
const OssRow kAcOss[] = {
    { "EASE / Odeon / CATT", "外部ソルバー (OpenAcoustics) / 鏡像法 + pyroomacoustics, RAVEN(学術)",
      "本体で完結、OSS で追検証" },
    { "EASERA / Smaart",     "REW (無償), ARTA(シェアウェア)", "実測IRの取得・比較" },
    { "SketchUp Pro",        "Blender, FreeCAD",               "形状編集→OBJ/STL/DAE取込" },
};

// Underwater
const BridgeRow kUwIn[] = {
    { ".env / .bty",   "Bellhop (AT)",       "SSP・海底地形・レイ設定" },
    { ".in (RAM)",     "RAM PE",             "放物線方程式入力" },
    { ".nc (NetCDF)",  "WOA/CMEMS/HYCOM",    "水温・塩分格子 (海洋環境タブ)" },
    { ".xyz / .grd",   "GEBCO/ETOPO",        "海底地形 (海洋環境タブ)" },
    { ".csv (CTD)",    "CTD観測データ",       "実測プロファイル → SSP" },
};
const BridgeRow kUwOut[] = {
    { ".env",         "Bellhop / Kraken",    "解析条件の相互検証" },
    { ".shd",         "AT plotshd",          "伝搬損失場" },
    { ".nc (NetCDF)", "MATLAB/Python/GIS",   "TL格子・時系列" },
    { ".wav",         "ソナー信号処理",       "受信波形 (整合フィルタ検証)" },
    { ".h5",          "本体H5アニメ/外部",   "時系列場データ" },
};
const ToolRow kUwTools[] = {
    // bellhopcxx は PATH に加えて $BELLHOPCUDA_HOME (と bin/) も探索する
    // (exeFound の特例 — GUI が実際に起動するカーネルと同じ解決規則)
    { "Bellhop (AT)",     "iop_kind_oss",  "bellhopcxx;bellhop", nullptr,
      "— (内蔵ポートもあり)" },
    { "RAM PE",           "iop_kind_oss",  "ram;rampe", nullptr,
      "内蔵PEソルバで代替 / .in書出は可" },
    { "Kraken",           "iop_kind_oss",  "krakenc;kraken", nullptr,
      "内蔵法線モードソルバで代替" },
    { "MATLAB",           "iop_kind_comm", "matlab", nullptr,
      "Python/NumPy ブリッジ (.npz/.h5) で代替" },
    { "Python+netCDF4",   "iop_kind_oss",  nullptr, "netCDF4", "—" },
};
const OssRow kUwOss[] = {
    { "—(商用少数)",
      "Bellhop/Kraken/RAM (AT一式), arlpy, UnderwaterAcoustics.jl",
      "標準ツール群がOSS — 本体ポート内蔵" },
    { "MATLAB", "Python + NumPy/SciPy/netCDF4", ".npz/.h5/.nc ブリッジ" },
};

// ── 実機のツール検出 ────────────────────────────────────────────────────────
// 実行ファイルは PATH (QStandardPaths::findExecutable)、Python モジュールは
// python3 の importlib.util.find_spec で探す。Python の確認はプロセス起動を
// 伴うので、結果をキャッシュして再スキャン時のみ取り直す。
struct ToolScanCache {
    bool scanned = false;
    QSet<QString> pymods;   // import 可能だったモジュール名
};
ToolScanCache g_toolScan;

// 検出対象の Python モジュール (全ドメインの ToolRow.pymod の合併)
const char *kPyMods = "skrf meep rayoptics netCDF4 tidy3d pyroomacoustics";

void scanPythonModules()
{
    g_toolScan.pymods.clear();
    const QString py = exttool::python();
    if (py.isEmpty()) return;   // Python 自体が無い → 全モジュール未検出
    // 1 回の起動で全モジュールをまとめて確認する (起動コスト削減)
    QStringList args{ QStringLiteral("-c"),
                      QStringLiteral(
                          "import importlib.util,sys\n"
                          "print(' '.join(m for m in sys.argv[1:]\n"
                          "      if importlib.util.find_spec(m)))") };
    for (const QString &m : QString::fromLatin1(kPyMods).split(' '))
        args << m;
    QProcess p;
    p.start(py, args);
    if (!p.waitForFinished(3000) || p.exitCode() != 0) return;
    const QStringList found = QString::fromUtf8(p.readAllStandardOutput())
                                  .trimmed().split(' ', Qt::SkipEmptyParts);
    for (const QString &m : found) g_toolScan.pymods.insert(m);
}

QStringList split(const char *list)
{
    return QString::fromUtf8(list ? list : "").split(QLatin1Char(';'), Qt::SkipEmptyParts);
}

// 見つかった場所 (無ければ空)
QString exeFound(const char *candidates)
{
    for (const QString &name :
         QString::fromLatin1(candidates).split(';', Qt::SkipEmptyParts)) {
        const QString hit = QStandardPaths::findExecutable(name);
        if (!hit.isEmpty()) return hit;
        // bellhopcxx はカーネルと同じく $BELLHOPCUDA_HOME (直下と bin/) も見る
        if (name == QLatin1String("bellhopcxx")) {
            const QString home = qEnvironmentVariable("BELLHOPCUDA_HOME");
            if (!home.isEmpty()) {
                for (const QString &sub :
                     { QString(), QStringLiteral("bin/") }) {
                    QString full = QDir(home).absoluteFilePath(sub + name);
#ifdef Q_OS_WIN
                    full += QLatin1String(".exe");
#endif
                    if (QFileInfo::exists(full)) return full;
                }
            }
        }
    }
    return QString();
}

// ── ユーザ指定パス (手動設定) ───────────────────────────────────────────────
// GUI 専用ツールや PATH 外のインストールは自動検出できないため、実行体を
// QFileDialog で選ばせて QSettings に永続化する。キーはツール名から作る
// (ドメイン間で名前は重複しないので名前が安定 ID になる)。
QString toolPathKey(const char *name)
{
    // '/' は QSettings のグループ区切りになるため潰す (現状の名前には無い)
    return QStringLiteral("interop/toolpath/")
         + QString::fromUtf8(name).replace(QLatin1Char('/'), QLatin1Char('_'));
}

QString manualToolPath(const char *name)
{
    return QSettings().value(toolPathKey(name)).toString();
}

// 検出結果: 未検出 / 自動検出 (PATH・python) / 手動設定パス
enum class Detect { NotFound, Auto, Manual };

// where = 起動できる実行ファイル。プラグインと Python モジュールでは空
Detect toolDetect(const ToolRow &t, QString *where = nullptr)
{
    const auto at = [where](const QString &path) { if (where) *where = path; };
    // ユーザが手動設定したパスを最優先 (実在すれば検出扱い)。
    // 消えている場合は無視して自動検出へフォールバックする。
    const QString mp = manualToolPath(t.name);
    // macOS の .app はフォルダー
    if (!mp.isEmpty() && (QFileInfo(mp).isFile() || mp.endsWith(QLatin1String(".app")))
        && QFileInfo::exists(mp)) { at(mp); return Detect::Manual; }
    if (!g_toolScan.scanned) {
        scanPythonModules();
        g_toolScan.scanned = true;
    }
    QString exe = t.exe ? exeFound(t.exe) : QString();
    if (exe.isEmpty() && t.app) exe = exttool::findUnder(exttool::appRoots(), split(t.app));
    if (!exe.isEmpty()) { at(exe); return Detect::Auto; }
    if (t.vst && !exttool::findUnder(exttool::vstRoots(), split(t.vst)).isEmpty()) return Detect::Auto;
    if (t.pymod && g_toolScan.pymods.contains(QString::fromLatin1(t.pymod)))
        return Detect::Auto;
    return Detect::NotFound;
}

// ドメイン → データ束 (mock の DATA[domain] || DATA.em 相当)
struct DomainData {
    const BridgeRow *imports; int nImp;
    const BridgeRow *exports; int nExp;
    const ToolRow   *tools;   int nTools;
    const OssRow    *oss;     int nOss;
};

// 行数は配列から数える (手で書いていた頃、行を足しても表に出ないことがあった)
template <int A, int B, int C, int D>
DomainData pack(const BridgeRow (&in)[A], const BridgeRow (&out)[B],
                const ToolRow (&tools)[C], const OssRow (&oss)[D])
{
    return { in, A, out, B, tools, C, oss, D };
}

DomainData dataFor(ofd::Domain d)
{
    switch (d) {
    case ofd::Domain::Optical:    return pack(kOptIn, kOptOut, kOptTools, kOptOss);
    case ofd::Domain::Acoustic:   return pack(kAcIn, kAcOut, kAcTools, kAcOss);
    case ofd::Domain::Underwater: return pack(kUwIn, kUwOut, kUwTools, kUwOss);
    default:                      return pack(kEmIn, kEmOut, kEmTools, kEmOss);
    }
}

// 種別バッジは OSS / 無償 のとき ok 色 (mock: k==="OSS"||k==="無償")
bool kindIsFree(const char *kindKey)
{
    return qstrcmp(kindKey, "iop_kind_oss") == 0
        || qstrcmp(kindKey, "iop_kind_free") == 0;
}

QTableWidgetItem *monoItem(const QString &text)
{
    auto *it = new QTableWidgetItem(text);
    QFont f = it->font();
    // 実在するファミリのみ指定する (Theme が環境ごとに解決済み)
    const QString mono = Theme::monoFontFamily();
    if (!mono.isEmpty())
        f.setFamily(mono);
    f.setStyleHint(QFont::Monospace);
    it->setFont(f);
    return it;
}

QTableWidgetItem *mutedItem(const QString &text)
{
    auto *it = new QTableWidgetItem(text);
    it->setForeground(QColor("#888888"));
    return it;
}
} // namespace

// ── InteropTab ──────────────────────────────────────────────────────────────
InteropTab::InteropTab(Project *project, QWidget *parent)
    : QScrollArea(parent), m_p(project)
{
    auto *body = new QWidget(this);
    auto *v = new QVBoxLayout(body);
    v->setContentsMargins(8, 8, 8, 8);
    v->setSpacing(8);

    // 🧰 インストール済みツール検出 / Detected tools
    auto *sd = new SectionBox(I18n::tr("iop_detect_title"), body);
    sd->vbox()->addWidget(hintLabel(I18n::tr("iop_detect_hint"), sd));
    m_detected = new QTableWidget(0, 5, sd);
    m_detected->setToolTip(I18n::tr("iop_probe_tip"));
    m_detected->setHorizontalHeaderLabels({ I18n::tr("iop_h_tool"),
                                            I18n::tr("iop_h_kind"),
                                            I18n::tr("iop_h_found"),
                                            I18n::tr("iop_h_alt"),
                                            I18n::tr("iop_h_launch") });
    m_detected->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_detected->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    m_detected->verticalHeader()->setVisible(false);
    m_detected->setEditTriggers(QAbstractItemView::NoEditTriggers);
    // 手動パス設定の対象ツールを行選択で指定する
    m_detected->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_detected->setSelectionMode(QAbstractItemView::SingleSelection);
    sd->vbox()->addWidget(m_detected);
    auto *drow = new QHBoxLayout();
    auto *rescan = new QPushButton(I18n::tr("iop_rescan"), sd);
    connect(rescan, &QPushButton::clicked, this, [this] {
        g_toolScan.scanned = false;   // Python モジュールを取り直す
        rebuildDetected();
    });
    drow->addWidget(rescan);
    // ツールパスの手動設定: 表で選んだツールの実行体を QFileDialog で指定し
    // QSettings ("interop/toolpath/<ツール名>") に保存する。解除ボタンで戻せる。
    m_setPath = new QPushButton(I18n::tr("iop_setpath"), sd);
    m_setPath->setToolTip(I18n::tr("iop_setpath_tip"));
    connect(m_setPath, &QPushButton::clicked, this, &InteropTab::setManualPath);
    drow->addWidget(m_setPath);
    m_clearPath = new QPushButton(I18n::tr("iop_clearpath"), sd);
    m_clearPath->setToolTip(I18n::tr("iop_clearpath_tip"));
    connect(m_clearPath, &QPushButton::clicked,
            this, &InteropTab::clearManualPath);
    drow->addWidget(m_clearPath);
    connect(m_detected, &QTableWidget::itemSelectionChanged,
            this, &InteropTab::updatePathButtons);
    drow->addStretch(1);
    sd->vbox()->addLayout(drow);
    sd->vbox()->addWidget(hintLabel(I18n::tr("iop_policy"), sd));
    v->addWidget(sd);

    // 🔗 外部ツール連携 / Tool interoperability
    auto *sb = new SectionBox(I18n::tr("iop_bridge_title"), body);
    sb->vbox()->addWidget(hintLabel(I18n::tr("iop_bridge_hint"), sb));
    auto *segRow = new QHBoxLayout();
    m_dirImport = new QPushButton(I18n::tr("iop_import"), sb);
    m_dirImport->setCheckable(true);
    m_dirImport->setChecked(true);
    m_dirExport = new QPushButton(I18n::tr("iop_export"), sb);
    m_dirExport->setCheckable(true);
    auto *dirGroup = new QButtonGroup(this);      // <Seg> 相当 (排他トグル)
    dirGroup->setExclusive(true);
    dirGroup->addButton(m_dirImport, 0);
    dirGroup->addButton(m_dirExport, 1);
    segRow->addWidget(m_dirImport);
    segRow->addWidget(m_dirExport);
    segRow->addStretch(1);
    sb->vbox()->addLayout(segRow);

    m_bridges = new QTableWidget(0, 5, sb);
    m_bridges->setHorizontalHeaderLabels({ I18n::tr("iop_h_fmt"),
                                           I18n::tr("iop_h_target"),
                                           I18n::tr("iop_h_what"),
                                           I18n::tr("iop_h_support"), "" });
    m_bridges->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_bridges->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_bridges->verticalHeader()->setVisible(false);
    m_bridges->setEditTriggers(QAbstractItemView::NoEditTriggers);
    sb->vbox()->addWidget(m_bridges);
    m_runBar = new QWidget(sb);
    auto *run = new QHBoxLayout(m_runBar);
    run->setContentsMargins(0, 0, 0, 0);
    m_runNote = new QLabel(m_runBar);
    run->addWidget(m_runNote);
    auto *stop = new QPushButton(I18n::tr("iop_py_stop"), m_runBar);
    connect(stop, &QPushButton::clicked, this, [this] {
        if (!m_script) return;
        m_scriptStopped = true;
        m_script->kill();
    });
    run->addWidget(stop);
    run->addStretch(1);
    m_runBar->setVisible(false);
    sb->vbox()->addWidget(m_runBar);
    sb->vbox()->addWidget(hintLabel(I18n::tr("iop_bridge_note"), sb));
    v->addWidget(sb);

    // 一括変換 / Batch conversion — 変換エンジン未実装のため実行は無効表示
    // (固定の "D:/exchange/inbox/" や存在しない ofdx-convert CLI は出さない)
    auto *sc = new SectionBox(I18n::tr("iop_batch_title"), body);
    auto *wrow = new QHBoxLayout();
    m_watchDir = new QLineEdit(sc);
    m_watchDir->setPlaceholderText(I18n::tr("iop_watch_ph"));
    wrow->addWidget(m_watchDir, 1);
    auto *watchBrowse = new QPushButton(I18n::tr("iop_browse"), sc);
    connect(watchBrowse, &QPushButton::clicked, this, [this] {
        const QString d = QFileDialog::getExistingDirectory(
            this, I18n::tr("iop_watch"), m_watchDir->text());
        if (!d.isEmpty()) m_watchDir->setText(d);
    });
    wrow->addWidget(watchBrowse);
    sc->form()->addRow(I18n::tr("iop_watch"), wrow);
    auto *ckAuto = new QCheckBox(I18n::tr("iop_auto_detect"), sc);
    ckAuto->setChecked(true);
    auto *ckLog = new QCheckBox(I18n::tr("iop_save_log"), sc);
    ckLog->setChecked(true);
    sc->form()->addRow(ckAuto);
    sc->form()->addRow(ckLog);
    auto *brow = new QHBoxLayout();
    auto *runBatch = new QPushButton(I18n::tr("iop_run_batch"), sc);
    runBatch->setEnabled(false);
    runBatch->setToolTip(I18n::tr("iop_notimpl"));
    brow->addWidget(runBatch);
    brow->addStretch(1);
    sc->vbox()->addLayout(brow);
    v->addWidget(sc);

    // スクリプトAPI連携 / Scripting bridges
    auto *ss = new SectionBox(I18n::tr("iop_script_title"), body);
    auto *srow = new QHBoxLayout();
    srow->addWidget(makeBadge("Python API", "acc", ss));
    srow->addWidget(makeBadge(I18n::tr("iop_bd_matlab"), "", ss));
    srow->addWidget(makeBadge(I18n::tr("iop_bd_jupyter"), "", ss));
    srow->addWidget(makeBadge("ParaView (.xdmf)", "", ss));
    srow->addStretch(1);
    ss->vbox()->addLayout(srow);
    ss->vbox()->addWidget(hintLabel(I18n::tr("iop_script_note"), ss));
    v->addWidget(ss);

    // OSS代替スタック / Free & open-source alternatives
    auto *so = new SectionBox(I18n::tr("iop_oss_title"), body);
    so->vbox()->addWidget(hintLabel(I18n::tr("iop_oss_hint"), so));
    m_oss = new QTableWidget(0, 3, so);
    m_oss->setHorizontalHeaderLabels({ I18n::tr("iop_h_commercial"),
                                       I18n::tr("iop_h_oss"),
                                       I18n::tr("iop_h_role") });
    m_oss->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_oss->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_oss->verticalHeader()->setVisible(false);
    m_oss->setEditTriggers(QAbstractItemView::NoEditTriggers);
    so->vbox()->addWidget(m_oss);
    v->addWidget(so);

    v->addStretch(1);
    setWidget(body);
    setWidgetResizable(true);
    setFrameShape(QFrame::NoFrame);

    // 列の幅が変わったら行の高さを合わせ直す。作った直後の狭い幅で決めた高さの
    // まま残ると、行が何倍にも伸びて見える
    m_fit = new QTimer(this);
    m_fit->setSingleShot(true);
    m_fit->setInterval(0);
    connect(m_fit, &QTimer::timeout, this, [this] {
        for (QTableWidget *t : { m_detected, m_bridges, m_oss }) fitRows(t);
    });
    for (QTableWidget *t : { m_detected, m_bridges, m_oss })
        connect(t->horizontalHeader(), &QHeaderView::sectionResized, this,
                [this] { m_fit->start(); });

    // ── 接続 ──
    connect(dirGroup, &QButtonGroup::idClicked, this, [this](int id) {
        m_dir = id;
        rebuildBridges();
    });
    connect(project, &Project::domainChanged, this, &InteropTab::refresh);
    connect(project, &Project::loaded, this, &InteropTab::refresh);
    refresh();
}

InteropTab::~InteropTab()
{
    // 計算中に閉じたら止める。終わりの知らせで、壊れかけの画面に触らせない
    if (!m_script) return;
    m_script->disconnect(this);
    m_script->kill();
    m_script->waitForFinished(1000);
}

void InteropTab::refresh()
{
    m_updating = true;
    rebuildDetected();
    rebuildBridges();
    rebuildOss();
    m_updating = false;
    m_fit->start();
}

void InteropTab::showEvent(QShowEvent *e)
{
    QScrollArea::showEvent(e);
    m_fit->start();
}

// 🧰 インストール済みツール検出 (mock: domain 分岐の配列)
void InteropTab::rebuildDetected()
{
    const DomainData d = dataFor(m_p->activeDomain());
    m_detected->setRowCount(0);
    m_detected->setRowCount(d.nTools);
    for (int r = 0; r < d.nTools; ++r) {
        const ToolRow &t = d.tools[r];
        m_detected->setItem(r, 0, new QTableWidgetItem(QString::fromUtf8(t.name)));
        m_detected->setItem(r, 1, badgeItem(I18n::tr(t.kindKey), kindIsFree(t.kindKey) ? "ok" : ""));
        // 検出バッジ: 手動設定パスを最優先。ツールチップに実パスを出し、
        // 設定済みなのにファイルが消えている場合はその旨も明示する。
        const QString mp = manualToolPath(t.name);
        QString where;
        const Detect how = toolDetect(t, &where);
        QTableWidgetItem *cell = badgeItem(I18n::tr(how == Detect::Manual ? "iop_found_manual"
                                                    : how == Detect::Auto ? "iop_found" : "iop_notfound"),
                                           how == Detect::NotFound ? "warn" : "ok");
        if (how == Detect::Manual)  cell->setToolTip(I18n::tr("iop_manual_at").arg(mp));
        else if (!mp.isEmpty())     cell->setToolTip(I18n::tr("iop_manual_missing").arg(mp));
        else if (!where.isEmpty())  cell->setToolTip(I18n::tr("iop_found_at").arg(where));
        m_detected->setItem(r, 2, cell);
        m_detected->setItem(r, 4, new QTableWidgetItem());
        if (!where.isEmpty()) {
            auto *go = new QPushButton(I18n::tr("iop_launch"), m_detected);
            go->setToolTip(where);
            const QString name = QString::fromUtf8(t.name);
            connect(go, &QPushButton::clicked, this, [this, where, name] {
                if (!exttool::launch(where))
                    QMessageBox::warning(this, name, I18n::tr("iop_launch_ng").arg(name));
            });
            m_detected->setCellWidget(r, 4, go);
        }
        m_detected->setItem(r, 3, mutedItem(QString::fromUtf8(t.alt)));
    }
    m_fit->start();
    updatePathButtons();    // 再構築で選択が消えるためボタン状態も追従させる
}

// 手動パス設定ボタンの有効化 (表の行選択に追従)
void InteropTab::updatePathButtons()
{
    const DomainData d = dataFor(m_p->activeDomain());
    const int r = m_detected->currentRow();
    const bool sel = (r >= 0 && r < d.nTools);
    m_setPath->setEnabled(sel);
    m_clearPath->setEnabled(sel && !manualToolPath(d.tools[r].name).isEmpty());
}

// 選択ツールの実行体を QFileDialog で指定して QSettings に保存する
void InteropTab::setManualPath()
{
    const DomainData d = dataFor(m_p->activeDomain());
    const int r = m_detected->currentRow();
    if (r < 0 || r >= d.nTools) return;
    const ToolRow &t = d.tools[r];
    const QString cur = manualToolPath(t.name);
    const QString start = cur.isEmpty() ? QString()
                                        : QFileInfo(cur).absolutePath();
    const QString f = QFileDialog::getOpenFileName(
        this, I18n::tr("iop_pick_exe").arg(QString::fromUtf8(t.name)), start);
    if (f.isEmpty()) return;    // キャンセル
    QSettings().setValue(toolPathKey(t.name), f);
    rebuildDetected();
    m_detected->setCurrentCell(r, 0);   // 再構築で消えた選択を戻す
}

// 選択ツールの手動パス指定を解除して自動検出へ戻す
void InteropTab::clearManualPath()
{
    const DomainData d = dataFor(m_p->activeDomain());
    const int r = m_detected->currentRow();
    if (r < 0 || r >= d.nTools) return;
    QSettings().remove(toolPathKey(d.tools[r].name));
    rebuildDetected();
    m_detected->setCurrentCell(r, 0);
}

// 実測・他ソルバの .sNp → 検証タブが読める参照系列 CSV。
// **読み手も書き手も既にある** (io/Touchstone) ので、ここは配線だけ。
void InteropTab::importTouchstone()
{
    const QString path = QFileDialog::getOpenFileName(
        this, I18n::tr("iop_snp_title"), QString(), I18n::tr("iop_snp_filter"));
    if (path.isEmpty()) return;

    TouchstoneData d;
    QString err;
    if (!Touchstone::read(path, &d, &err)) {
        QMessageBox::warning(this, I18n::tr("iop_snp_title"),
                             I18n::tr("iop_snp_ng").arg(err));
        return;
    }
    const QString csv = Touchstone::toCsv(d, QFileInfo(path).fileName(), &err);
    if (csv.isEmpty()) {
        QMessageBox::warning(this, I18n::tr("iop_snp_title"),
                             I18n::tr("iop_snp_ng").arg(err));
        return;
    }
    const QString outPath = tabhelp::saveTextFile(
        this, I18n::tr("iop_snp_title"),
        QFileInfo(path).completeBaseName() + QStringLiteral("_sparam.csv"),
        QStringLiteral("CSV (*.csv);;") + I18n::tr("flt_all"), csv);
    if (outPath.isEmpty()) return;     // 取り消し / 失敗

    QString msg = I18n::tr("iop_snp_ok")
        .arg(QFileInfo(path).fileName(), QString::number(d.ports),
             QString::number(d.freqHz.size()),
             QString::number(d.freqHz.first(), 'g', 6),
             QString::number(d.freqHz.last(), 'g', 6),
             QString::number(d.z0, 'g', 4), QFileInfo(outPath).fileName());
    // 第 1 列だけのファイルは、その旨を必ず言う (残りを黙って 0 にしない)
    if (d.column1Only) msg += I18n::tr("iop_snp_col1");
    QMessageBox::information(this, I18n::tr("iop_snp_title"), msg);
}

// ── 室内音響の受け渡し ──────────────────────────────────────────────────────
namespace {
QString problemText(const acexport::Text &t)
{
    using P = acexport::Problem;
    switch (t.problem) {
    case P::None:            break;
    case P::NoRoom:          return I18n::tr("iop_e_room");
    case P::BadRoom:         return I18n::tr("iop_e_badroom");
    case P::FilledRoom:      return I18n::tr("iop_e_fill");
    case P::NoSource:        return I18n::tr("iop_e_nosrc");
    case P::NoReceiver:      return I18n::tr("iop_e_norcv");
    case P::SourceOutside:   return I18n::tr("iop_e_srcout").arg(t.number);
    case P::ReceiverOutside: return I18n::tr("iop_e_rcvout").arg(t.number);
    case P::NoAbsorption:    return I18n::tr("iop_e_abs");
    case P::BadDirectivity:  return I18n::tr("iop_e_dir").arg(t.number);
    }
    return QString();
}

QString baseName(const Project &p)
{
    const QString s = QFileInfo(p.filePath()).completeBaseName();
    return s.isEmpty() ? QStringLiteral("room") : s;
}

QString startDir(const Project &p)
{
    return p.filePath().isEmpty() ? QString() : QFileInfo(p.filePath()).absolutePath() + QLatin1Char('/');
}
} // namespace

bool InteropTab::setRir(const QString &path, QString *info)
{
    const auto wav = QtAcousticAdapter::readWav(path);
    if (!wav.success() || wav.value().sampleCount() == 0) {
        if (info) *info = QString::fromStdString(wav.message());
        return false;
    }
    OperaAcousticSettings &o = m_p->operaAcoustic();
    o.enabled = true;
    o.rirPath = path;
    m_p->touch();
    emit rirAssigned(path);
    if (info) *info = I18n::tr("iop_rir_in_ok").arg(QFileInfo(path).fileName())
        .arg(wav.value().channelCount()).arg(wav.value().sampleRateHz)
        .arg(wav.value().durationSeconds(), 0, 'f', 2);
    return true;
}

void InteropTab::importRir()
{
    const QString title = I18n::tr("iop_rir_in");
    const QString path = QFileDialog::getOpenFileName(this, title, startDir(*m_p),
        I18n::tr("iop_rir_filter") + QStringLiteral(";;") + I18n::tr("flt_all"));
    if (path.isEmpty()) return;
    QString info;
    QFile f(path);
    if (f.open(QIODevice::ReadOnly) && !f.peek(4).startsWith("RIFF") && !path.endsWith(QLatin1String(".wav"), Qt::CaseInsensitive)) {
        f.close();
        const QString wav = QFileDialog::getSaveFileName(this, I18n::tr("iop_txt_save"),
            QFileInfo(path).absolutePath() + QLatin1Char('/') + QFileInfo(path).completeBaseName() + QStringLiteral(".wav"), QStringLiteral("WAV (*.wav)"));
        if (wav.isEmpty()) return;
        bool needs = false, done = setRirText(path, wav, 0.0, &info, &needs);
        if (needs) {
            bool ok = false;
            const int rate = QInputDialog::getInt(this, title, I18n::tr("iop_txt_rate"), 48000, 4000, 1000000, 1, &ok);
            if (!ok) return;
            done = setRirText(path, wav, rate, &info);
        }
        if (done) QMessageBox::information(this, title, info);
        else QMessageBox::warning(this, title, I18n::tr("iop_ng").arg(info));
        return;
    }
    if (setRir(path, &info)) QMessageBox::information(this, title, info);
    else QMessageBox::warning(this, title, I18n::tr("iop_ng").arg(info));
}

bool InteropTab::setRirText(const QString &text, const QString &wav, double rateHz, QString *info, bool *needsRate)
{
    if (needsRate) *needsRate = false;
    const irtext::Result r = irtext::load(text, rateHz);
    switch (r.error) {
    case irtext::Error::None:     break;
    case irtext::Error::Open:     *info = I18n::tr("iop_txt_e_open"); return false;
    case irtext::Error::TooLarge: *info = I18n::tr("iop_txt_e_big"); return false;
    case irtext::Error::Empty:    *info = I18n::tr("iop_txt_e_empty"); return false;
    case irtext::Error::Columns:  *info = I18n::tr("iop_txt_e_columns").arg(r.line); return false;
    case irtext::Error::Number:   *info = I18n::tr("iop_txt_e_number").arg(r.line); return false;
    case irtext::Error::Time:     *info = I18n::tr("iop_txt_e_time").arg(r.line); return false;
    case irtext::Error::Rate:     *info = I18n::tr("iop_txt_e_rate"); return false;
    case irtext::Error::NeedRate:
        if (needsRate) *needsRate = true;
        *info = I18n::tr("iop_txt_rate");
        return false;
    }
    const auto done = QtAcousticAdapter::writeWav(wav, r.ir, acoustics::WavSampleFormat::Float32);
    if (!done.success()) { *info = QString::fromStdString(done.message()); return false; }
    if (!setRir(wav, info)) return false;
    *info += QLatin1Char('\n');
    if (r.timed) *info += I18n::tr(r.seconds ? "iop_txt_s" : "iop_txt_ms");
    *info += I18n::tr("iop_txt_level");
    return true;
}

bool InteropTab::saveRirText(const QString &path, QString *why)
{
    const auto wav = QtAcousticAdapter::readWav(m_p->operaAcoustic().rirPath);
    if (!wav.success()) { *why = QString::fromStdString(wav.message()); return false; }
    QFile f(path);
    const QByteArray text = irtext::write(wav.value());
    if (f.open(QIODevice::WriteOnly) && f.write(text) == text.size() && f.flush()) return true;
    *why = f.errorString();
    return false;
}

void InteropTab::exportRirText()
{
    const QString title = I18n::tr("iop_rir_out"), rir = m_p->operaAcoustic().rirPath;
    if (rir.isEmpty()) { QMessageBox::information(this, title, I18n::tr("iop_rir_out_none")); return; }
    const QString path = QFileDialog::getSaveFileName(this, title,
        startDir(*m_p) + QFileInfo(rir).completeBaseName() + QStringLiteral("_ir.txt"), QStringLiteral("Text (*.txt)"));
    if (path.isEmpty()) return;
    QString why;
    if (!saveRirText(path, &why)) QMessageBox::warning(this, title, I18n::tr("iop_ng").arg(why));
}

void InteropTab::importHead()
{
    const QString file = SpatialRirPanel::askHead(this, m_p->acoustic().imageSource.hrtf);
    if (file.isEmpty()) return;
    m_p->acoustic().imageSource.hrtf = file;
    m_p->touch();
    emit navigateRequested(QStringLiteral("acoustic"));
}

bool InteropTab::saveRir(const QString &path, QString *why)
{
    const auto wav = QtAcousticAdapter::readWav(m_p->operaAcoustic().rirPath);
    if (!wav.success()) { *why = QString::fromStdString(wav.message()); return false; }
    const auto done = QtAcousticAdapter::writeWav(path, wav.value(), acoustics::WavSampleFormat::Float32);
    if (!done.success()) *why = QString::fromStdString(done.message());
    return done.success();
}

void InteropTab::exportRir()
{
    const QString title = I18n::tr("iop_rir_out"), rir = m_p->operaAcoustic().rirPath;
    if (rir.isEmpty()) { QMessageBox::information(this, title, I18n::tr("iop_rir_out_none")); return; }
    const QString path = QFileDialog::getSaveFileName(this, title,
        startDir(*m_p) + QFileInfo(rir).completeBaseName() + QStringLiteral("_ir.wav"), QStringLiteral("WAV (*.wav)"));
    if (path.isEmpty()) return;
    QString why;
    if (!saveRir(path, &why)) QMessageBox::warning(this, title, I18n::tr("iop_ng").arg(why));
}

void InteropTab::exportRoom()
{
    const QString title = I18n::tr("iop_room_out");
    const acexport::Text t = acexport::roomObj(*m_p);
    if (t.problem != acexport::Problem::None) {
        QMessageBox::warning(this, title, I18n::tr("iop_ng").arg(problemText(t)));
        return;
    }
    const QString path = tabhelp::saveTextFile(this, title, baseName(*m_p) + QStringLiteral("_room.obj"),
                                               QStringLiteral("Wavefront OBJ (*.obj)"), t.text);
    if (path.isEmpty()) return;
    const QString note = I18n::tr("iop_room_out_ok").arg(QFileInfo(path).fileName()).arg(t.objects);
    QString blender;
    for (const ToolRow &tool : kAcTools)
        if (qstrcmp(tool.name, "Blender") == 0) toolDetect(tool, &blender);
    if (blender.isEmpty()) { QMessageBox::information(this, title, note); return; }
    if (QMessageBox::question(this, title, note + I18n::tr("iop_room_out_open")) != QMessageBox::Yes) return;
    if (!exttool::launch(blender, exttool::blenderOpenObj(path)))
        QMessageBox::warning(this, title, I18n::tr("iop_launch_ng").arg(QStringLiteral("Blender")));
}

void InteropTab::exportPyroom()
{
    const QString title = I18n::tr("iop_py_out");
    if (m_script) return;                       // 計算中
    const acexport::Text t = acexport::pyroomScript(*m_p);
    if (t.problem != acexport::Problem::None) {
        QMessageBox::warning(this, title, I18n::tr("iop_ng").arg(problemText(t)));
        return;
    }
    const QString path = tabhelp::saveTextFile(this, title, baseName(*m_p) + QStringLiteral("_pyroom.py"),
                                               QStringLiteral("Python (*.py)"), t.text);
    if (path.isEmpty()) return;
    const QString note = I18n::tr("iop_py_out_ok").arg(QFileInfo(path).fileName()).arg(t.objects).arg(t.omitted);
    if (!g_toolScan.pymods.contains(QStringLiteral("pyroomacoustics"))) {
        QMessageBox::information(this, title, note);
        return;
    }
    if (QMessageBox::question(this, title, note + I18n::tr("iop_py_run")) == QMessageBox::Yes)
        runScript(path);
}

void InteropTab::runScript(const QString &path)
{
    const QString title = I18n::tr("iop_py_out");
    m_script = new QProcess(this);
    m_script->setProcessChannelMode(QProcess::MergedChannels);
    m_script->setWorkingDirectory(QFileInfo(path).absolutePath());
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("PYTHONIOENCODING"), QStringLiteral("utf-8"));
    m_script->setProcessEnvironment(env);
    m_runNote->setText(I18n::tr("iop_py_busy"));
    m_runBar->setVisible(true);
    const auto end = [this, title, path](bool ok) {
        if (!m_script) return;
        const QString log = QString::fromUtf8(m_script->readAllStandardOutput()).trimmed();
        const bool stopped = m_scriptStopped;
        const QString why = log.isEmpty() ? m_script->errorString() : log.right(1500);
        m_script->deleteLater();
        m_script = nullptr;
        m_scriptStopped = false;
        m_runBar->setVisible(false);
        if (stopped) return;
        const QFileInfo fi(path);
        const QString wav = fi.absolutePath() + QLatin1Char('/') + fi.completeBaseName() + QStringLiteral("_R1.wav");
        if (!ok || !QFileInfo::exists(wav)) {
            QMessageBox::warning(this, title, I18n::tr("iop_py_ng").arg(why));
            return;
        }
        if (QMessageBox::question(this, title, I18n::tr("iop_py_done").arg(why)) != QMessageBox::Yes) return;
        QString info;
        if (!setRir(wav, &info)) QMessageBox::warning(this, title, I18n::tr("iop_ng").arg(info));
    };
    connect(m_script, &QProcess::finished, this,
            [end](int code, QProcess::ExitStatus s) { end(code == 0 && s == QProcess::NormalExit); });
    connect(m_script, &QProcess::errorOccurred, this,
            [end](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) end(false); });
    m_script->start(exttool::python(), { path });
}

// 🔗 インポート / エクスポート形式 (dir トグルで rows を差し替え)
void InteropTab::rebuildBridges()
{
    const DomainData d = dataFor(m_p->activeDomain());
    const BridgeRow *rows = (m_dir == 0) ? d.imports : d.exports;
    const int n           = (m_dir == 0) ? d.nImp : d.nExp;
    const QString btn = I18n::tr(m_dir == 0 ? "iop_do_import" : "iop_do_export");

    m_bridges->setRowCount(0);
    m_bridges->setRowCount(n);
    for (int r = 0; r < n; ++r) {
        m_bridges->setItem(r, 0, monoItem(QString::fromUtf8(rows[r].fmt)));
        m_bridges->setItem(r, 1, new QTableWidgetItem(QString::fromUtf8(rows[r].tool)));
        m_bridges->setItem(r, 2, new QTableWidgetItem(QString::fromUtf8(rows[r].what)));
        const BridgeAction act = rows[r].action;
        const bool go = act == BridgeAction::GoGeometry || act == BridgeAction::GoAcoustic || act == BridgeAction::GoSofa;
        const bool other = go || (rows[r].why && qstrncmp(rows[r].why, "iop_why_elsewhere", 17) == 0);
        m_bridges->setItem(r, 3, other ? badgeItem(I18n::tr("iop_sup_other"), "acc")
                               : act != BridgeAction::None ? badgeItem(I18n::tr("iop_sup_ok"), "ok")
                                                           : badgeItem(I18n::tr("iop_sup_none"), "warn"));
        m_bridges->setItem(r, 4, new QTableWidgetItem());
        auto *doBtn = new QPushButton(go ? I18n::tr("iop_go") : btn, m_bridges);
        const auto wire = [this, doBtn](const char *tip, void (InteropTab::*slot)()) {
            doBtn->setToolTip(I18n::tr(tip));
            connect(doBtn, &QPushButton::clicked, this, slot);
        };
        const auto open = [this, doBtn](const char *tip, const char *key) {
            doBtn->setToolTip(I18n::tr(tip));
            connect(doBtn, &QPushButton::clicked, this,
                    [this, key] { emit navigateRequested(QString::fromLatin1(key)); });
        };
        switch (act) {
        case BridgeAction::TouchstoneImport: wire("iop_snp_tip", &InteropTab::importTouchstone); break;
        case BridgeAction::RirImport:    wire("iop_rir_in_tip", &InteropTab::importRir); break;
        case BridgeAction::HeadImport:   wire("srir_h_tip", &InteropTab::importHead); break;
        case BridgeAction::RirExport:    wire("iop_rir_out_tip", &InteropTab::exportRir); break;
        case BridgeAction::RirText:      wire("iop_txt_out_tip", &InteropTab::exportRirText); break;
        case BridgeAction::RoomExport:   wire("iop_room_out_tip", &InteropTab::exportRoom); break;
        case BridgeAction::PyroomExport: wire("iop_py_out_tip", &InteropTab::exportPyroom); break;
        case BridgeAction::GoGeometry:   open("iop_go_geometry", "geometry"); break;
        case BridgeAction::GoAcoustic:   open("iop_go_acoustic", "acoustic"); break;
        case BridgeAction::GoSofa:       open("iop_go_sofa", "acoustic"); break;
        case BridgeAction::None:
            // 実処理は未実装 — 無効化して明示する (絶対規則 5)。
            // 理由は行ごとに違うので、指定があればそれを使う
            ofd::tabhelp::markNotImplemented(
                doBtn, I18n::tr(rows[r].why ? rows[r].why
                                            : tabhelp::notimpl::kParser));
            break;
        }
        m_bridges->setCellWidget(r, 4, doBtn);
    }
    m_fit->start();
}

// OSS代替スタック (mock: domain 分岐の配列)
void InteropTab::rebuildOss()
{
    const DomainData d = dataFor(m_p->activeDomain());
    m_oss->setRowCount(0);
    m_oss->setRowCount(d.nOss);
    for (int r = 0; r < d.nOss; ++r) {
        m_oss->setItem(r, 0,
            new QTableWidgetItem(QString::fromUtf8(d.oss[r].commercial)));
        m_oss->setItem(r, 1, mutedItem(QString::fromUtf8(d.oss[r].oss)));
        m_oss->setItem(r, 2, mutedItem(QString::fromUtf8(d.oss[r].role)));
    }
    m_fit->start();
}
