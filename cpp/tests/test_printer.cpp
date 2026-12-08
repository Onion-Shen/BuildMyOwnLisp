#include <catch_amalgamated.hpp>

#include "lispy/printer.hpp"
#include "test_util.hpp"

using namespace lispy;
using lispy::test::Machine;

TEST_CASE("numbers and symbols print plainly", "[printer]") {
  CHECK(to_string(Value::number(42)) == "42");
  CHECK(to_string(Value::number(-7)) == "-7");
  CHECK(to_string(Value::symbol("foo-bar")) == "foo-bar");
}

TEST_CASE("strings are quoted and escaped when printed", "[printer]") {
  CHECK(to_string(Value::string("hello")) == "\"hello\"");
  CHECK(to_string(Value::string("a\nb")) == R"("a\nb")");
  CHECK(to_string(Value::string("say \"hi\"")) == R"("say \"hi\"")");
  CHECK(to_string(Value::string("back\\slash")) == R"("back\\slash")");
  CHECK(to_string(Value::string("tab\there")) == R"("tab\there")");
}

TEST_CASE("expressions print with spaces between items", "[printer]") {
  const Value sexpr = Value::sexpr({Value::number(1), Value::symbol("+"), Value::number(2)});
  CHECK(to_string(sexpr) == "(1 + 2)");

  // 原版 head 的结果是 {1}，这里检查两个元素之间的空格。
  const Value qexpr = Value::qexpr({Value::number(1), Value::number(2)});
  CHECK(to_string(qexpr) == "{1 2}");

  CHECK(to_string(Value::sexpr()) == "()");
  CHECK(to_string(Value::qexpr()) == "{}");
}

TEST_CASE("nested expressions print recursively", "[printer]") {
  Machine m;
  // Q-表达式不会被求值，因此内部的 (+ 1 2) 原样打印。
  CHECK(m.eval_to_string("{(+ 1 2) {3 4}}") == "{(+ 1 2) {3 4}}");
  CHECK(m.eval_to_string("(+ 1 (* 2 3))") == "7");
}

TEST_CASE("lambdas print in the original notation", "[printer]") {
  Machine m;
  CHECK(m.eval_to_string("(\\ {x y} {+ x y})") == "(\\ {x y} {+ x y})");
  CHECK(m.eval_to_string("(\\ {x & xs} {xs})") == "(\\ {x & xs} {xs})");
}

TEST_CASE("builtins print as <builtin>", "[printer]") {
  Machine m;
  CHECK(m.eval_to_string("+") == "<builtin>");
}

TEST_CASE("errors print with an Error prefix", "[printer]") {
  CHECK(to_string(Value::error("boom")) == "Error: boom");

  Machine m;
  CHECK(m.eval_to_string("(head {})") == "Error: Function 'head' passed {} for argument 0.");
}
