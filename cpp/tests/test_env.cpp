#include <catch_amalgamated.hpp>

#include "lispy/env.hpp"

using namespace lispy;

TEST_CASE("variables can be defined and looked up", "[env]") {
  const auto env = std::make_shared<Env>();
  env->define("x", Value::number(1));

  const auto found = env->lookup("x");
  REQUIRE(found.has_value());
  CHECK(found->as_number() == 1);
}

TEST_CASE("unknown variables are reported as missing", "[env]") {
  const auto env = std::make_shared<Env>();
  CHECK_FALSE(env->lookup("nope").has_value());
}

TEST_CASE("define overwrites only the current scope", "[env]") {
  const auto root = std::make_shared<Env>();
  root->define("x", Value::number(1));

  const auto child = std::make_shared<Env>(root);
  child->define("x", Value::number(2));

  CHECK(child->lookup("x")->as_number() == 2); // 子作用域看到新值
  CHECK(root->lookup("x")->as_number() == 1);  // 父作用域不受影响
}

TEST_CASE("lookup walks up the parent chain", "[env]") {
  const auto root = std::make_shared<Env>();
  root->define("x", Value::number(1));

  const auto child = std::make_shared<Env>(root);
  const auto grandchild = std::make_shared<Env>(child);

  REQUIRE(grandchild->lookup("x").has_value());
  CHECK(grandchild->lookup("x")->as_number() == 1);
}

TEST_CASE("define_global always writes to the root scope", "[env]") {
  const auto root = std::make_shared<Env>();
  const auto child = std::make_shared<Env>(root);
  const auto grandchild = std::make_shared<Env>(child);

  grandchild->define_global("g", Value::number(9));

  // 根作用域持有定义；子作用域通过父链也能查到。
  REQUIRE(root->lookup("g").has_value());
  CHECK(root->lookup("g")->as_number() == 9);
  CHECK(grandchild->lookup("g")->as_number() == 9);
}
