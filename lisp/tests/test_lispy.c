/*
 * 原版 C 实现的单元测试（无第三方依赖）。
 *
 * 做法：把 main.c 以“测试模式”包含进来 —— 先把 main 改名为
 * lispy_cli_main，避免和本文件的 main 冲突。这样测试可以直接复用
 * lval / lenv / 求值器 / 解析器初始化，不需要把实现拆成单独的库。
 *
 * 每个用例都通过真实源码字符串走一遍“mpc 解析 → lval_read → 求值”，
 * 覆盖的是用户实际会走的路径，而不是内部函数。
 */

#define main lispy_cli_main
#include "../main.c"
#undef main

#include <stdlib.h>

static int g_checks = 0;
static int g_failures = 0;

static void report(int ok, const char *expr, const char *detail, int line)
{
  g_checks++;
  if (!ok)
  {
    g_failures++;
    printf("FAIL (line %d): %s", line, expr);
    if (detail && detail[0])
    {
      printf("  -- %s", detail);
    }
    putchar('\n');
  }
}

/* 把源码字符串解析并求值，返回最后一个表达式的结果。
 * 调用者负责 lval_del。解析失败时打印诊断并返回 NULL。 */
static lval *eval_string(lenv *e, const char *src)
{
  mpc_result_t r;
  if (!mpc_parse("<test>", (char *)src, Lispy, &r))
  {
    char *msg = mpc_err_string(r.error);
    printf("PARSE ERROR for %s\n%s", src, msg);
    free(msg);
    mpc_err_delete(r.error);
    return NULL;
  }

  lval *expr = lval_read(r.output);
  mpc_ast_delete(r.output);

  lval *result = NULL;
  while (expr->count)
  {
    if (result)
    {
      lval_del(result);
    }
    result = lval_eval(e, lval_pop(expr, 0));
  }
  lval_del(expr);
  return result;
}

static void check_num(lenv *e, const char *src, long expected, int line)
{
  lval *v = eval_string(e, src);
  char detail[256] = {0};

  int ok = (v != NULL && v->type == LVAL_NUM && v->num == expected);
  if (!ok)
  {
    if (!v)
    {
      snprintf(detail, sizeof detail, "no result");
    }
    else if (v->type == LVAL_ERR)
    {
      snprintf(detail, sizeof detail, "unexpected error: %s", v->err);
    }
    else if (v->type == LVAL_NUM)
    {
      snprintf(detail, sizeof detail, "got %ld, expected %ld", v->num, expected);
    }
    else
    {
      snprintf(detail, sizeof detail, "got type %s, expected Number",
               ltype_name(v->type));
    }
  }

  report(ok, src, ok ? NULL : detail, line);
  if (v)
  {
    lval_del(v);
  }
}

static void check_err(lenv *e, const char *src, const char *needle, int line)
{
  lval *v = eval_string(e, src);
  char detail[256] = {0};

  int ok = (v != NULL && v->type == LVAL_ERR &&
            strstr(v->err, needle) != NULL);
  if (!ok)
  {
    if (!v)
    {
      snprintf(detail, sizeof detail, "no result");
    }
    else if (v->type == LVAL_ERR)
    {
      snprintf(detail, sizeof detail, "error '%s' does not contain '%s'",
               v->err, needle);
    }
    else
    {
      snprintf(detail, sizeof detail, "got type %s, expected Error",
               ltype_name(v->type));
    }
  }

  report(ok, src, ok ? NULL : detail, line);
  if (v)
  {
    lval_del(v);
  }
}

static void check_qexpr(lenv *e, const char *src, int expected_count, int line)
{
  lval *v = eval_string(e, src);
  char detail[128] = {0};

  int ok = (v != NULL && v->type == LVAL_QEXPR && v->count == expected_count);
  if (!ok)
  {
    if (!v)
    {
      snprintf(detail, sizeof detail, "no result");
    }
    else if (v->type == LVAL_ERR)
    {
      snprintf(detail, sizeof detail, "error: %s", v->err);
    }
    else if (v->type == LVAL_QEXPR)
    {
      snprintf(detail, sizeof detail, "got %d elements, expected %d",
               v->count, expected_count);
    }
    else
    {
      snprintf(detail, sizeof detail, "got type %s, expected Q-Expression",
               ltype_name(v->type));
    }
  }

  report(ok, src, ok ? NULL : detail, line);
  if (v)
  {
    lval_del(v);
  }
}

#define CHECK_NUM(e, src, expected) check_num((e), (src), (expected), __LINE__)
#define CHECK_ERR(e, src, needle) check_err((e), (src), (needle), __LINE__)
#define CHECK_QEXPR(e, src, count) check_qexpr((e), (src), (count), __LINE__)

static void test_arithmetic(lenv *e)
{
  CHECK_NUM(e, "42", 42);
  CHECK_NUM(e, "-7", -7);
  CHECK_NUM(e, "(+ 1 2 3)", 6);
  CHECK_NUM(e, "(- 10 3 2)", 5);
  CHECK_NUM(e, "(- 5)", -5); /* 一元负号 */
  CHECK_NUM(e, "(* 2 3 4)", 24);
  CHECK_NUM(e, "(/ 20 2 5)", 2);
  CHECK_NUM(e, "(+ 1 (* 2 3))", 7);
}

static void test_errors(lenv *e)
{
  CHECK_ERR(e, "(/ 1 0)", "Division By Zero.");
  CHECK_ERR(e, "(+ 1 {2})", "incorrect type");
  CHECK_ERR(e, "unbound-symbol", "Unbound Symbol");
  CHECK_ERR(e, "(error \"boom\")", "boom");
  CHECK_ERR(e, "(head 1)", "incorrect type");
  CHECK_ERR(e, "(head {})", "passed {} for argument");

  /* 整数边界：LONG_MIN 取负 / 除以 -1 在 C 里是未定义行为，必须报错 */
  CHECK_ERR(e, "(- -9223372036854775808)", "Integer Overflow.");
  CHECK_ERR(e, "(/ -9223372036854775808 -1)", "Integer Overflow.");
}

static void test_variables(lenv *e)
{
  CHECK_NUM(e, "(def {x} 10) (+ x 1)", 11);
  CHECK_NUM(e, "(= {y} 3) (* y y)", 9);
  CHECK_ERR(e, "(def {1} 2)", "cannot define non-symbol");
  CHECK_ERR(e, "(def {a b} 1 2 3)", "too many arguments for symbols");
}

static void test_functions(lenv *e)
{
  CHECK_NUM(e, "(def {add} (\\ {x y} {+ x y})) ((add 2) 3)", 5);
  CHECK_NUM(e, "(def {square} (\\ {n} {* n n})) (square 9)", 81);

  /* 递归：依赖全局作用域里能找到 fact 自身 */
  CHECK_NUM(e,
            "(def {fact} (\\ {n} "
            "{if (<= n 1) {1} {* n (fact (- n 1))}})) (fact 5)",
            120);

  /* & 变参：多余参数打包成 Q-Expression */
  CHECK_QEXPR(e,
              "(def {rest} (\\ {& xs} {xs})) (rest 1 2 3)",
              3);
}

static void test_lists(lenv *e)
{
  CHECK_QEXPR(e, "(head {1 2 3})", 1);
  CHECK_QEXPR(e, "(tail {1 2 3})", 2);
  CHECK_QEXPR(e, "(join {1 2} {3 4})", 4);
  CHECK_QEXPR(e, "(list 1 2 3)", 3);
  CHECK_NUM(e, "(eval {+ 1 2})", 3);
}

static void test_conditionals(lenv *e)
{
  CHECK_NUM(e, "(if (> 2 1) {10} {20})", 10);
  CHECK_NUM(e, "(if 0 {10} {20})", 20);
  CHECK_NUM(e, "(>= 2 2)", 1);
  CHECK_NUM(e, "(< 3 2)", 0);
  CHECK_NUM(e, "(== {1 2} {1 2})", 1);
  CHECK_NUM(e, "(!= 1 2)", 1);
  CHECK_NUM(e, "(== \"hi\" \"hi\")", 1);

  /* 空分支 {} 求值后是空 S-Expression，与 C++ 版行为一致 */
  {
    lval *v = eval_string(e, "(if 1 {} {1})");
    int ok = (v != NULL && v->type == LVAL_SEXPR && v->count == 0);
    report(ok, "(if 1 {} {1})", ok ? NULL : "expected empty S-Expression",
           __LINE__);
    if (v)
    {
      lval_del(v);
    }
  }
}

static void test_strings_and_load(lenv *e)
{
  const char *good = "build/test_load.lisp";
  const char *bad = "build/test_load_bad.lisp";

  FILE *f = fopen(good, "w");
  if (f)
  {
    fputs("(def {loaded} 7)\n", f);
    fclose(f);
  }

  /* load 成功时返回空 S-Expression（与书中一致） */
  {
    lval *v = eval_string(e, "(load \"build/test_load.lisp\")");
    int ok = (v != NULL && v->type == LVAL_SEXPR && v->count == 0);
    report(ok, "(load \"build/test_load.lisp\")",
           ok ? NULL : "expected empty S-Expression", __LINE__);
    if (v)
    {
      lval_del(v);
    }
  }

  CHECK_NUM(e, "loaded", 7);

  CHECK_ERR(e, "(load \"build/no-such-file.lisp\")",
            "Could not load Library");

  f = fopen(bad, "w");
  if (f)
  {
    fputs("(+ 1\n", f); /* 缺少右括号 */
    fclose(f);
  }
  CHECK_ERR(e, "(load \"build/test_load_bad.lisp\")",
            "Could not load Library");

  remove(good);
  remove(bad);
}

int main(void)
{
  lispy_parsers_init();

  lenv *e = lenv_new();
  lenv_add_builtins(e);

  test_arithmetic(e);
  test_errors(e);
  test_variables(e);
  test_functions(e);
  test_lists(e);
  test_conditionals(e);
  test_strings_and_load(e);

  lenv_del(e);
  lispy_parsers_free();

  printf("\n%d checks, %d failures\n", g_checks, g_failures);
  return g_failures == 0 ? 0 : 1;
}
