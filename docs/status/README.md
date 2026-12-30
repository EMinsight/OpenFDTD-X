# 開発記録 (1 件 1 ファイル)

実装状態を変えたら、ここに新しいファイルを 1 つ足す。ほかのブランチと同じ行を触らないので、
マージで衝突しない。

- ファイル名: `YYYY-MM-DD-短い英語名.md` (例 `2026-12-30-outdoor-road-traffic.md`)。
- 中身: 何が変わったか、既定の結果が変わるか、未実装の部分、検証 (テスト名・基準・許容誤差)。
- この README に一覧は作らない (一覧も衝突の元になる)。新しい順は `ls -r docs/status`。
- 2026-12-29 までの記録は `docs/opera-acoustics-development-status.md` にある。

## 衝突を避ける書き方

| 場所 | 書き方 |
|---|---|
| 検証の表 | 新しい機能は、ここの記録に書く。`opera-acoustics-validation.md` の末尾に節を足さない |
| テスト | `tests/test_*.cpp` を新しく作る。`tests/selftest.cpp` の末尾に足さない |
| CMakeLists.txt・`Project.h`・`OfdIO.cpp` | 一覧の末尾ではなく、関係の近い項目の隣に足す |

push の前に `tools/check-branch-conflicts.sh` を実行すると、main とほかの作業ブランチの
どれと、どのファイルで衝突するかが分かる (作業ツリーは変わらない)。
