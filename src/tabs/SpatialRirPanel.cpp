// SpatialRirPanel.cpp — 鏡像法の多チャネル RIR
#include "SpatialRirPanel.h"
#include "Worker.h"
#include "../acoustics/qt/QtAcousticAdapter.h"

#include "../I18n.h"
#include "../acoustics/io/WavWriter.h"
#include "../core/Project.h"
#include "../io/H5Reader.h"
#include "../kernel/SpatialRirJob.h"
#include "../widgets/MiniPlot.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QDateTime>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QThread>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace {
const bool s_i18n = [] {
    using ofd::I18n;
    I18n::reg("srir_hint",
        "直方体の室の反射を、音の来る向きを保ったまま計算します。外部ソルバーは使いません。"
        "室はソルバ領域、音源は波源、受音点は観測点、壁の吸音率は下の表の値です。",
        "Computes the reflections of a box-shaped room and keeps the direction each one comes from. No "
        "external solver is used. The room is the solver region, the sources are the feeds, the receivers are the "
        "observation points and the wall absorption comes from the table below.");
    I18n::reg("srir_probe", "受音点", "Receiver");
    I18n::reg("srir_none", "(観測点がありません)", "(no observation point)");
    I18n::reg("srir_format", "出力", "Output");
    I18n::reg("srir_f_mono", "モノラル", "Mono");
    I18n::reg("srir_f_bin", "両耳 (ヘッドホン、2ch)", "Binaural (headphones, 2ch)");
    I18n::reg("srir_f_amb", "Ambisonics %1 次 (AmbiX、%2ch)", "Ambisonics order %1 (AmbiX, %2ch)");
    I18n::reg("srir_format_tip",
        "両耳は、下の「頭」で計算します。初めは半径 8.75 cm の剛な球です。球では、左右の時間差と音の大きさの差は入りますが、耳介が"
        "無いので、上下と前後は聞き分けにくくなります。受音点は頭の中心です。2.5 m までの音源は、距離による左右の差の変化も"
        "入ります (耳元の音など)。その場合は「1 番目の音源を向く」を外して、正面を決めてください。\n"
        "Ambisonics はチャネルの順が ACN、規格化が SN3D (AmbiX) です。\n"
        "5.1ch と 22.2ch は、隣り合うスピーカーで挟んで鳴らします (VBAP)。LFE は無音です。",
        "Binaural uses the head chosen below, at first a rigid sphere of 8.75 cm radius. The sphere gives the time and level differences "
        "between the ears, but without the outer ear up/down and front/back are hard to tell apart. The receiver is the centre of the head. "
        "For sources up to 2.5 m the change of the difference between the ears with distance is included (whispering, for example); "
        "then clear \"towards the first source\" and set the facing yourself.\n"
        "Ambisonics uses ACN channel order and SN3D normalisation (AmbiX).\n"
        "5.1 and 22.2 pan between neighbouring loudspeakers (VBAP). The LFE channels are silent.");
    I18n::reg("srir_head", "頭 (両耳と IACC)", "Head (binaural and IACC)");
    I18n::reg("srir_h_sphere", "剛な球 (計算)", "Rigid sphere (computed)");
    I18n::reg("srir_h_pick", "測定した頭 (SOFA ファイル…)", "Measured head (SOFA file…)");
    I18n::reg("srir_h_file", "測定した頭: %1", "Measured head: %1");
    I18n::reg("srir_h_tip",
        "ダミーヘッドや人の耳で測った応答 (HRTF) を SOFA ファイルから読みます。種類は SimpleFreeFieldHRIR だけです。測った向きの"
        "間は、まわりの 3 点から補間します。大きさは剛な球の頭にそろえるので、頭を替えても音の大きさは大きく変わりません。\n"
        "データは同梱していません。配布元の利用条件を確かめてください。",
        "Reads responses measured on a dummy head or a person (HRTF) from a SOFA file of the SimpleFreeFieldHRIR kind. "
        "Between the measured directions it interpolates from the three around. The level is matched to the rigid sphere, so "
        "changing the head hardly changes the loudness.\nNo data is bundled. Check the terms of the source you use.");
    I18n::reg("srir_h_used", "測定した頭を使いました (%1 方向)。", "Used the measured head (%1 directions).");
    I18n::reg("srir_h_gap", "⚠ 測定の無い向きがあります (最も近い測定まで最大 %1°)。その向きの音は、離れた測定値から補っています。",
              "⚠ Some directions were not measured (up to %1° from the nearest one). Sound from there is filled in from distant data.");
    I18n::reg("srir_h_skip", "音源の距離が何通りもあるファイルです。使わなかった測定が %1 件あります (2.5 m より近くで測った、4 方向以上あるものと、最も遠い距離の測定だけを使います)。",
              "The file has several source distances. %1 measurements were not used. Only distances below 2.5 m with at least 4 directions, "
              "and the farthest distance, are used.");
    I18n::reg("srir_h_near", "近くで測った応答も使いました (%1 通りの距離、最も近いもので %2 cm)。その間の距離は、両側の測定から補間します。",
              "Responses measured close to the head were used too (%1 distances, the nearest at %2 cm). Distances in between are interpolated.");
    I18n::reg("srir_h_e1", "このビルドは SOFA (HDF5) を読めません。", "This build cannot read SOFA (HDF5).");
    I18n::reg("srir_h_e2", "SOFA ファイルを開けません。場所を確かめてください。", "Cannot open the SOFA file. Check where it is.");
    I18n::reg("srir_h_e3", "SOFA ファイルではありません。", "This is not a SOFA file.");
    I18n::reg("srir_h_e4", "この SOFA は、使える種類 (SimpleFreeFieldHRIR の時間応答) ではありません。",
              "This SOFA file is not of the supported kind (time responses in SimpleFreeFieldHRIR).");
    I18n::reg("srir_h_e5", "SOFA の中の並び (向き・耳・サンプリング周波数) を読み取れません。",
              "The layout of the SOFA file (directions, ears, sampling rate) cannot be read.");
    I18n::reg("srir_h_e6", "SOFA ファイルが大きすぎます。", "The SOFA file is too large.");
    I18n::reg("srir_h_e7", "SOFA の応答を使えません (無音や数でない値がある、向きが 4 つより少ない、大きすぎる、など)。",
              "The responses in the SOFA file cannot be used (silent or invalid values, fewer than 4 directions, too large, and so on).");
    I18n::reg("srir_n_iacc_m", "500 Hz〜2 kHz の平均。選んだ SOFA の頭で計算", "mean of 500 Hz to 2 kHz, with the head of the chosen SOFA file");
    I18n::reg("srir_order", "反射の回数の上限", "Highest reflection order");
    I18n::reg("srir_no_limit", "なし", "no limit");
    I18n::reg("srir_duration", "長さ", "Length");
    I18n::reg("srir_auto", "自動 (残響時間から)", "automatic (from the reverberation time)");
    I18n::reg("srir_scatter", "壁の散乱係数", "Wall scattering");
    I18n::reg("srir_scatter_tip",
        "壁で向きがばらける割合です。0 なら鏡面反射だけになり、吸音の少ない壁の間を往復する音が長く残ります。"
        "平らな壁で 0.05〜0.1、椅子や凹凸のある面で 0.3〜0.7 が目安です。音響ソルバ連携タブの「散乱係数」と同じ値で、"
        "「残響計算」タブの「面への割当」で散乱係数を選んだ面には、そちらを使います。",
        "The share of the sound that the walls send off in other directions. With 0 only specular reflections remain, and "
        "sound going back and forth between reflective walls lasts long. Typical values are 0.05 to 0.1 for flat walls "
        "and 0.3 to 0.7 for seats and uneven surfaces. This is the scattering value of the Acoustic Solver tab. "
        "Surfaces with a value of their own (Surface assignment, on the Reverberation tab) use that one.");
    I18n::reg("srir_scatter_bands", "帯域別の値がファイルにあります。ここでは変えられません。",
              "The file holds one value per band; it cannot be edited here.");
    I18n::reg("srir_front", "正面", "Facing");
    I18n::reg("srir_face", "1 番目の音源を向く", "towards the first source");
    I18n::reg("srir_facing_tip", "+x の向きを 0° として、上から見て反時計回り", "0° is +x, counter-clockwise seen from above");
    I18n::reg("srir_run", "RIR を計算", "Compute the RIR");
    I18n::reg("srir_stop", "中止", "Stop");
    I18n::reg("srir_save", "WAV に保存…", "Save WAV…");
    I18n::reg("srir_use", "保存して可聴化・RIR 分析に使う…", "Save and use for auralization and RIR analysis…");
    I18n::reg("srir_sofa", "SOFA に保存…", "Save SOFA…");
    I18n::reg("srir_sofa_tip",
        "音源と受音点の全部の組を計算し、1 つの SOFA ファイル (室の応答の規約 SingleRoomSRIR) に書きます。"
        "音源は足し合わせません (「複数音源」が切なら 1 番目だけ)。Ambisonics の並びは ACN、規格化は SN3D です。",
        "Computes every pair of source and receiver and writes them to one SOFA file (the SingleRoomSRIR convention for "
        "room responses). Sources are not added up (only the first one when multiple sources are off). Ambisonics is in "
        "ACN order with SN3D normalisation.");
    I18n::reg("srir_sofa_speakers", "5.1ch と 22.2ch はスピーカーへの信号で、受音の応答ではないため、SOFA には書けません。",
              "5.1ch and 22.2ch are loudspeaker signals, not responses at a receiver, so they cannot be written as SOFA.");
    I18n::reg("srir_sofa_nohdf5", "この実行ファイルは HDF5 なしで作られているので、SOFA を書けません。",
              "This build has no HDF5, so it cannot write SOFA.");
    I18n::reg("srir_sofa_done", "保存しました: %1\n音源 %2 × 受音点 %3 の %4 通り、%5ch、長さ %6 s。",
              "Saved: %1\n%2 source(s) x %3 receiver(s) = %4 responses, %5 channels, %6 s long.");
    I18n::reg("srir_sofa_large", "音源と受音点の組が多すぎて書けません。受音点を減らすか、長さを短くしてください。",
              "Too many pairs of source and receiver to write. Use fewer receivers or a shorter duration.");
    I18n::reg("srir_sofa_at", "受音点 #%1: ", "Receiver #%1: ");
    I18n::reg("srir_idle", "まだ計算していません。", "Not computed yet.");
    I18n::reg("srir_running", "計算中… %1 %", "Computing… %1 %");
    I18n::reg("srir_done", "%1 本の経路 (反射は最大 %2 回)、長さ %3 s、%4ch。",
              "%1 paths (up to %2 reflections), %3 s long, %4 channels.");
    I18n::reg("srir_saved", "保存しました: %1", "Saved: %1");
    I18n::reg("srir_used", " 可聴化と RIR 分析の RIR に設定しました。", " It is now the RIR for auralization and RIR analysis.");
    I18n::reg("srir_w_short", "⚠ 計算量の上限のため、残響の途中 (%1 s) で終わっています。",
              "⚠ Cut off at %1 s, before the reverberation ended, to limit the amount of computation.");
    I18n::reg("srir_w_objects",
        "⚠ 室内の物 %1 個は計算に入っていません。物による反射・遮蔽が要るときは外部の音響ソルバーを使ってください。",
        "⚠ The %1 object(s) in the room are not included. Use the external acoustic solvers when their reflections or "
        "shadowing matter.");
    I18n::reg("srir_e_mesh", "ソルバ領域 (メッシュ) の範囲が正しくありません。", "The solver region (mesh) is not valid.");
    I18n::reg("srir_e_nosource", "音源がありません。波源タブで点音源を追加してください。",
              "There is no source. Add a point source on the Sources tab.");
    I18n::reg("srir_e_norecv", "受音点がありません。波源タブの「観測点」に追加してください。",
              "There is no receiver. Add an observation point on the Sources tab.");
    I18n::reg("srir_e_srcout", "音源 #%1 が室の外にあります。", "Source #%1 is outside the room.");
    I18n::reg("srir_e_rcvout", "受音点 #%1 が室の外にあります。", "Receiver #%1 is outside the room.");
    I18n::reg("srir_e_box", "この計算は直方体の室だけに使えます。「室の一部」に指定した形状があるので計算しません。",
              "This works only for box-shaped rooms. The project marks geometry as part of the room, so nothing was computed.");
    I18n::reg("srir_e_abs", "吸音表に使える行がありません (有効で、面積が 0 より大きい行)。",
              "The absorption table has no usable row (enabled, with an area above 0).");
    I18n::reg("srir_e_dir", "音源 #%1 の指向性か向きが正しくありません。音響ソルバ連携タブの feed 表で直してください。",
              "The directivity or aim of source #%1 is not valid. Fix it in the feed table of the Acoustic Solver tab.");
    I18n::reg("srir_e_inhead",
              "音源 #%1 が頭の中にあります。受音点は頭の中心 (両耳の中央) です。中心から 9.2 cm より離してください。",
              "Source #%1 is inside the head. The receiver is the centre of the head, between the ears. Keep the source more than "
              "9.2 cm away from it.");
    I18n::reg("srir_w_near",
        "音源が頭の中心から %1 cm にあるので、近い音源の式で計算しました (近いほど左右の差が大きくなります)。"
        "耳介に触れる音や、耳のすぐそばでの耳介の細かい影響は再現できません。",
        "A source is %1 cm from the centre of the head, so the formula for near sources was used (the closer, the larger the difference "
        "between the ears). Sounds touching the outer ear, and its fine effects at very short range, are not reproduced.");
    I18n::reg("srir_w_near_m", "測定の距離 (%1 m) との差は、剛な球での比を掛けて補っています。",
              "The difference from the measuring distance (%1 m) is made up with the ratio for a rigid sphere.");
    I18n::reg("srir_e_input", "計算できない設定です。", "These settings cannot be computed.");
    I18n::reg("srir_e_cancel", "中止しました。", "Stopped.");
    I18n::reg("srir_e_failed", "計算できませんでした (メモリ不足の可能性があります)。", "The calculation failed (possibly out of memory).");
    I18n::reg("srir_e_write", "保存できません: %1", "Cannot save: %1");
    I18n::reg("srir_c_item", "指標", "Quantity");
    I18n::reg("srir_c_value", "値", "Value");
    I18n::reg("srir_c_note", "求め方", "How");
    I18n::reg("srir_m_t30", "残響時間 T30", "Reverberation time T30");
    I18n::reg("srir_m_edt", "初期残響時間 EDT", "Early decay time EDT");
    I18n::reg("srir_m_c80", "明瞭度 C80", "Clarity C80");
    I18n::reg("srir_m_d50", "明瞭さ D50", "Definition D50");
    I18n::reg("srir_m_g", "音の強さ G", "Strength G");
    I18n::reg("srir_m_lf", "側方エネルギー比 LF", "Lateral energy fraction LF");
    I18n::reg("srir_m_lfc", "側方エネルギー比 LFC", "Lateral energy fraction LFC");
    I18n::reg("srir_m_iacce", "両耳間相関 IACC_E (0〜80 ms)", "Interaural correlation IACC_E (0-80 ms)");
    I18n::reg("srir_m_iaccl", "両耳間相関 IACC_L (80 ms 以降)", "Interaural correlation IACC_L (after 80 ms)");
    I18n::reg("srir_m_bqi", "BQI = 1 − IACC_E", "BQI = 1 - IACC_E");
    I18n::reg("srir_n_mid", "500 Hz と 1 kHz の平均", "mean of 500 Hz and 1 kHz");
    I18n::reg("srir_n_t30", "500 Hz と 1 kHz の平均。Eyring の式では %1 s。散乱係数が小さいと、式より長くなることがあります",
              "mean of 500 Hz and 1 kHz. Eyring's formula gives %1 s; with little scattering it can be longer");
    I18n::reg("srir_n_g", "500 Hz と 1 kHz の平均。ゲイン 1 の無指向の音源 1 台が 10 m に作る音が 0 dB",
              "mean of 500 Hz and 1 kHz. 0 dB is one omnidirectional source of gain 1 at 10 m in free field");
    I18n::reg("srir_n_low", "125 Hz〜1 kHz の平均。音源と受音点が室の中心線の上にあると、左右の反射が打ち消し合って 0 になります",
              "mean of 125 Hz to 1 kHz. It is 0 with source and receiver on the centre line of the room, where left and right cancel");
    I18n::reg("srir_n_iacc", "500 Hz〜2 kHz の平均。剛な球の頭で計算 (ダミーヘッドの測定値とは一致しません)",
              "mean of 500 Hz to 2 kHz, with a rigid-sphere head (differs from dummy-head measurements)");
    I18n::reg("srir_x", "時刻 [ms]", "Time [ms]");
    I18n::reg("srir_y", "レベル [dB]", "Level [dB]");
    I18n::reg("srir_note",
        "散乱した音は、向きと時刻を乱数でばらつかせた近似です (実際の凹凸の形は見ません)。含まれないもの: 回折、室内の物。低い周波数では、壁の吸音がある室の共鳴は正しく出ません。4 kHz より"
        "上の吸音率は 4 kHz の値を使います。",
        "Scattered sound is approximated by random directions and times; the shape of the surfaces is not used. "
        "Not included: diffraction and objects in the room. At low frequencies the resonances of a "
        "room with absorbing walls are not reproduced. Above 4 kHz the 4 kHz absorption is used.");
    return true;
}();

QString num(double v, int digits) { return QString::number(v, 'f', digits); }

// 計算の入力を文字列にする。変わったら結果は古い
QString inputKey(const ofd::SpatialRirJob &j)
{
    QString k = ofd::spatialInputKey(j.room, j.sources);
    const auto add = [&k](double v) { k += QString::number(v, 'g', 17) + QLatin1Char(' '); };
    for (double v : j.receiver) add(v);
    add(j.objects);
    add(int(j.config.format)); add(j.config.maxOrder); add(j.config.durationSeconds); add(j.config.facing_deg);
    add(j.config.sampleRateHz);
    return k + ofd::SpatialRirPanel::headKey(j.head.file);
}

} // namespace

namespace ofd {

QStringList SpatialRirPanel::formatNames()
{
    return { I18n::tr("srir_f_mono"), I18n::tr("srir_f_bin"), I18n::tr("srir_f_amb").arg(1).arg(4),
             I18n::tr("srir_f_amb").arg(2).arg(9), I18n::tr("srir_f_amb").arg(3).arg(16),
             QStringLiteral("5.1ch"), QStringLiteral("22.2ch") };
}

QString SpatialRirPanel::statusText(SpatialRirStatus s, int number)
{
    switch (s) {
    case SpatialRirStatus::Ok:              return QString();
    case SpatialRirStatus::NoMesh:          return I18n::tr("srir_e_mesh");
    case SpatialRirStatus::NoSource:        return I18n::tr("srir_e_nosource");
    case SpatialRirStatus::NoReceiver:      return I18n::tr("srir_e_norecv");
    case SpatialRirStatus::SourceOutside:   return I18n::tr("srir_e_srcout").arg(number);
    case SpatialRirStatus::ReceiverOutside: return I18n::tr("srir_e_rcvout").arg(number);
    case SpatialRirStatus::NotBox:          return I18n::tr("srir_e_box");
    case SpatialRirStatus::NoAbsorption:    return I18n::tr("srir_e_abs");
    case SpatialRirStatus::BadDirectivity:  return I18n::tr("srir_e_dir").arg(number);
    case SpatialRirStatus::BadInput:        return I18n::tr("srir_e_input");
    case SpatialRirStatus::BadHead:         return I18n::tr(("srir_h_e" + std::to_string(qBound(1, number, 7))).c_str());
    case SpatialRirStatus::SourceInHead:    return I18n::tr("srir_e_inhead").arg(number);
    case SpatialRirStatus::Cancelled:       return I18n::tr("srir_e_cancel");
    case SpatialRirStatus::Failed:          return I18n::tr("srir_e_failed");
    }
    return QString();
}

QString SpatialRirPanel::warnings(const SpatialRirResult &r)
{
    QStringList w;
    if (r.rir.shortened) w << I18n::tr("srir_w_short").arg(num(r.rir.rir.durationSeconds(), 2));
    if (r.job.objects > 0) w << I18n::tr("srir_w_objects").arg(r.job.objects);
    w << headNotes(r.job.head);
    if (r.job.config.format == acoustics::SpatialFormat::Binaural && r.rir.nearestMeters < 1.0) {
        w << I18n::tr("srir_w_near").arg(num(100.0 * r.rir.nearestMeters, 1));
        if (r.job.head.distance_m > 0.0) w << I18n::tr("srir_w_near_m").arg(num(r.job.head.distance_m, 2));
    }
    return w.join(QLatin1Char('\n'));
}

QString SpatialRirPanel::askHead(QWidget *parent, const QString &now)
{
    return QFileDialog::getOpenFileName(parent, I18n::tr("srir_h_pick"), now, QStringLiteral("SOFA (*.sofa)"));
}

QString SpatialRirPanel::headKey(const QString &file)
{
    return file.isEmpty() ? file : file + QString::number(QFileInfo(file).lastModified().toMSecsSinceEpoch());
}

QStringList SpatialRirPanel::headNotes(const HeadChoice &h)
{
    QStringList w;
    if (h.directions == 0) return w;
    w << I18n::tr("srir_h_used").arg(h.directions);
    if (h.rings > 0) w << I18n::tr("srir_h_near").arg(h.rings).arg(num(100.0 * h.nearest_m, 0));
    if (h.skipped > 0) w << I18n::tr("srir_h_skip").arg(h.skipped);
    if (h.gap_deg > 20.0) w << I18n::tr("srir_h_gap").arg(num(h.gap_deg, 0));
    return w;
}

QComboBox *SpatialRirPanel::headBox(Project *project, QWidget *parent)
{
    auto *box = new QComboBox(parent);
    box->addItems({ I18n::tr("srir_h_sphere"), I18n::tr("srir_h_pick") });
    box->setToolTip(I18n::tr("srir_h_tip"));
    const auto show = [box, project] {
        const QString &file = project->acoustic().imageSource.hrtf;
        box->setItemText(1, file.isEmpty() ? I18n::tr("srir_h_pick") : I18n::tr("srir_h_file").arg(QFileInfo(file).fileName()));
        box->setCurrentIndex(file.isEmpty() ? 0 : 1);
    };
    // 2 番目をもう一度選ぶと、別のファイルに替えられる
    connect(box, &QComboBox::activated, box, [box, project, show](int i) {
        const QString file = i == 1 ? askHead(box, project->acoustic().imageSource.hrtf) : QString();
        if (i == 0 || !file.isEmpty()) {
            project->acoustic().imageSource.hrtf = file;
            project->touch();
        }
        show();
    });
    connect(project, &Project::changed, box, show);
    connect(project, &Project::loaded, box, show);
    show();
    return box;
}

SpatialRirPanel::SpatialRirPanel(Project *project, QWidget *parent)
    : QWidget(parent), m_p(project)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    const auto text = [this, v](const QString &s) {
        auto *l = new QLabel(s, this);
        l->setWordWrap(true);
        v->addWidget(l);
        return l;
    };
    text(I18n::tr("srir_hint"));
    auto *form = new QFormLayout();
    form->setHorizontalSpacing(8);
    form->setVerticalSpacing(4);
    v->addLayout(form);
    m_probe = new QComboBox(this);
    m_probe->setObjectName(QStringLiteral("spatialProbe"));
    form->addRow(I18n::tr("srir_probe"), m_probe);
    m_format = new QComboBox(this);
    m_format->setObjectName(QStringLiteral("spatialFormat"));
    m_format->addItems(formatNames());
    m_format->setToolTip(I18n::tr("srir_format_tip"));
    form->addRow(I18n::tr("srir_format"), m_format);
    QComboBox *head = headBox(m_p, this);
    head->setObjectName(QStringLiteral("spatialHead"));
    form->addRow(I18n::tr("srir_head"), head);
    m_face = new QCheckBox(I18n::tr("srir_face"), this);
    m_facing = new QDoubleSpinBox(this);
    m_facing->setRange(-360.0, 360.0);
    m_facing->setSuffix(QStringLiteral("°"));
    m_facing->setToolTip(I18n::tr("srir_facing_tip"));
    auto *front = new QHBoxLayout();
    front->addWidget(m_face);
    front->addWidget(m_facing);
    front->addStretch(1);
    form->addRow(I18n::tr("srir_front"), front);
    m_scatter = new QDoubleSpinBox(this);
    m_scatter->setObjectName(QStringLiteral("spatialScatter"));
    m_scatter->setRange(0.0, 1.0);
    m_scatter->setDecimals(3);
    m_scatter->setSingleStep(0.05);
    form->addRow(I18n::tr("srir_scatter"), m_scatter);
    m_order = new QSpinBox(this);
    m_order->setObjectName(QStringLiteral("spatialOrder"));
    m_order->setRange(0, 1000);
    m_order->setSpecialValueText(I18n::tr("srir_no_limit"));
    form->addRow(I18n::tr("srir_order"), m_order);
    m_duration = new QDoubleSpinBox(this);
    m_duration->setRange(0.0, 10.0);
    m_duration->setSingleStep(0.1);
    m_duration->setSuffix(QStringLiteral(" s"));
    m_duration->setSpecialValueText(I18n::tr("srir_auto"));
    form->addRow(I18n::tr("srir_duration"), m_duration);

    auto *row = new QHBoxLayout();
    m_run = new QPushButton(I18n::tr("srir_run"), this);
    m_run->setObjectName(QStringLiteral("spatialRun"));
    m_save = new QPushButton(I18n::tr("srir_save"), this);
    m_use = new QPushButton(I18n::tr("srir_use"), this);
    m_sofa = new QPushButton(I18n::tr("srir_sofa"), this);
    m_sofa->setObjectName(QStringLiteral("spatialSofa"));
    for (QPushButton *b : { m_run, m_use, m_save, m_sofa }) row->addWidget(b);
    row->addStretch(1);
    v->addLayout(row);
    m_status = text(I18n::tr("srir_idle"));
    m_status->setObjectName(QStringLiteral("spatialStatus"));
    m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);

    m_out = new QWidget(this);
    auto *out = new QVBoxLayout(m_out);
    out->setContentsMargins(0, 0, 0, 0);
    m_table = new QTableWidget(0, 3, m_out);
    m_table->setObjectName(QStringLiteral("spatialTable"));
    m_table->setHorizontalHeaderLabels({ I18n::tr("srir_c_item"), I18n::tr("srir_c_value"), I18n::tr("srir_c_note") });
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->verticalHeader()->setVisible(false);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setMinimumHeight(330);
    out->addWidget(m_table);
    m_plot = new MiniPlot(m_out);
    m_plot->setLabels(I18n::tr("srir_x"), I18n::tr("srir_y"));
    m_plot->setMinimumHeight(200);
    out->addWidget(m_plot);
    v->addWidget(m_out);
    text(I18n::tr("srir_note"));

    for (QComboBox *c : { m_probe, m_format })
        connect(c, &QComboBox::currentIndexChanged, this, &SpatialRirPanel::apply);
    connect(m_order, &QSpinBox::valueChanged, this, &SpatialRirPanel::apply);
    for (QDoubleSpinBox *s : { m_duration, m_facing, m_scatter }) {
        s->setKeyboardTracking(false);
        connect(s, &QDoubleSpinBox::valueChanged, this, &SpatialRirPanel::apply);
    }
    m_order->setKeyboardTracking(false);
    connect(m_face, &QCheckBox::toggled, this, &SpatialRirPanel::apply);
    connect(m_run, &QPushButton::clicked, this, &SpatialRirPanel::start);
    for (QPushButton *b : { m_save, m_use }) {
        connect(b, &QPushButton::clicked, this, [this, b] {
            const QString dir = m_p->filePath().isEmpty() ? QString() : QFileInfo(m_p->filePath()).absolutePath() + QLatin1Char('/');
            const QString name = QStringLiteral("rir_ism_%1.wav").arg(spatialFormatTag(m_r->job.config.format));
            const QString path = QFileDialog::getSaveFileName(this, b->text(), dir + name, QStringLiteral("WAV (*.wav)"));
            if (path.isEmpty()) return;
            QString err;
            if (!save(path, b == m_use, &err)) QMessageBox::warning(this, b->text(), I18n::tr("srir_e_write").arg(err));
        });
    }
    connect(m_sofa, &QPushButton::clicked, this, [this] {
        if (m_sofaCancel) { exportSofa(QString()); return; }
        const QString dir = m_p->filePath().isEmpty() ? QString() : QFileInfo(m_p->filePath()).absolutePath() + QLatin1Char('/');
        const QString name = QStringLiteral("rir_ism_%1.sofa").arg(spatialFormatTag(acoustics::SpatialFormat(m_format->currentIndex())));
        const QString path = QFileDialog::getSaveFileName(this, I18n::tr("srir_sofa"), dir + name, QStringLiteral("SOFA (*.sofa)"));
        if (!path.isEmpty()) exportSofa(path);
    });
    connect(m_p, &Project::changed, this, &SpatialRirPanel::refresh);
    connect(m_p, &Project::loaded, this, &SpatialRirPanel::refresh);
    refresh();
    showResult();
}

SpatialRirPanel::~SpatialRirPanel()
{
    if (m_sofaCancel) *m_sofaCancel = true;
    if (m_cancel) *m_cancel = true;       // スレッドは自分の写しだけを使うので、待たなくてよい
}

void SpatialRirPanel::refresh()
{
    if (m_updating) return;
    m_updating = true;
    const AcousticOpts::ImageSource &s = m_p->acoustic().imageSource;
    QStringList names;
    for (int i = 0; i < m_p->probes().size(); ++i) {
        const Probe &r = m_p->probes().at(i);
        names << QStringLiteral("#%1 (%2, %3, %4) m").arg(i + 1).arg(r.x).arg(r.y).arg(r.z);
    }
    if (names.isEmpty()) names << I18n::tr("srir_none");
    QStringList shown;
    for (int i = 0; i < m_probe->count(); ++i) shown << m_probe->itemText(i);
    if (shown != names) { m_probe->clear(); m_probe->addItems(names); }
    m_probe->setCurrentIndex(qBound(0, s.probe, int(names.size()) - 1));
    m_format->setCurrentIndex(s.format);
    m_order->setValue(s.maxOrder);
    m_duration->setValue(s.duration_s);
    m_face->setChecked(s.faceSource);
    m_facing->setValue(s.facing_deg);
    m_facing->setEnabled(!s.faceSource);
    const AcousticOpts::GaParams &g = m_p->acoustic().ga;
    m_scatter->setValue(g.scattering);
    m_scatter->setEnabled(!g.scatteringIsArray);
    m_scatter->setToolTip(I18n::tr(g.scatteringIsArray ? "srir_scatter_bands" : "srir_scatter_tip"));
    m_updating = false;
    showButtons();
    if (m_key.isEmpty()) return;
    SpatialRirJob job;
    if (prepareSpatialRir(*m_p, &job) != SpatialRirStatus::Ok || inputKey(job) != m_key) stale();
}

void SpatialRirPanel::apply()
{
    if (m_updating) return;
    AcousticOpts::ImageSource s;
    s.hrtf = m_p->acoustic().imageSource.hrtf;
    s.motion = m_p->acoustic().imageSource.motion;
    s.format = m_format->currentIndex();
    s.maxOrder = m_order->value();
    s.duration_s = m_duration->value();
    s.faceSource = m_face->isChecked();
    s.facing_deg = m_facing->value();
    s.probe = m_probe->currentIndex();
    // 表示の桁より細かい値がファイルにあるときは、触っていない限り書き換えない
    AcousticOpts::GaParams &g = m_p->acoustic().ga;
    const bool scatter = !g.scatteringIsArray && std::fabs(m_scatter->value() - g.scattering) > 0.00051;
    if (scatter) {
        g.scattering = m_scatter->value();
        g.hasScattering = g.scattering != AcousticOpts::GaParams().scattering;
    }
    if (s == m_p->acoustic().imageSource && !scatter) return;
    m_p->acoustic().imageSource = s;
    m_p->touch();
}

void SpatialRirPanel::stale()
{
    if (m_cancel) { *m_cancel = true; m_cancel.reset(); m_run->setText(I18n::tr("srir_run")); }
    m_key.clear();
    m_r.reset();
    m_status->setText(I18n::tr("srir_idle"));
    showResult();
}

void SpatialRirPanel::showButtons()
{
    for (QPushButton *b : { m_save, m_use }) b->setEnabled(m_r != nullptr && !m_sofaCancel);
    m_run->setEnabled(!m_sofaCancel);
    const acoustics::SpatialFormat f = acoustics::SpatialFormat(m_format->currentIndex());
    const bool speakers = f == acoustics::SpatialFormat::Surround51 || f == acoustics::SpatialFormat::Surround222;
    m_sofa->setText(I18n::tr(m_sofaCancel ? "srir_stop" : "srir_sofa"));
    m_sofa->setEnabled(m_sofaCancel || (!m_cancel && !speakers && H5Reader::available()));
    m_sofa->setToolTip(I18n::tr(!H5Reader::available() ? "srir_sofa_nohdf5" : speakers ? "srir_sofa_speakers" : "srir_sofa_tip"));
}

void SpatialRirPanel::exportSofa(const QString &path)
{
    if (m_sofaCancel) {
        *m_sofaCancel = true;
        m_sofaCancel.reset();
        m_status->setText(I18n::tr("srir_e_cancel"));
        showButtons();
        return;
    }
    if (m_cancel) return;
    SpatialSetJob job;
    const SpatialRirStatus s = prepareSpatialSet(*m_p, &job);
    if (s != SpatialRirStatus::Ok) {
        const bool speakers = s == SpatialRirStatus::BadInput;
        // 頭の中の音源は、どの受音点のことかも言う
        m_status->setText(speakers ? I18n::tr("srir_sofa_speakers")
                                   : (s == SpatialRirStatus::SourceInHead ? I18n::tr("srir_sofa_at").arg(job.receiver) : QString())
                                         + statusText(s, job.takes[0].number));
        return;
    }
    struct Done { SpatialSetResult r; bool written = false; QString err; };
    auto out = std::make_shared<Done>();
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    m_sofaCancel = cancel;
    showButtons();
    m_status->setText(I18n::tr("srir_running").arg(0));
    const QString title = QFileInfo(path).completeBaseName();
    const QPointer<SpatialRirPanel> self(this);
    QThread *th = createWorker([job, out, cancel, self, path, title] {
        int shown = 0;
        const auto progress = [&](double q) {
            const int pct = int(100.0 * q);
            if (pct < shown + 5) return;
            shown = pct;
            QMetaObject::invokeMethod(qApp, [self, cancel, pct] {
                if (self && self->m_sofaCancel == cancel) self->m_status->setText(I18n::tr("srir_running").arg(pct));
            }, Qt::QueuedConnection);
        };
        try {
            out->r = runSpatialSet(job, cancel.get(), progress);
            if (out->r.status == SpatialRirStatus::Ok && !*cancel) out->written = writeSpatialSet(path, title, job, out->r, &out->err);
        } catch (...) { out->r.status = SpatialRirStatus::Failed; }
    });
    connect(th, &QThread::finished, th, &QObject::deleteLater);
    connect(th, &QThread::finished, this, [this, out, cancel, job, path] {
        if (m_sofaCancel != cancel) return;
        m_sofaCancel.reset();
        showButtons();
        const SpatialSetResult &r = out->r;
        if (r.status != SpatialRirStatus::Ok) {
            m_status->setText(r.tooLarge ? I18n::tr("srir_sofa_large") : statusText(r.status, r.about.job.number));
            return;
        }
        if (!out->written) { m_status->setText(I18n::tr("srir_e_write").arg(out->err)); return; }
        double longest = 0.0;
        for (const acoustics::AudioBuffer &b : r.rir) longest = std::max(longest, b.durationSeconds());
        const QString w = warnings(r.about);
        m_status->setText(I18n::tr("srir_sofa_done").arg(path).arg(job.sources).arg(job.receivers).arg(job.takes.size())
                              .arg(r.rir[0].channelCount()).arg(num(longest, 2)) + (w.isEmpty() ? QString() : QLatin1Char('\n') + w));
    });
    th->start();
}

void SpatialRirPanel::start()
{
    if (m_sofaCancel) return;
    if (m_cancel) { stale(); m_status->setText(I18n::tr("srir_e_cancel")); return; }
    stale();
    SpatialRirJob job;
    const SpatialRirStatus s = prepareSpatialRir(*m_p, &job);
    if (s != SpatialRirStatus::Ok) { m_status->setText(statusText(s, job.number)); return; }
    m_key = inputKey(job);
    auto out = std::make_shared<SpatialRirResult>();
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    m_cancel = cancel;
    m_run->setText(I18n::tr("srir_stop"));
    showButtons();
    m_status->setText(I18n::tr("srir_running").arg(0));
    const QPointer<SpatialRirPanel> self(this);
    // 例外 (メモリ不足など) をスレッドの外へ漏らさない
    QThread *th = createWorker([job, out, cancel, self] {
        int shown = 0;
        const auto progress = [&](double q) {
            const int pct = int(100.0 * q);
            if (pct < shown + 5) return;
            shown = pct;
            QMetaObject::invokeMethod(qApp, [self, cancel, pct] {
                if (self && self->m_cancel == cancel) self->m_status->setText(I18n::tr("srir_running").arg(pct));
            }, Qt::QueuedConnection);
        };
        try { *out = runSpatialRir(job, true, cancel.get(), progress); } catch (...) { out->status = SpatialRirStatus::Failed; }
    });
    connect(th, &QThread::finished, th, &QObject::deleteLater);
    connect(th, &QThread::finished, this, [this, out, cancel] {
        if (m_cancel != cancel) return;   // 中止したか、設定が変わった
        m_cancel.reset();
        m_run->setText(I18n::tr("srir_run"));
        showButtons();
        if (out->status != SpatialRirStatus::Ok) { m_status->setText(statusText(out->status, out->job.number)); return; }
        m_r = out;
        const acoustics::SpatialRir &r = out->rir;
        const QString w = warnings(*out);
        m_status->setText(I18n::tr("srir_done").arg(r.paths).arg(r.maxOrder).arg(num(r.rir.durationSeconds(), 2)).arg(r.rir.channelCount())
                          + (w.isEmpty() ? QString() : QLatin1Char('\n') + w));
        showResult();
    });
    th->start();
}

void SpatialRirPanel::showResult()
{
    showButtons();
    m_out->setVisible(m_r != nullptr);
    if (!m_r) return;
    const SpatialRirResult &r = *m_r;
    m_table->setRowCount(0);
    const auto row = [this](const char *item, bool ok, const QString &value, const QString &note) {
        const int i = m_table->rowCount();
        m_table->insertRow(i);
        m_table->setItem(i, 0, new QTableWidgetItem(I18n::tr(item)));
        m_table->setItem(i, 1, new QTableWidgetItem(ok ? value : QString::fromUtf8("—")));
        m_table->setItem(i, 2, new QTableWidgetItem(note));
    };
    // 500 Hz と 1 kHz の平均。どちらかが無効なら出さない
    const auto mid = [&r](acoustics::MetricValue acoustics::AcousticMetricsSet::*m, double *v) {
        int n = 0;
        *v = 0.0;
        for (const acoustics::BandMetricsResult &b : r.analysis.bands) {
            if (b.band.fullBand || (b.band.centerHz != 500.0 && b.band.centerHz != 1000.0) || !(b.metrics.*m).valid) continue;
            *v += 0.5 * (b.metrics.*m).value;
            ++n;
        }
        return r.analysed && n == 2;
    };
    double v = 0.0;
    bool ok = mid(&acoustics::AcousticMetricsSet::t30, &v);
    row("srir_m_t30", ok, num(v, 2) + QStringLiteral(" s"),
        I18n::tr("srir_n_t30").arg(num(0.5 * (r.job.predictedRt[2] + r.job.predictedRt[3]), 2)));
    ok = mid(&acoustics::AcousticMetricsSet::edt, &v);
    row("srir_m_edt", ok, num(v, 2) + QStringLiteral(" s"), I18n::tr("srir_n_mid"));
    ok = mid(&acoustics::AcousticMetricsSet::c80, &v);
    row("srir_m_c80", ok, num(v, 1) + QStringLiteral(" dB"), I18n::tr("srir_n_mid"));
    ok = mid(&acoustics::AcousticMetricsSet::d50, &v);
    row("srir_m_d50", ok, num(v, 2), I18n::tr("srir_n_mid"));
    const acoustics::SpatialMetrics &s = r.spatial;
    const QString iacc = I18n::tr(r.job.config.measured ? "srir_n_iacc_m" : "srir_n_iacc");
    const bool late = s.valid && s.iaccLate > 0.0;
    row("srir_m_g", late, num(s.strength_dB, 1) + QStringLiteral(" dB"), I18n::tr("srir_n_g"));
    row("srir_m_lf", s.valid, num(s.lf, 2), I18n::tr("srir_n_low"));
    row("srir_m_lfc", s.valid, num(s.lfc, 2), I18n::tr("srir_n_low"));
    row("srir_m_iacce", s.valid, num(s.iaccEarly, 2), iacc);
    row("srir_m_iaccl", late, num(s.iaccLate, 2), iacc);
    row("srir_m_bqi", s.valid, num(s.bqi(), 2), iacc);

    // 先頭の 2 チャネルのレベル。直接音の前と、−100 dB より下は描かない
    static const char *color[2] = { "#2563EB", "#DC2626" };
    const std::vector<std::string> names = acoustics::spatialChannelNames(r.job.config.format);
    QVector<MiniSeries> series;
    double top = 0.0;
    const std::size_t shown = std::min<std::size_t>(r.rir.rir.channelCount(), 2);
    for (std::size_t c = 0; c < shown; ++c) for (double x : r.rir.rir.channels[c]) top = std::max(top, std::fabs(x));
    const std::size_t n = r.rir.rir.sampleCount(), bins = 800;
    for (std::size_t c = 0; c < shown && top > 0.0; ++c) {
        MiniSeries q;
        q.color = QColor(QLatin1String(color[c]));
        q.label = QString::fromStdString(names[c]);
        for (std::size_t b = 0; b < bins; ++b) {
            double m = 0.0;
            for (std::size_t i = b * n / bins; i < (b + 1) * n / bins; ++i) m = std::max(m, std::fabs(r.rir.rir.channels[c][i]));
            if (m > 1e-5 * top) q.pts.push_back({ 1e3 * (double(b) + 0.5) * double(n) / double(bins) / r.rir.rir.sampleRateHz,
                                                  20.0 * std::log10(m / top) });
        }
        series.push_back(q);
    }
    m_plot->setSeries(series);
}

bool SpatialRirPanel::save(const QString &path, bool use, QString *err)
{
    if (!m_r) return false;
    const acoustics::AcousticResult<bool> w =
        QtAcousticAdapter::writeWav(path, m_r->rir.rir, acoustics::WavSampleFormat::Float32);
    if (!w.success()) { if (err) *err = QString::fromStdString(w.message()); return false; }
    QString done = I18n::tr("srir_saved").arg(path);
    if (use) {
        done += I18n::tr("srir_used");
        m_p->operaAcoustic().enabled = true;
        m_p->operaAcoustic().rirPath = path;
        m_p->touch();
    }
    m_status->setText(done);
    return true;
}

} // namespace ofd
