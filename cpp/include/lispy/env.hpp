#pragma once

#include <memory>
#include <optional>
#include <string>
#include <unordered_map>

#include "lispy/value.hpp"

namespace lispy {

/**
 * 变量环境（作用域链）。
 *
 * 对应原版 struct lenv。每个作用域是一张 名字 -> 值 的表，外加指向
 * 父作用域的指针；查找变量时沿父链向上走。环境用 shared_ptr 管理，
 * 因为闭包会长期持有它。
 */
class Env {
public:
  explicit Env(EnvPtr parent = nullptr) : parent_(std::move(parent)) {}

  Env(const Env &) = delete;
  Env &operator=(const Env &) = delete;

  /// 沿作用域链查找变量；找不到返回 std::nullopt。
  std::optional<Value> lookup(const std::string &name) const;

  /// 在当前作用域定义/覆盖变量（对应原版的 lenv_put，即 `=` 的语义）。
  void define(const std::string &name, Value value);

  /// 在根作用域定义变量（对应原版的 lenv_def，即 `def` 的语义）。
  void define_global(const std::string &name, Value value);

  const EnvPtr &parent() const { return parent_; }

private:
  EnvPtr parent_;
  std::unordered_map<std::string, Value> vars_;
};

} // namespace lispy
