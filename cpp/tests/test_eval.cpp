#include <catch_amalgamated.hpp>

#include "test_util.hpp"

using namespace lispy;
using lispy::test::Machine;

// ---------------------------------------------------------------- 基本求值

TEST_CASE("numbers and strings evaluate to themselves", "[eval]") {
  Machine m;
  CHECK(m.eval("42").as_number() == 42);
  CHECK(m.eval("\"hello\"").as_string() == "hello");
}

TEST_CASE("q-expressions evaluate to themselves", "[eval]") {
  Machine m;
  const Value v = m.eval("{1 2 3}");
  REQUIRE(v.is_q_expr());
  CHECK(v.items().size() == 3);
}

TEST_CASE("symbols resolve through the environment", "[eval]") {
  Machine m;
  m.eval("(def {x} 100)");
  CHECK(m.eval("x").as_number() == 100);
}

TEST_CASE("unbound symbols produce an error value", "[eval]") {
  Machine m;
  const Value v = m.eval("missing");
  REQUIRE(v.is_error());
  CHECK(v.error_message() == "Unbound Symbol 'missing'");
}

TEST_CASE("arithmetic is n-ary and nests", "[eval]") {
  Machine m;
  CHECK(m.eval("(+ 1 2)").as_number() == 3);
  CHECK(m.eval("(+ 1 2 3 4)").as_number() == 10);
  CHECK(m.eval("(- 10 3 2)").as_number() == 5);
  CHECK(m.eval("(- 5)").as_number() == -5); // 一元负号
  CHECK(m.eval("(* 2 3 4)").as_number() == 24);
  CHECK(m.eval("(/ 20 2 2)").as_number() == 5);
  CHECK(m.eval("(+ 1 (* 2 3))").as_number() == 7);
}

TEST_CASE("division by zero is an error", "[eval]") {
  Machine m;
  const Value v = m.eval("(/ 1 0)");
  REQUIRE(v.is_error());
  CHECK(v.error_message() == "Division By Zero.");
}

TEST_CASE("arithmetic rejects wrong types", "[eval]") {
  Machine m;

  const Value wrong_type = m.eval("(+ 1 \"a\")");
  REQUIRE(wrong_type.is_error());
  CHECK(wrong_type.error_message() ==
        "Function '+' passed incorrect type for argument 1. Got String, Expected Number.");

  // 注意：(+) 只有一项，按 Lisp 规则会直接返回 + 这个函数本身，
  // 并不会以零参数“调用”它。
  CHECK(m.eval("(+)").is_builtin());
}

TEST_CASE("an s-expression whose head is not a function is an error", "[eval]") {
  Machine m;
  const Value v = m.eval("(1 2)");
  REQUIRE(v.is_error());
  CHECK(v.error_message() ==
        "S-Expression starts with incorrect type. Got Number, Expected Function.");
}

TEST_CASE("empty and single-element s-expressions are handled", "[eval]") {
  Machine m;
  CHECK(m.eval("()").is_s_expr());
  CHECK(m.eval("()").items().empty());
  CHECK(m.eval("(42)").as_number() == 42);
  CHECK(m.eval("(\"x\")").as_string() == "x");
}

TEST_CASE("an empty if branch evaluates to an empty s-expression", "[eval]") {
  // 与原书一致：if 把选中的 Q-表达式分支转成 S-表达式再求值，
  // 空分支 {} 因此得到 ()（S-表达式），而不是 {}（Q-表达式）。
  Machine m;
  CHECK(m.eval("(if 1 {} {1})").is_s_expr());
  CHECK(m.eval("(if 1 {} {1})").items().empty());
}

// ---------------------------------------------------------------- 变量

TEST_CASE("def defines in the global scope", "[eval]") {
  Machine m;
  m.eval("(def {x} 100)");
  m.eval("(def {y} 200)");
  CHECK(m.eval("(+ x y)").as_number() == 300);
}

TEST_CASE("def reports non-symbol names", "[eval]") {
  Machine m;
  const Value v = m.eval("(def {1} 2)");
  REQUIRE(v.is_error());
  CHECK(v.error_message() ==
        "Function 'def' cannot define non-symbol. Got Number, Expected Symbol.");
}

TEST_CASE("def requires one value per symbol", "[eval]") {
  Machine m;

  const Value too_few = m.eval("(def {x y} 1)");
  REQUIRE(too_few.is_error());
  CHECK(too_few.error_message() ==
        "Function 'def' passed too many arguments for symbols. Got 2, Expected 1.");

  const Value too_many = m.eval("(def {x} 1 2)");
  REQUIRE(too_many.is_error());
  CHECK(too_many.error_message() ==
        "Function 'def' passed too many arguments for symbols. Got 1, Expected 2.");
}

TEST_CASE("= writes to the local scope", "[eval]") {
  Machine m;
  m.eval("(def {f} (\\ {x} {= {local} (* x 2)}))");
  CHECK_FALSE(m.eval("(f 21)").is_error());

  // local 只存在于那次调用的环境里，全局看不到。
  const Value v = m.eval("local");
  REQUIRE(v.is_error());
  CHECK(v.error_message() == "Unbound Symbol 'local'");
}

TEST_CASE("def inside a function still defines globally", "[eval]") {
  Machine m;
  m.eval("(def {g} (\\ {x} {def {from-g} x}))");
  CHECK_FALSE(m.eval("(g 7)").is_error());
  CHECK(m.eval("from-g").as_number() == 7);
}

// ---------------------------------------------------------------- lambda

TEST_CASE("lambdas can be defined and called", "[eval]") {
  Machine m;
  CHECK(m.eval("((\\ {x y} {+ x y}) 3 4)").as_number() == 7);
}

TEST_CASE("lambdas capture their defining environment (closures)", "[eval]") {
  Machine m;
  m.eval("(def {make-adder} (\\ {n} {(\\ {x} {+ x n})}))");
  m.eval("(def {add5} (make-adder 5))");
  CHECK(m.eval("(add5 3)").as_number() == 8);
  CHECK(m.eval("(add5 10)").as_number() == 15);

  // 两次调用互不干扰
  m.eval("(def {add7} (make-adder 7))");
  CHECK(m.eval("(add7 0)").as_number() == 7);
  CHECK(m.eval("(add5 0)").as_number() == 5);
}

TEST_CASE("lambdas support variadic parameters with &", "[eval]") {
  Machine m;
  m.eval("(def {pack} (\\ {x & xs} {xs}))");

  CHECK(m.eval_to_string("(pack 1)") == "{}");
  CHECK(m.eval_to_string("(pack 1 2 3)") == "{2 3}");

  const Value v = m.eval("(pack 1 2 3)");
  REQUIRE(v.items().size() == 2);
  CHECK(v.items()[0].as_number() == 2);
  CHECK(v.items()[1].as_number() == 3);
}

TEST_CASE("variadic-only lambdas are allowed", "[eval]") {
  Machine m;
  m.eval("(def {all} (\\ {& xs} {xs}))");
  // 注意：(all) 只有一项，会返回函数自身而不是调用；
  // 至少给一个实参才会真正触发调用。
  CHECK(m.eval_to_string("(all 1)") == "{1}");
  CHECK(m.eval_to_string("(all 1 2)") == "{1 2}");
}

TEST_CASE("partial application remembers bound arguments", "[eval]") {
  Machine m;
  m.eval("(def {add} (\\ {x y} {+ x y}))");
  m.eval("(def {add10} (add 10))");

  CHECK(m.eval("(add10 5)").as_number() == 15);
  CHECK(m.eval("(add10 32)").as_number() == 42);
}

TEST_CASE("the book's add-mul example works", "[eval]") {
  Machine m;
  m.eval("(def {add-mul} (\\ {x y} {+ x (* x y)}))");
  m.eval("(def {add-mul-ten} (add-mul 10))");
  CHECK(m.eval("(add-mul-ten 50)").as_number() == 510);
}

TEST_CASE("lambda arity errors are reported", "[eval]") {
  Machine m;

  const Value too_many = m.eval("((\\ {x} {x}) 1 2)");
  REQUIRE(too_many.is_error());
  CHECK(too_many.error_message() ==
        "Function passed too many arguments. Got 2, Expected 1.");

  const Value not_symbol = m.eval("(\\ {1} {1})");
  REQUIRE(not_symbol.is_error());
  CHECK(not_symbol.error_message() ==
        "Cannot define non-symbol. Got Number, Expected Symbol.");

  const Value bad_amp = m.eval("(\\ {& x y} {x})");
  REQUIRE(bad_amp.is_error());
  CHECK(bad_amp.error_message() ==
        "Function format invalid. Symbol '&' not followed by single symbol.");

  const Value wrong_type = m.eval("(\\ 1 {1})");
  REQUIRE(wrong_type.is_error());
  CHECK(wrong_type.error_message() ==
        "Function '\\' passed incorrect type for argument 0. Got Number, Expected Q-Expression.");
}

TEST_CASE("recursion works through global bindings", "[eval]") {
  Machine m;
  m.eval("(def {fact} (\\ {n} {if (== n 0) {1} {* n (fact (- n 1))}}))");
  m.eval("(def {fib} (\\ {n} {if (<= n 1) {n} {+ (fib (- n 1)) (fib (- n 2))}}))");

  CHECK(m.eval("(fact 0)").as_number() == 1);
  CHECK(m.eval("(fact 5)").as_number() == 120);
  CHECK(m.eval("(fact 10)").as_number() == 3628800);
  CHECK(m.eval("(fib 10)").as_number() == 55);
}

// ---------------------------------------------------------------- 条件

TEST_CASE("if chooses exactly one branch", "[eval]") {
  Machine m;
  CHECK(m.eval("(if 1 {10} {20})").as_number() == 10);
  CHECK(m.eval("(if 0 {10} {20})").as_number() == 20);
  CHECK(m.eval("(if -1 {10} {20})").as_number() == 10); // 非零即真
}

TEST_CASE("if evaluates branch expressions in the current environment", "[eval]") {
  Machine m;
  m.eval("(def {x} 5)");
  CHECK(m.eval("(if 1 {x} {0})").as_number() == 5);
  CHECK(m.eval("(if 0 {0} {(+ x 1)})").as_number() == 6);
}

TEST_CASE("if is lazy: the unused branch is never evaluated", "[eval]") {
  Machine m;
  CHECK(m.eval("(if 1 {42} {error \"boom\"})").as_number() == 42);
  CHECK(m.eval("(if 0 {error \"boom\"} {42})").as_number() == 42);
}

TEST_CASE("if validates its arguments", "[eval]") {
  Machine m;

  const Value wrong = m.eval("(if {1} {1} {2})");
  REQUIRE(wrong.is_error());
  CHECK(wrong.error_message() ==
        "Function 'if' passed incorrect type for argument 0. Got Q-Expression, Expected Number.");

  const Value count = m.eval("(if 1 {1})");
  REQUIRE(count.is_error());
  CHECK(count.error_message() ==
        "Function 'if' passed incorrect number of arguments. Got 2, Expected 3.");
}

// ---------------------------------------------------------------- 比较与相等

TEST_CASE("ordering comparisons return 0 or 1", "[eval]") {
  Machine m;
  CHECK(m.eval("(> 3 2)").as_number() == 1);
  CHECK(m.eval("(> 2 3)").as_number() == 0);
  CHECK(m.eval("(< 2 3)").as_number() == 1);
  CHECK(m.eval("(>= 3 3)").as_number() == 1);
  CHECK(m.eval("(<= 4 3)").as_number() == 0);
}

TEST_CASE("equality works across value types", "[eval]") {
  Machine m;
  CHECK(m.eval("(== 1 1)").as_number() == 1);
  CHECK(m.eval("(== 1 2)").as_number() == 0);
  CHECK(m.eval("(== \"a\" \"a\")").as_number() == 1);
  CHECK(m.eval("(== 1 \"1\")").as_number() == 0);
  CHECK(m.eval("(== {1 2} {1 2})").as_number() == 1);
  CHECK(m.eval("(== {1 2} {1 3})").as_number() == 0);
  CHECK(m.eval("(!= 1 2)").as_number() == 1);
  CHECK(m.eval("(!= 1 1)").as_number() == 0);
}

TEST_CASE("functions compare structurally", "[eval]") {
  Machine m;
  CHECK(m.eval("(== (\\ {x} {x}) (\\ {x} {x}))").as_number() == 1);
  // 与原版一致：参数名参与比较，环境不参与。
  CHECK(m.eval("(== (\\ {x} {x}) (\\ {y} {y}))").as_number() == 0);
  CHECK(m.eval("(== (\\ {x} {x}) (\\ {x} {1}))").as_number() == 0);
  CHECK(m.eval("(== + +)").as_number() == 1);
  CHECK(m.eval("(== + -)").as_number() == 0);
}

TEST_CASE("comparisons validate their arguments", "[eval]") {
  Machine m;

  const Value count = m.eval("(> 1)");
  REQUIRE(count.is_error());
  CHECK(count.error_message() ==
        "Function '>' passed incorrect number of arguments. Got 1, Expected 2.");

  const Value type = m.eval("(< \"a\" 1)");
  REQUIRE(type.is_error());
  CHECK(type.error_message() ==
        "Function '<' passed incorrect type for argument 0. Got String, Expected Number.");
}

// ---------------------------------------------------------------- 函数即值

TEST_CASE("builtins and lambdas are first-class values", "[eval]") {
  Machine m;
  m.eval("(def {plus} +)");
  CHECK(m.eval("(plus 1 2)").as_number() == 3);
}
