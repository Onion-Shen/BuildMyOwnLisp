#!/bin/sh
#
# 原版 C 实现的集成测试：跑真正的二进制，验证 REPL 与文件模式的外部行为。
#   - EOF（Ctrl-D）必须干净退出（修复前这里会段错误）
#   - 文件模式能执行脚本、出错时返回非 0 退出码
#
# 用法：sh tests/repl_test.sh [./a.out]

set -u

BIN=${1:-./a.out}
TMPDIR=${TMPDIR:-/tmp}
OUT="$TMPDIR/lispy_out.$$"
SCRIPT="$TMPDIR/lispy_script.$$.lisp"
BAD="$TMPDIR/lispy_bad.$$.lisp"
fails=0

fail() {
  printf 'FAIL: %s\n' "$1"
  fails=$((fails + 1))
}

cleanup() {
  rm -f "$OUT" "$SCRIPT" "$BAD"
}
trap cleanup EXIT

# 1) 交互模式 + EOF：输出求值结果，退出码为 0
printf '(+ 1 2)\n' | "$BIN" >"$OUT" 2>/dev/null
status=$?
[ "$status" -eq 0 ] || fail "REPL should exit 0 on EOF (got $status)"
grep -q '3' "$OUT" || fail "REPL should evaluate (+ 1 2)"

# 2) 立即 EOF（没有任何输入）：同样不能崩溃
printf '' | "$BIN" >/dev/null 2>&1 || fail "REPL should survive immediate EOF"

# 3) 文件模式：脚本正常执行
cat >"$SCRIPT" <<'EOF'
(print "script-ok")
EOF
out=$("$BIN" "$SCRIPT" 2>/dev/null)
case "$out" in
  *script-ok*) ;;
  *) fail "file mode should run the script" ;;
esac

# 4) 文件不存在：打印错误并返回非 0
"$BIN" "$TMPDIR/definitely-missing-$$.lisp" >/dev/null 2>&1
[ $? -ne 0 ] || fail "missing file should exit non-zero"

# 5) 语法错误：同样返回非 0
printf '(+ 1\n' >"$BAD"
"$BIN" "$BAD" >/dev/null 2>&1
[ $? -ne 0 ] || fail "parse error should exit non-zero"

if [ "$fails" -ne 0 ]; then
  printf '%d integration check(s) failed\n' "$fails"
  exit 1
fi

printf 'all integration checks passed\n'
