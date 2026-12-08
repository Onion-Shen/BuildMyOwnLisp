#include <catch_amalgamated.hpp>

#include "test_util.hpp"

using namespace lispy;
using lispy::test::Machine;

// ---------------------------------------------------------------- list

TEST_CASE("list builds a q-expression from evaluated arguments", "[builtins]") {
  Machine m;
  CHECK(m.eval_to_string("(list 1 2 3)") == "{1 2 3}");
  CHECK(m.eval_to_string("(list (+ 1 1) \"x\")") == "{2 \"x\"}");

  // 注意：(list) 只有一项，会返回 list 函数自身，而不是调用它。
  CHECK(m.eval("(list)").is_builtin());
}

// ---------------------------------------------------------------- head / tail

TEST_CASE("head returns the first element", "[builtins]") {
  Machine m;
  CHECK(m.eval_to_string("(head {1 2 3})") == "{1}");
  CHECK(m.eval_to_string("(head (list 7))") == "{7}");
}

TEST_CASE("head validates its argument", "[builtins]") {
  Machine m;

  const Value count = m.eval("(head {1} {2})");
  REQUIRE(count.is_error());
  CHECK(count.error_message() ==
        "Function 'head' passed incorrect number of arguments. Got 2, Expected 1.");

  const Value type = m.eval("(head 1)");
  REQUIRE(type.is_error());
  CHECK(type.error_message() ==
        "Function 'head' passed incorrect type for argument 0. Got Number, Expected Q-Expression.");

  const Value empty = m.eval("(head {})");
  REQUIRE(empty.is_error());
  CHECK(empty.error_message() == "Function 'head' passed {} for argument 0.");
}

TEST_CASE("tail drops the first element", "[builtins]") {
  Machine m;
  CHECK(m.eval_to_string("(tail {1 2 3})") == "{2 3}");
  CHECK(m.eval_to_string("(tail {1})") == "{}");
}

TEST_CASE("tail validates its argument", "[builtins]") {
  Machine m;

  const Value type = m.eval("(tail \"x\")");
  REQUIRE(type.is_error());
  CHECK(type.error_message() ==
        "Function 'tail' passed incorrect type for argument 0. Got String, Expected Q-Expression.");

  const Value empty = m.eval("(tail {})");
  REQUIRE(empty.is_error());
  CHECK(empty.error_message() == "Function 'tail' passed {} for argument 0.");
}

// ---------------------------------------------------------------- join

TEST_CASE("join concatenates q-expressions", "[builtins]") {
  Machine m;
  CHECK(m.eval_to_string("(join {1 2} {3} {4 5})") == "{1 2 3 4 5}");
  CHECK(m.eval_to_string("(join {1})") == "{1}");
  CHECK(m.eval_to_string("(join {} {})") == "{}");
}

TEST_CASE("join validates its arguments", "[builtins]") {
  Machine m;

  const Value type = m.eval("(join {1} 2)");
  REQUIRE(type.is_error());
  CHECK(type.error_message() ==
        "Function 'join' passed incorrect type for argument 1. Got Number, Expected Q-Expression.");
}

// ---------------------------------------------------------------- eval

TEST_CASE("eval turns a q-expression into code", "[builtins]") {
  Machine m;
  CHECK(m.eval("(eval {+ 1 2})").as_number() == 3);
  CHECK(m.eval("(eval {if 1 {10} {20}})").as_number() == 10);

  // 代码即数据：动态拼出一个函数调用。
  CHECK(m.eval("(eval (list + 1 2))").as_number() == 3);
}

TEST_CASE("eval validates its argument", "[builtins]") {
  Machine m;

  const Value type = m.eval("(eval 1)");
  REQUIRE(type.is_error());
  CHECK(type.error_message() ==
        "Function 'eval' passed incorrect type for argument 0. Got Number, Expected Q-Expression.");

  const Value count = m.eval("(eval {1} {2})");
  REQUIRE(count.is_error());
  CHECK(count.error_message() ==
        "Function 'eval' passed incorrect number of arguments. Got 2, Expected 1.");
}

// ---------------------------------------------------------------- print / error

TEST_CASE("print writes its arguments and returns ()", "[builtins]") {
  Machine m;

  const std::string out = test::capture_stdout([&] {
    const Value v = m.eval("(print \"hi\" 42 {1 2})");
    CHECK(v.is_s_expr());
    CHECK(v.items().empty());
  });

  // 每个参数后跟一个空格，最后换行（与原版一致）。
  CHECK(out == "\"hi\" 42 {1 2} \n");
}

TEST_CASE("error constructs an error value from a string", "[builtins]") {
  Machine m;

  const Value v = m.eval("(error \"boom\")");
  REQUIRE(v.is_error());
  CHECK(v.error_message() == "boom");

  const Value type = m.eval("(error 1)");
  REQUIRE(type.is_error());
  CHECK(type.error_message() ==
        "Function 'error' passed incorrect type for argument 0. Got Number, Expected String.");
}
