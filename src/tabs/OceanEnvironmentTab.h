// OceanEnvironmentTab.h — 海洋環境データ取得タブ (ocean-environment.jsx 相当)。
// 緯度・経度を入力 → ローカル配置済みデータセットから
// 海底地形 (ETOPO/J-EGG500)・水温/塩分プロファイル (JODC/WOA23) を照会し、
// Mackenzie (1981) 式で音速プロファイル (SSP) を自動生成して
// Bellhop/PE/FDTD (水中音響タブ) の入力に接続する。
// 付属: OeDownloadManager — データセット取得ダイアログ (通信はボタンを押したときだけ)。水中ドメイン専用。
#pragma once
#include <QDialog>
#include <QScrollArea>
#include <QVector>

#include "../io/ArgoCsv.h"
#include "../io/OceanFetch.h"
#include "../core/Project.h"   // BathyPoint

class QCheckBox;
class QComboBox;
class QLabel;
class QSpinBox;
class QDoubleSpinBox;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QTableWidget;


namespace ofd {

class Project;
class SectionBox;

// 代表海域の WOA 風プロファイル (mock の OE_REGIONS 相当)
struct OeRegion {
    const char *name;                        // 地域名 (UTF-8, データそのまま)
    double latMin, latMax, lonMin, lonMax;   // 緯度・経度範囲
    double depth;                            // 水深 [m]
    double sst;                              // 表層水温 [°C]
    double sss;                              // 表層塩分 [psu]
    const char *type;   // japan_sea/kuroshio/okhotsk/shelf/deep_pacific/strait/med
};

// SSP 1層 (深度・水温・塩分・音速)
struct OeSspPoint { int z; double T, S, c; };

// 音速プロファイル図 — c を右向き, 深度を下向きに描画。SOFAR軸マーカ付き。
class OeSspView : public QWidget {
    Q_OBJECT
public:
    explicit OeSspView(QWidget *parent = nullptr);
    void setProfile(const QVector<OeSspPoint> &ssp, double depth, int cMinIdx);
protected:
    void paintEvent(QPaintEvent *) override;
private:
    QVector<OeSspPoint> m_ssp;
    double m_depth = 1;
    int    m_cMinIdx = 0;
};

// 地形断面図 — 伝搬経路に沿った海底断面。実データ (GEBCO/ETOPO/J-EGG500 を
// 配置済みの場合) と、データが無いときの合成断面の両方を描く。
// どちらを描いているかは必ず図中に出す (合成を実地形と見せない)。
class OeBathyView : public QWidget {
    Q_OBJECT
public:
    explicit OeBathyView(QWidget *parent = nullptr);
    // 断面 (距離[km], 水深[m]) と出所。source が空なら合成断面として描く。
    void setSection(const QVector<BathyPoint> &pts, const QString &source);
protected:
    void paintEvent(QPaintEvent *) override;
private:
    QVector<BathyPoint> m_pts;
    QString m_source;      // 空 = 合成
};

// データセット取得マネージャ (モーダル)。通信するのはボタンを押したときだけ。
// ① 地点・範囲・年を指定して取得 / ② 取得済みファイルの取込 (実コピー) /
// ③ URL から直接ダウンロード / ④ 公式配布ページをブラウザで開く
class OeDownloadManager : public QDialog {
    Q_OBJECT
public:
    explicit OeDownloadManager(QWidget *parent = nullptr);
    ~OeDownloadManager() override;
    // 既定の条件を、タブの測点と伝搬距離から決める
    void setSite(double lat_deg, double lon_deg, double range_km);
private:
    void importFiles();      // ファイル選択 → データセットフォルダへコピー
    void startDownload();    // URL → データセットフォルダへ直接ダウンロード
    void abortDownload();
    // 配布ページ (HTML) を取得してデータファイルへのリンクを列挙する。
    // 見つかったフォルダ/ページのリンクをクリックすると、そこを再走査する
    // (NOAA / JODC のようにディレクトリを辿る配布形態に合わせる)。
    void scanPage(const QString &pageUrl = QString());
    void showScanResult(const QString &pageUrl, const QByteArray &html);

    QLabel *m_importResult = nullptr;

    // ① 地点を指定して取得
    void updatePlan();                     // 条件 → URL 欄と説明
    void defaultHalf();                    // 種類に合った範囲の既定値
    QComboBox      *m_fKind = nullptr, *m_fRes = nullptr;
    QDoubleSpinBox *m_fLat = nullptr, *m_fLon = nullptr, *m_fHalf = nullptr;
    QSpinBox       *m_fFrom = nullptr, *m_fTo = nullptr, *m_fPres = nullptr;
    QLabel         *m_fNote = nullptr;
    QPushButton    *m_fGo = nullptr;
    double          m_range_km = 50.0;
    oceanfetch::Plan m_plan;

    // ③ 直接ダウンロード (Qt6::Network がある構成のみ)。
    // 進捗は実際の受信バイト数だけを出す (擬似進捗は出さない)。
    QLineEdit    *m_url = nullptr;
    QComboBox    *m_pick = nullptr;        // 先頭 = ① の条件の直リンク、ほかは配布ページ
    QPushButton  *m_dlBtn = nullptr, *m_abortBtn = nullptr;
    QProgressBar *m_dlProgress = nullptr;
    QLabel       *m_dlResult = nullptr;
    QTableWidget *m_scanTable = nullptr;   // 候補リンク (種別/名前/URL)
    QPushButton  *m_scanBtn = nullptr;
    QLabel       *m_scanNote = nullptr;
    class Impl;
    Impl *m_impl = nullptr;    // QNetworkAccessManager 一式 (非ネットワーク
                               // ビルドでは nullptr)
};

class OceanEnvironmentTab : public QScrollArea {
    Q_OBJECT
public:
    explicit OceanEnvironmentTab(Project *project, QWidget *parent = nullptr);
    // .env と、それが参照する .bty / .sbp / .trc を同じ名前で書く
    bool exportEnv(const QString &path);

private slots:
    void requery();          // 緯度経度 → 海域照会 + SSP 再計算 + 表示更新
    void applyToSolver();
    void applyPlan();    // SSP/底質を UnderwaterOpts へ反映
    void openDownloadManager();
    void rebuildDatasetTable();   // データセットフォルダを走査して配置状態を更新

private:
    static const OeRegion &findRegion(double lat, double lon);
    void computeSsp();       // oeTempProfile + Mackenzie 式 (mock の数式を移植)
    // フォルダの Argo 実測のうち測点の近くのものを平均し、computeSsp() の値と入れ替える
    void applyMeasured(double lat, double lon);
    // 測点・方位・距離から地形断面を作る。ローカルデータセットに水深
    // グリッドがあればそれを大圏サンプリングし、無ければ合成断面にする。
    void computeSection();
    void loadSiteFromProject();   // .ofdx の測点・方位・距離 → 入力欄

    Project *m_p;
    const OeRegion      *m_region = nullptr;
    QVector<OeSspPoint>  m_ssp;
    int                  m_cMinIdx = 0;
    argocsv::Mean        m_measured;       // casts = 0 なら代表プロファイルのまま
    QString              m_measuredNote;
    QString              m_argoKey;        // 読み込み済みのファイルの一覧 (変わったら読み直す)
    QVector<argocsv::Cast> m_argo;

    // location query
    QLineEdit *m_lat, *m_lon;
    QComboBox *m_month;
    QLabel    *m_queryBadge;

    // local datasets (実フォルダ走査)
    QTableWidget *m_dsTable = nullptr;
    QLabel       *m_dsFolderLabel = nullptr;

    // query result
    SectionBox   *m_resultSection;
    QLabel       *m_bDepth, *m_bSst, *m_bSss, *m_bBottom;
    QTableWidget *m_sspTable;
    QLabel       *m_layerNote;

    // SSP / bathymetry
    OeSspView   *m_sspView;
    QLabel      *m_sspNote;
    OeBathyView *m_bathy;
    QLineEdit   *m_bearing, *m_dist;
    QLabel      *m_btyNote = nullptr;      // 出所 (実データ or 合成) の表示
    QVector<BathyPoint> m_section;         // 直近に作った断面
    QString      m_sectionSource;          // 出所 ("" = 合成)

    // apply
    QCheckBox *m_chkSsp, *m_chkBty, *m_chkBottom;
    QCheckBox *m_chkPlan = nullptr;     // 3D 用に、まわりの地形も渡す
    QLabel    *m_planNote = nullptr;
    QLabel    *m_exportNote = nullptr;
};

} // namespace ofd
