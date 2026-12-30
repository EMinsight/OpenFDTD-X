// SpatialRirPanel.h — 鏡像法で、両耳・Ambisonics・5.1ch などの RIR を計算する欄。
//
// 音響タブのソルバー「Image-Source」に出す。計算は kernel/SpatialRirJob を別スレッドで
// 回す。設定は AcousticOpts::imageSource (.ofdx "acoustic.image_source")。
#pragma once
#include <QWidget>

#include <atomic>
#include <memory>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QSpinBox;
class QTableWidget;

namespace ofd {

class MiniPlot;
class Project;
struct HeadChoice;
struct SpatialRirJob;
struct SpatialRirResult;
enum class SpatialRirStatus;

class SpatialRirPanel : public QWidget {
    Q_OBJECT
public:
    explicit SpatialRirPanel(Project *project, QWidget *parent = nullptr);
    ~SpatialRirPanel() override;

    void refresh();                       // model → widgets。設定が変わっていれば結果を捨てる
    void start();                         // 計算を始める (実行中なら中止する)
    bool running() const { return m_cancel != nullptr; }
    const SpatialRirResult *result() const { return m_r.get(); }
    // WAV (32 bit float) に書く。use = true なら、可聴化と RIR 分析の入力にする
    bool save(const QString &path, bool use, QString *err);

    // 他のタブの出力形式の一覧と、エラーの文も同じものを使う
    static QStringList formatNames();
    static QString statusText(SpatialRirStatus s, int number);
    // SOFA ファイルを選ぶ窓。取り消したら空
    static QString askHead(QWidget *parent, const QString &now);
    static QComboBox *headBox(Project *project, QWidget *parent);       // 頭の選択。設定はほかの画面と共通
    static QString headKey(const QString &file);                        // ファイルを上書きしたら変わる文字列
    static QStringList headNotes(const HeadChoice &h);                  // 使った頭と、その注意
    static QString warnings(const SpatialRirResult &r);

private:
    void apply();
    void stale();
    void showResult();

    Project         *m_p;
    bool             m_updating = false;
    QString          m_key;               // 計算した入力 (変わったら結果が古い)
    std::shared_ptr<SpatialRirResult>  m_r;
    std::shared_ptr<std::atomic<bool>> m_cancel;
    QComboBox       *m_probe, *m_format;
    QSpinBox        *m_order;
    QDoubleSpinBox  *m_duration, *m_facing, *m_scatter;
    QCheckBox       *m_face;
    QPushButton     *m_run, *m_save, *m_use;
    QLabel          *m_status;
    QWidget         *m_out;
    QTableWidget    *m_table;
    MiniPlot        *m_plot;
};

} // namespace ofd
