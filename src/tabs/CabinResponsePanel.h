// CabinResponsePanel.h — 車室の周波数応答 (音源から耳まで、吸音内装込み)。
// 車内音響タブの寸法・音速と「吸音内装」のチェックを受け取り、直方体の空洞の応答
// (acoustics/core/CavityResponse) を、内装ありと無しで並べて描く。設定は保存しない (タブと同じ)。
#pragma once
#include <QWidget>
#include <complex>

#include "../acoustics/core/AudioBuffer.h"
#include "../acoustics/core/CavityResponse.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QTableWidget;

namespace ofd {

class MiniPlot;
class SavedInputs;

struct CabinRoom {
    double size_m[3] = { 0.0, 0.0, 0.0 };           // 前後・左右・上下
    double c_mps = 0.0, fMax_Hz = 0.0;
    bool roof = true, carpet = true, door = true, seat = true;
};

// 計算 1 回分の条件 (スレッドへ写して渡す)
struct CabinSetup {
    CabinRoom room;
    double value[4][4] = {};                        // 表: 天井・床・左右・シート × 帯域
    double bare = 0.0, source[3] = {}, ear[3] = {};
    bool panelOn = false;                           // 天井の板を動くとみなす (可聴化では使わない)
    acoustics::cavity::Panel panel;
    double panelModes_Hz = 0.0;
    std::complex<double> response(double frequency_Hz, bool trim) const;
};

struct CabinAudio {
    enum Problem { None, Input, Failed, Rings, Silent } problem = Failed;
    acoustics::AudioBuffer audio;                   // 内装なし → 1 秒の無音 → 内装あり (48 kHz モノ)
    double second_s = 0.0;                          // 内装ありの始まり
    double rms[2] = {};                             // そろえる前の実効値 [なし, あり]
};
CabinAudio renderCabin(const CabinSetup &setup, const acoustics::AudioBuffer &input);

class CabinResponsePanel : public QWidget {
    Q_OBJECT
public:
    explicit CabinResponsePanel(QWidget *parent = nullptr);

    using Room = CabinRoom;
    void setRoom(const Room &room);
    void addInputs(SavedInputs &s);
    void hold(bool on) { m_hold = on; }             // まとめて入れる間は計算しない (終わったら setRoom を呼ぶ)
    // 音源の WAV を耳の位置での音にして書き出す (裏で走る。結果は欄に出す)
    void render(const QString &in, const QString &out);

private:
    void update();
    void renderDialog();
    const char *setup(CabinSetup &s) const;         // 入力が正しくなければ、理由の文言のキー
    double cell(int row, int column) const;         // 表の値。読めなければ NaN

    Room m_room;
    QDoubleSpinBox *m_source[3], *m_ear[3], *m_bare;
    QCheckBox *m_panel;
    QComboBox *m_metal;
    QDoubleSpinBox *m_panelSize[2], *m_thick, *m_loss;
    QTableWidget *m_trim, *m_peaks;
    MiniPlot *m_plot;
    QLabel *m_summary, *m_audioStatus;
    QPushButton *m_audioBtn;
    bool m_audioBusy = false, m_hold = false;
};

} // namespace ofd
