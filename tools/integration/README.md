# Windows 一括ビルドと統合試験

GUI を閉じ、OpenFDTD-X のルートで PowerShell から実行します。

```powershell
.\update-and-build.cmd                         # 更新・ビルド・統合試験
.\update-and-build.cmd -Configs cpu -NoPull    # 手元の CPU 版で再試験
.\update-and-build.cmd -SkipTests              # 更新・ビルドのみ
.\update-and-build.cmd -Repos gui -Tests       # GUI の selftest と CTest のみ
```

既定では GUI と同じ親フォルダーに不足分を clone し、各リポジトリの現在のブランチで
`git pull --ff-only` を実行します。`-NoPull` でも不足分は clone します。
追跡ファイルに未コミットの変更があれば更新を省略して手元の内容をビルドします。
`-Strict` を付けるとその対象のビルドも省略し、失敗として報告します。

同じ親フォルダーを指定した一括ビルドが実行中の場合、後から起動した処理は終了コード 1 で終了します。
手動の CMake 実行や旧版のスクリプトは対象外です。

## 自動実行の条件

全 8 リポジトリを選び、構成に `cpu` が含まれ、更新・ビルドで NG がない場合に
統合試験を実行します。既定の `auto` は CPU に加え、検出した CUDA・MPI を使います。
PowerShell ファイルを直接呼ぶ場合は `-Batch` または `-Tests` を指定してください。
`-SkipTests` と `-Tests` は併用できません。

- [Windows ビルド環境](../../docs/windows-cuda-mpi-build.md)を用意し、GUI の HDF5 対応を有効にしてください。
- ngspice は別途必要です。`ngspice.exe` と `ngspice_con.exe` があるフォルダーを PATH に追加するか、
  その `bin` の親を `NGSPICE_HOME` に設定します。
- **出力先には英数字のパスを推奨します。** 日本語を含むパスでは OpenAcoustics が
  `solver.log` を作成できない場合があります。`-Root C:\ofdx` で全リポジトリの親フォルダーを指定できます。

## 試験範囲とログ

GUI の `build\integration-年月日-時分秒-ミリ秒\` に実行ごとのログと計算結果を保存します。

| ログ | 確認内容 |
|---|---|
| `selftest.log` | OpenFDTD のダイポール、OpenRCWA の光学計算、bellhopcuda の `bellhopcxx`、OpenPEEC の抵抗・インダクタンス、OpenFEM の渦電流 |
| `acoustics.log` | OpenAcoustics の幾何音響と FDTD。進捗・RIR・メタデータを確認し、直接音の到達時刻と振幅を ±1%、管端の反射係数を ±3% で照合 |
| `bpm-cpu.log`、`bpm-gpu.log` | OpenBPM の透過率 8 点を解析解と ±7% で照合し、HDF5 の強度分布を確認。GPU 版の試験は `cuda` 選択時 |
| `ctest.log` | GUI と音響コアの CTest。基板の PEEC 抽出、ngspice 連携、`mpi` または `cuda-mpi` 選択時は OpenFDTD の MPI 実行も確認 |

結果一覧に NG があれば終了コードは 1 です。CTest が全件 Passed でも、必須の外部計算が
スキップされた場合や実行記録が不足した場合は統合試験が失敗します。
更新・ビルドで中止した場合は、画面のエラーと各リポジトリの `build.log` または
`build-構成名.log` を確認してください。`-Clean` を使う前に必要な試験ログを別の場所へ保存してください。

## 別の PC へ移す場合

OpenFDTD-X を clone すると、以下のファイルも取得できます。既存の作業環境に手動で移す場合は、フォルダー構成を保ってコピーしてください。

- `update-and-build.cmd`
- `tools/update-and-build.windows.ps1`、`tools/bellhop-ninja.cmake`
- `tools/integration/` 内の `targets.cmake`、`acoustics_check.cpp`、`bpm_check.cpp`、
  `run.ps1`、`validate.ps1`、`test-validation.ps1`、本 README
