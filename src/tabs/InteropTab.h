// InteropTab.h — 外部ツール連携タブ (interop.jsx 相当)。
// サードパーティ製ツールとの入出力ブリッジをドメイン毎にまとめたタブ:
//   - インストール済みツール検出表 (未検出時の内蔵ソルバ代替を明示。
//     実行体パスの手動設定 = QSettings "interop/toolpath/<ツール名>" にも対応)
//   - インポート / エクスポート形式表 (⬅ / ➡ をトグルで切替)
//   - 一括変換 (監視フォルダ + CLI ヒント)
//   - スクリプトAPI連携バッジ / OSS代替スタック表
// 表の内容はすべて activeDomain() に依存するため refresh() で再構築する。
#pragma once
#include <QScrollArea>

class QLabel;
class QLineEdit;
class QProcess;
class QPushButton;
class QTableWidget;
class QTimer;

namespace ofd {

class Project;

class InteropTab : public QScrollArea {
    Q_OBJECT
public:
    explicit InteropTab(Project *project, QWidget *parent = nullptr);
    ~InteropTab() override;

    // .wav を実測 RIR に設定する。info = 結果の文 (失敗なら理由)
    bool setRir(const QString &path, QString *info = nullptr);
    // 今の RIR を 32 bit 浮動小数点の .wav に書く
    bool saveRir(const QString &path, QString *why);
    // テキストのインパルス応答を .wav に直して、実測 RIR に設定する。rateHz は、標本化周波数が書いていないときに使う。
    // needsRate = それが要る (何も変えていない)
    bool setRirText(const QString &text, const QString &wav, double rateHz, QString *info, bool *needsRate = nullptr);
    bool saveRirText(const QString &path, QString *why);

signals:
    void navigateRequested(const QString &key);   // 左ナビの切り替え
    void rirAssigned(const QString &path);        // operaAcoustic().rirPath を変えた

protected:
    void showEvent(QShowEvent *e) override;

private slots:
    void refresh();             // ドメイン変更 → 3つの表を作り直す
    void updatePathButtons();   // 検出表の行選択に応じて手動パスボタンを有効化
    void setManualPath();       // 選択ツールの実行体を選ばせ QSettings に保存
    void clearManualPath();     // 選択ツールの手動パス指定を解除
    // 実測・他ソルバの .sNp を読み、検証タブ用の参照系列 CSV に変換する
    void importTouchstone();
    // 室内音響の受け渡し (REW・Blender・pyroomacoustics・SOFA)
    void importRir();
    void importHead();
    void exportRir();
    void exportRirText();
    void exportRoom();
    void exportPyroom();

private:
    void rebuildDetected();     // 🧰 インストール済みツール検出
    void rebuildBridges();      // 🔗 インポート / エクスポート形式
    void rebuildOss();          // OSS代替スタック
    void runScript(const QString &path);   // pyroomacoustics の台本を計算する

    Project      *m_p;
    bool          m_updating = false;

    QTableWidget *m_detected;
    QTableWidget *m_bridges;
    QTableWidget *m_oss;

    QPushButton  *m_setPath, *m_clearPath;  // ツールパス手動設定 / 解除

    QPushButton  *m_dirImport, *m_dirExport;
    int           m_dir = 0;    // 0=import 1=export (mock の dir state)

    QLineEdit    *m_watchDir;

    QTimer       *m_fit = nullptr;       // 行の高さの合わせ直し
    QProcess     *m_script = nullptr;    // 計算中の台本
    bool          m_scriptStopped = false;
    QWidget      *m_runBar = nullptr;    // 計算中だけ見せる行
    QLabel       *m_runNote = nullptr;
};

} // namespace ofd
