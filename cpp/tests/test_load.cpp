#include <catch_amalgamated.hpp>

#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <vector>

#include "test_util.hpp"

using namespace lispy;
using lispy::test::Machine;

TEST_CASE("loading a missing file returns an error", "[load]") {
  Machine m;
  const Value v = m.eval("(load \"/definitely/not/here.lisp\")");

  REQUIRE(v.is_error());
  CHECK(v.error_message().find("Could not load Library") != std::string::npos);
}

TEST_CASE("load validates its argument", "[load]") {
  Machine m;

  const Value count = m.eval("(load \"a\" \"b\")");
  REQUIRE(count.is_error());
  CHECK(count.error_message() ==
        "Function 'load' passed incorrect number of arguments. Got 2, Expected 1.");

  const Value type = m.eval("(load 1)");
  REQUIRE(type.is_error());
  CHECK(type.error_message() ==
        "Function 'load' passed incorrect type for argument 0. Got Number, Expected String.");
}

TEST_CASE("examples/stdlib.lisp defines reusable functions", "[load]") {
  Machine m;

  const std::string path = std::string(LISPY_EXAMPLES_DIR) + "/stdlib.lisp";
  const Value loaded = m.eval(std::format("(load \"{}\")", path));
  REQUIRE_FALSE(loaded.is_error());

  CHECK(m.eval("(fact 6)").as_number() == 720);
  CHECK(m.eval("(fib 10)").as_number() == 55);

  std::vector<Value> expected;
  for (long i = 1; i <= 5; ++i) expected.push_back(Value::number(i));
  CHECK(m.eval("(range 1 5)") == Value::qexpr(std::move(expected)));
}

TEST_CASE("a syntax error in a file is reported with the parse location", "[load]") {
  const std::filesystem::path path =
      std::filesystem::temp_directory_path() / "lispy_bad_parse_test.lisp";
  {
    std::ofstream out(path);
    out << "(+ 1\n";
  }

  Machine m;
  const Value v = m.eval(std::format("(load \"{}\")", path.string()));

  REQUIRE(v.is_error());
  CHECK(v.error_message().find("Could not load Library") != std::string::npos);
  CHECK(v.error_message().find("unclosed") != std::string::npos);

  std::filesystem::remove(path);
}

TEST_CASE("runtime errors in a file are printed but do not stop the load", "[load]") {
  const std::filesystem::path path =
      std::filesystem::temp_directory_path() / "lispy_runtime_error_test.lisp";
  {
    std::ofstream out(path);
    out << "(def {v} 1)\n"
        << "(error \"boom\")\n"
        << "(def {w} 2)\n";
  }

  Machine m;
  const std::string stderr_text = test::capture_stderr([&] {
    const Value v = m.eval(std::format("(load \"{}\")", path.string()));
    CHECK_FALSE(v.is_error());
  });

  CHECK(stderr_text.find("Error: boom") != std::string::npos);

  // 出错表达式之后的定义依然生效。
  CHECK(m.eval("v").as_number() == 1);
  CHECK(m.eval("w").as_number() == 2);

  std::filesystem::remove(path);
}
