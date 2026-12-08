#include <catch_amalgamated.hpp>

#include "lispy/parser.hpp"

using namespace lispy;

// ---------------------------------------------------------------- 基本 token

TEST_CASE("numbers, symbols and strings are parsed", "[parser]") {
  const auto exprs = parse("42 -7 abc + - foo-bar");

  REQUIRE(exprs.size() == 6);
  CHECK(exprs[0].as_number() == 42);
  CHECK(exprs[1].as_number() == -7); // "-7" 视为负数
  CHECK(exprs[2].as_symbol() == "abc");
  CHECK(exprs[3].as_symbol() == "+");
  CHECK(exprs[4].as_symbol() == "-"); // 单独的 "-" 是符号
  CHECK(exprs[5].as_symbol() == "foo-bar");
}

TEST_CASE("all documented symbol characters are accepted", "[parser]") {
  const auto exprs = parse("+ - * / \\ = < > ! & == <= >= _x x1");

  const char *expected[] = {"+", "-", "*", "/", "\\", "=", "<", ">", "!",
                            "&", "==", "<=", ">=", "_x", "x1"};
  REQUIRE(exprs.size() == std::size(expected));
  for (std::size_t i = 0; i < std::size(expected); ++i) {
    CHECK(exprs[i].is_symbol());
    CHECK(exprs[i].as_symbol() == expected[i]);
  }
}

TEST_CASE("strings support escapes", "[parser]") {
  const auto exprs = parse(R"("hello" "a\nb" "say \"hi\"" "back\\slash" "tab\there")");

  REQUIRE(exprs.size() == 5);
  CHECK(exprs[0].as_string() == "hello");
  CHECK(exprs[1].as_string() == "a\nb");
  CHECK(exprs[2].as_string() == "say \"hi\"");
  CHECK(exprs[3].as_string() == "back\\slash");
  CHECK(exprs[4].as_string() == "tab\there");
}

TEST_CASE("strings may contain raw newlines", "[parser]") {
  const auto exprs = parse("\"line1\nline2\"");
  REQUIRE(exprs.size() == 1);
  CHECK(exprs[0].as_string() == "line1\nline2");
}

TEST_CASE("comments are skipped like whitespace", "[parser]") {
  const auto exprs = parse("; leading comment\n42 ; trailing\n; only\n");

  REQUIRE(exprs.size() == 1);
  CHECK(exprs[0].as_number() == 42);
}

TEST_CASE("an empty or comment-only source parses to nothing", "[parser]") {
  CHECK(parse("").empty());
  CHECK(parse("   \n\t  ").empty());
  CHECK(parse("; nothing here\n; at all").empty());
}

// ---------------------------------------------------------------- 括号结构

TEST_CASE("nested sexpr and qexpr parse into a tree", "[parser]") {
  const auto exprs = parse("(1 (2 3) {4 (5)})");

  REQUIRE(exprs.size() == 1);
  const Value &root = exprs[0];
  REQUIRE(root.is_s_expr());
  REQUIRE(root.items().size() == 3);

  CHECK(root.items()[0].as_number() == 1);

  REQUIRE(root.items()[1].is_s_expr());
  REQUIRE(root.items()[1].items().size() == 2);
  CHECK(root.items()[1].items()[1].as_number() == 3);

  REQUIRE(root.items()[2].is_q_expr());
  REQUIRE(root.items()[2].items().size() == 2);
  CHECK(root.items()[2].items()[0].as_number() == 4);
  CHECK(root.items()[2].items()[1].is_s_expr());
}

TEST_CASE("empty containers are allowed", "[parser]") {
  const auto exprs = parse("() {}");

  REQUIRE(exprs.size() == 2);
  CHECK(exprs[0].is_s_expr());
  CHECK(exprs[0].items().empty());
  CHECK(exprs[1].is_q_expr());
  CHECK(exprs[1].items().empty());
}

TEST_CASE("multiple top-level expressions are returned in order", "[parser]") {
  const auto exprs = parse("1 (+ 2 3) {4}");

  REQUIRE(exprs.size() == 3);
  CHECK(exprs[0].as_number() == 1);
  CHECK(exprs[1].is_s_expr());
  CHECK(exprs[2].is_q_expr());
}

// ---------------------------------------------------------------- 错误情况

TEST_CASE("unclosed containers report their opening position", "[parser]") {
  try {
    parse("(+ 1\n 2");
    FAIL("expected ParseError");
  } catch (const ParseError &e) {
    CHECK(std::string(e.what()).find("unclosed '('") != std::string::npos);
    CHECK(std::string(e.what()).find("opened at 1:1") != std::string::npos);
  }

  CHECK_THROWS_AS(parse("{1 2"), ParseError);
}

TEST_CASE("stray closing brackets are rejected", "[parser]") {
  CHECK_THROWS_AS(parse(")"), ParseError);
  CHECK_THROWS_AS(parse("{1)"), ParseError);
  CHECK_THROWS_AS(parse("(1}"), ParseError);
}

TEST_CASE("unterminated strings are rejected", "[parser]") {
  CHECK_THROWS_AS(parse("\"abc"), ParseError);
  CHECK_THROWS_AS(parse("\"abc\\"), ParseError);
}

TEST_CASE("unknown escape sequences are rejected", "[parser]") {
  try {
    parse(R"("a\qb")");
    FAIL("expected ParseError");
  } catch (const ParseError &e) {
    CHECK(std::string(e.what()).find("unknown escape sequence") != std::string::npos);
  }
}

TEST_CASE("numbers glued to symbols are rejected", "[parser]") {
  try {
    parse("12abc");
    FAIL("expected ParseError");
  } catch (const ParseError &e) {
    CHECK(std::string(e.what()).find("invalid number") != std::string::npos);
  }

  CHECK_THROWS_AS(parse("-5x"), ParseError);
}

TEST_CASE("numbers that overflow long are rejected", "[parser]") {
  CHECK_THROWS_AS(parse("999999999999999999999999999999"), ParseError);
}

TEST_CASE("unexpected characters are rejected", "[parser]") {
  CHECK_THROWS_AS(parse("@"), ParseError);
  CHECK_THROWS_AS(parse("(1 . 2)"), ParseError);
}
