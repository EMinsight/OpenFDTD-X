#!/usr/bin/env bash
# check-branch-conflicts.sh — ほかの作業ブランチと衝突しないかを、作業ツリーを触らずに調べる。
#
#   tools/check-branch-conflicts.sh            今の HEAD と、最近動いた origin のブランチ全部
#   tools/check-branch-conflicts.sh a b ...    指定した origin のブランチだけ
#
# まず origin/main と、続いて main に入っていない各ブランチと、今の HEAD を仮にマージして、
# 衝突するファイルを出す。コミット前の変更は見ない。
# 終了コード: 0 = 衝突なし、1 = どれかと衝突、2 = 調べられなかった。
# 環境変数 DAYS (既定 14) で「最近」の日数を変えられる。git 2.38 以上が必要。
set -u
cd "$(git rev-parse --show-toplevel)" || exit 2
git fetch --quiet --prune origin || { echo "origin から取得できません" >&2; exit 2; }

if [ $# -gt 0 ]; then
    list=("$@")
else
    since=$(( $(date +%s) - ${DAYS:-14} * 86400 ))
    list=()
    while read -r when ref; do
        name=${ref#refs/remotes/origin/}
        { [ "$name" = HEAD ] || [ "$name" = main ]; } && continue
        [ "$when" -ge "$since" ] && list+=("$name")
    done < <(git for-each-ref --format='%(committerdate:unix) %(refname)' refs/remotes/origin)
fi

status=0
check() {   # $1 = 表示名、$2 = コミット
    local out rc
    out=$(git merge-tree --write-tree --name-only --no-messages HEAD "$2" 2>&1); rc=$?
    case $rc in
    0) echo "ok    $1" ;;
    1) echo "衝突  $1"; echo "$out" | sed -n '2,$p' | sed 's/^/        /'
       [ $status -eq 2 ] || status=1 ;;
    *) echo "失敗  $1: $out"; status=2 ;;
    esac
}

check main origin/main
mine=$(git rev-parse HEAD)
for b in ${list[@]+"${list[@]}"}; do
    tip=$(git rev-parse --quiet --verify "origin/$b^{commit}") || { echo "無し  $b"; status=2; continue; }
    [ "$tip" = "$mine" ] && continue
    git merge-base --is-ancestor "$tip" origin/main && continue      # もう main に入っている
    check "$b" "$tip"
done
exit $status
