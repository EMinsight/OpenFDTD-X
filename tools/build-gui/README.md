# Windows 一括ビルドアプリ

OpenFDTD-X 本体を閉じ、リポジトリ直下の **update-and-build-gui.cmd** をダブルクリックします。
起動時に Qt 6 Widgets の操作画面だけを `build-launcher` に差分ビルドします。
本体とビルド先が異なるため、画面を開いたまま本体を更新できます。

Windows 10 以降、Visual Studio 2022 の C++ ビルドツール、CMake 3.21 以上、Ninja、
Qt 6 (MSVC x64、6.8 推奨) を使います。Qt は `C:\Qt` とユーザーフォルダーの
`Qt` から探します。別の場所なら環境変数 `QT_ROOT` に `msvc2022_64` のパスを設定してください。

## 依存ライブラリの準備

Git for Windows、Visual Studio 2022 の C++ ビルドツール（Windows SDK、CMake、Ninja を含む）を
準備し、リポジトリ直下で実行します。セットアップには Qt 6.8 以上を使用します。
Qt の初回取得には `python.exe`（Python 3、venv、pip）が必要です。

```bat
setup-dependencies.cmd
setup-dependencies.cmd -WithMpi -WithCuda
setup-dependencies.cmd -CheckOnly
```

1行目は Qt 6.8.3、vcpkg の HDF5・zlib・Eigen3、ngspice 47 の不足分を取得します。
2行目は MS-MPI と並列 HDF5、CUDA 13.1 も用意します。各オプションは単独でも指定できます。
NVIDIA ドライバーは別途必要です。既存の MPI・CUDA は指定がなくても検出し、MPI 検出時には
並列 HDF5 も準備します。3行目は取得も登録もせず、ライブラリと登録状態を確認します。
必須ファイルが不足している場合は終了コード 1 です。

vcpkg の `x64-windows-static-md` では、zlib 1.4 の `libzs.lib` と 1.3.2 の `zs.lib` の両方に対応しています。
旧版で導入後に「zlib 対応の HDF5 が必要です。」と表示された場合は、更新後に
`setup-dependencies.cmd -CheckOnly` を実行してください。`[OK] HDF5 + zlib + Eigen3` が表示されれば、
zlib のライブラリと HDF5 の DEFLATE 対応を確認できています。未登録の項目があれば
`setup-dependencies.cmd` を再実行してください。

新規の配置先は `%USERPROFILE%\Qt` と `%USERPROFILE%\tools` です。登録対象はユーザー環境変数
`QT_ROOT`、`VCPKG_ROOT`、`NGSPICE_HOME`、利用時は `MSMPI_BIN`、`MSMPI_INC`、
`MSMPI_LIB64`、`OFDX_HDF5_PARALLEL_DIR`、`CUDA_PATH` です。PATH は書き換えません。
登録後は端末を開き直してください。既存設定が無効ならその場所を確認してから再実行してください。

## 一括ビルドの操作

1. 対象の OpenFDTD-X フォルダーを確認します。「変更…」で別の clone を選ぶ場合は、
   その中の PowerShell スクリプトを実行するため、信頼できるフォルダーを指定してください。
2. 「一括ビルドを開始」を押します。既定では選択先の `tools/update-and-build.windows.ps1 -Clone -Batch`
   を呼び、全8リポジトリの更新、ビルド、ngspice を含む統合試験を順に実行します。
   構成の自動検出では CPU に加えて利用可能な CUDA と MPI を使います。
3. 「結果一覧」で各項目の OK、NG、SKIP を確認します。詳細は「実行ログを開く」と
   「試験フォルダーを開く」から参照できます。実行ログは `%LOCALAPPDATA%\OpenFDTD\BuildGui\logs` に保存します。

「GitHub から更新」を外すと pull を省略します。未取得の関連リポジトリはこの場合も同じ親フォルダーに clone します。
追跡ファイルに変更がある場合、既定では該当する pull を省略して手元のソースを使います。
「未コミットの変更をエラー扱い」を選ぶとその対象をビルドせず失敗を報告します。
「中止」は実行中の子プロセスも停止します。既に行った更新やビルドは元に戻りません。

## 操作画面単体のテスト

Qt の bin を PATH に追加した x64 Native Tools コマンドプロンプトで実行します。

```bat
update-and-build-gui.cmd -BuildOnly
chcp 65001
cmake --build build-launcher
ctest --test-dir build-launcher --output-on-failure
```

通常のテストは一時フォルダーの模擬スクリプトを使います。
`ctest --test-dir build-launcher -V` で、各ケースの PowerShell 起動時間（`startup`）と
模擬スクリプトの開始通知から終了までの時間（`execution`）を確認できます。
起動待ちは最大60秒、開始通知後は最大15秒、5ケースを含む `launcher.window` 全体は最大150秒です。
タイムアウト時は該当ケースと段階を記録し、再試行せず失敗を報告します。

実際に更新とビルドを行う場合は
`build-launcher\test_window.exe --live <OpenFDTD-Xのパス> <新規ログフォルダー>`
で開始ボタンから結果表示まで確認できます。
