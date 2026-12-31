# Windows の一括ビルドで HDF5 が無いときの失敗を直す (2026-12-31)

`update-and-build.cmd` で OpenFDTD / OpenRCWA / OpenBPM の 3 つだけが configure に失敗する、という報告があった。3 つに共通するのは
vcpkg の HDF5 (後の 2 つは Eigen3 も) を使うこと。画面には「configure 失敗」とログの場所しか出ず、理由が分からなかった。

- **失敗の理由を画面に出す**: ログから CMake・コンパイラーのエラーの行を抜き出す。
- **vcpkg の選び方**: `VCPKG_ROOT` が立っていればそれに決めていた。パッケージが入っているものを選ぶようにした。
  スクリプトは `vcvars64.bat` の環境を取り込んだ後に見るので、Visual Studio に付属の空の vcpkg を選ぶ場合がある。
- **あとから vcpkg を用意しても直らない問題**: ツールチェーンは最初の configure でしか効かない。別の設定で構成した build は作り直す
  (GUI だけにあった処理を、カーネルにも広げた)。
- **`-SetupVcpkg` を追加**: vcpkg を `%USERPROFILE%\tools\vcpkg` に取得し、HDF5 と Eigen3 を入れる。管理者権限は不要。
- HDF5 が無い場合、GUI は計算結果の表示なしでビルドする (以前は GUI も configure で止まった)。

検証: `tools/test-kernel-deps.ps1` を追加し、CI の Windows (PowerShell 5.1) で走らせる。開発環境は Linux なので、
**`-SetupVcpkg` による取得とインストールは実機で確かめていない**。報告のあった PC のログも見ていないので、原因は状況からの推定。
