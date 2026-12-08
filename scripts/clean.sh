#!/bin/sh
#
# 清理中间产物，让工作区回到"只有源码"的状态。
#
# 用法：
#   ./scripts/clean.sh            删除
#   ./scripts/clean.sh --dry-run  只列出将删除的路径，不删除
#
# 删除范围（全部可由构建重新生成）：
#   build/             debug / asan / release 三棵构建树、install stage、cpack 包
#   build-*/           其他命名约定的构建目录
#   lisp/a.out         原版 C 的编译产物
#   lisp/build/        原版 C 的目标文件与测试二进制
#   *.dSYM/            macOS 调试符号
#   lispy-*.tar.gz     在仓库根目录误生成的发布包
#   lispy-*.zip
#   .cache/            clangd 等工具的缓存
#   Testing/           在源码根目录误跑 ctest 留下的记录
#
# 不会碰：源码、.git、cpp/third_party/catch2 等 vendored 依赖。

set -eu

# 从脚本位置推出仓库根目录，保证在任意 cwd 下执行都正确。
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"

case "${1:-}" in
    --dry-run|-n) DRY_RUN=1 ;;
    "")           DRY_RUN=0 ;;
    *)            echo "usage: $0 [--dry-run]" >&2; exit 2 ;;
esac

# 输出待删除路径，一行一个（本项目路径不含空格）。
collect() {
    if [ -e build ]; then echo build; fi
    for d in build-*; do
        [ -e "$d" ] && echo "$d"
    done
    if [ -e lisp/a.out ]; then echo lisp/a.out; fi
    if [ -e lisp/build ]; then echo lisp/build; fi
    for p in lispy-*.tar.gz lispy-*.zip; do
        [ -e "$p" ] && echo "$p"
    done
    if [ -e .cache ]; then echo .cache; fi
    if [ -e Testing ]; then echo Testing; fi
    # 源码树里散落的 dSYM；.git、build*、lisp/build 已被整体删除或无关，跳过。
    find . \( -path ./.git -o -path './build*' -o -path './lisp/build' \) -prune \
        -o -name '*.dSYM' -print
}

PATHS=$(collect)

if [ -z "$PATHS" ]; then
    echo "Nothing to clean: workspace already contains only source."
    exit 0
fi

if [ "$DRY_RUN" -eq 1 ]; then
    echo "Would remove:"
    printf '  %s\n' $PATHS
    exit 0
fi

echo "Removing:"
printf '%s\n' "$PATHS" | while IFS= read -r p; do
    printf '  %s\n' "$p"
    rm -rf "$p"
done
echo "Done."
