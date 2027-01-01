# Windows 一括ビルドアプリ

OpenFDTD-X 本体を閉じ、リポジトリ直下の **update-and-build-gui.cmd** をダブルクリックします。
起動時に Qt 6 Widgets の操作画面だけを `build-launcher` に差分ビルドします。
本体とビルド先が異なるため、画面を開いたまま本体を更新できます。

Windows 10 以降、Visual Studio 2022 の C++ ビルドツール、CMake 3.21 以上、Ninja、
Qt 6 (MSVC x64、6.8 推奨) を使います。Qt は `C:\Qt` とユーザーフォルダーの
`Qt` から探します。別の場所なら環境変数 `QT_ROOT` に `msvc2022_64` のパスを設定してください。
本体と各カーネルの依存ライブラリは従来と同じです。初回の vcpkg 準備は
`update-and-build.cmd -SetupVcpkg`、ngspice の設定は [統合試験の手順](../integration/README.md) を参照してください。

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

通常のテストは一時フォルダーの模擬スクリプトを使います。実際に更新とビルドを行う場合は
`build-launcher\test_window.exe --live <OpenFDTD-Xのパス> <新規ログフォルダー>`
で開始ボタンから結果表示まで確認できます。
