# 再生中に防音・遮音設計タブを消すと落ちる不具合を直した (2026-12-31)

外部プロセスの実行中にタブを消すと落ちる不具合は、7 つのタブで 2026-12-27 に直してある (`src/kernel/ChildProcess.h`)。
その後に足した `ReceivedSoundPanel` (壁を通った音を聞く) が同じ形で残っていた: 再生プロセスの `finished` が、先に消えた停止ボタンに届く。
デストラクタで `stopChildProcesses()` を呼ぶようにした。

ほかに QProcess を子に持つものも見直した。`AbxPanel` はデストラクタで止めている。`Runner` / `AcousticRunner` / `BellhopSweep` は
QObject を直接継ぐので、子が消える前に接続が切れる。

検証: 偽の再生プログラムで再生中にパネルを消すと、直す前は segfault、直した後は落ちない。`gui.tab_teardown` に追加 (直す前は 1 failure、直した後は 24 checks / 0)。
