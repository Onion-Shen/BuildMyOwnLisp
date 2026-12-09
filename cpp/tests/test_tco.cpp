#include <catch_amalgamated.hpp>

#include "test_util.hpp"

using namespace lispy;
using lispy::test::Machine;

// ---------------------------------------------------------------- 尾调用优化
//
// 判定标准：尾递归的深度只受堆/时间限制，不应随递归次数线性增长 C++ 栈。
// 这些用例的递归深度都远超默认栈能承受的帧数；如果 TCO 失效，会直接崩溃。

TEST_CASE("tail recursion runs without growing the stack", "[tco]") {
  Machine m;
  m.eval("(def {sum} (\\ {n acc} {if (== n 0) {acc} {(sum (- n 1) (+ acc n))}}))");

  CHECK(m.eval("(sum 100000 0)").as_number() == 5000050000L);
}

TEST_CASE("tail calls work for mutually recursive functions", "[tco]") {
  Machine m;
  m.eval("(def {even} (\\ {n} {if (== n 0) {1} {(odd (- n 1))}}))");
  m.eval("(def {odd} (\\ {n} {if (== n 0) {0} {(even (- n 1))}}))");

  CHECK(m.eval("(even 100000)").as_number() == 1);
  CHECK(m.eval("(even 100001)").as_number() == 0);
  CHECK(m.eval("(odd 99999)").as_number() == 1);
}

TEST_CASE("tail calls through a computed condition are optimized", "[tco]") {
  Machine m;
  // 条件不是字面量，而是 (> n 0)；走的是 if 的尾位置特判。
  m.eval("(def {countdown} (\\ {n} {if (> n 0) {(countdown (- n 1))} {0}}))");

  CHECK(m.eval("(countdown 50000)").as_number() == 0);
}

TEST_CASE("tail calls through eval are optimized", "[tco]") {
  Machine m;
  // eval 的参数由 join 动态拼出：{go (- n 1)}。
  m.eval("(def {go} (\\ {n} {if (== n 0) {0} {eval (join {go} {(- n 1)})}}))");

  CHECK(m.eval("(go 20000)").as_number() == 0);
}

TEST_CASE("tail calls do not accumulate environments on the heap", "[tco][gc]") {
  Machine m;
  m.collect(); // 清掉之前用例留下的垃圾，计数才有可比性

  m.eval("(def {sum} (\\ {n acc} {if (== n 0) {acc} {(sum (- n 1) (+ acc n))}}))");

  const std::size_t envs_before = gc::collector().live_envs();
  CHECK(m.eval("(sum 1000 0)").as_number() == 500500);

  // 每次尾调用都会换环境；旧环境没有别的引用，应被引用计数立即释放。
  CHECK(gc::collector().live_envs() == envs_before);
  CHECK(m.collect() == 0);
}

TEST_CASE("non-tail recursion still returns correct results", "[tco]") {
  Machine m;
  m.eval("(def {fact} (\\ {n} {if (== n 0) {1} {* n (fact (- n 1))}}))");

  CHECK(m.eval("(fact 0)").as_number() == 1);
  CHECK(m.eval("(fact 10)").as_number() == 3628800);

  // 非尾递归的求和：(* 2 (sum-to ...)) 的结果要用完才返回。
  m.eval("(def {sum-to} (\\ {n} {if (== n 0) {0} {+ n (sum-to (- n 1))}}))");
  CHECK(m.eval("(sum-to 100)").as_number() == 5050);
}

TEST_CASE("if and eval keep their original errors", "[tco]") {
  Machine m;

  const Value count = m.eval("(if 1 {2})");
  REQUIRE(count.is_error());
  CHECK(count.error_message() ==
        "Function 'if' passed incorrect number of arguments. Got 2, Expected 3.");

  const Value type = m.eval("(if 1 2 3)");
  REQUIRE(type.is_error());
  CHECK(type.error_message() ==
        "Function 'if' passed incorrect type for argument 1. Got Number, "
        "Expected Q-Expression.");

  const Value eval_type = m.eval("(eval 1)");
  REQUIRE(eval_type.is_error());
  CHECK(eval_type.error_message() ==
        "Function 'eval' passed incorrect type for argument 0. Got Number, "
        "Expected Q-Expression.");
}

TEST_CASE("shadowing if disables the tail-position special case", "[tco]") {
  Machine m;
  // 用户把 if 重新定义成普通函数后，求值器必须尊重新定义。
  m.eval("(def {if} (\\ {a b c} {42}))");

  CHECK(m.eval("(if 1 {2} {3})").as_number() == 42);
  // 实参仍然是先求值的（与内建 if 不同，这是普通函数调用）。
  CHECK(m.eval("(if (+ 1 1) {2} {3})").as_number() == 42);
}
