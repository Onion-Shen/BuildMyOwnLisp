#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>

#include "lispy/value.hpp"

namespace lispy {

namespace gc {
class Collector;
}

/**
 * 变量环境（作用域链）。
 *
 * 对应原版 struct lenv。每个作用域是一张 名字 -> 值 的表，外加指向
 * 父作用域的指针；查找变量时沿父链向上走。环境用 shared_ptr 管理，
 * 因为闭包会长期持有它。
 *
 * 生命周期：构造时登记到 gc::Collector，析构时注销；gc_epoch_ 是
 * 标记-清除回收器使用的“本轮是否可达”标记，宿主代码不应触碰。
 */
class Env {
public:
  explicit Env(EnvPtr parent = nullptr);
  ~Env();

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
  friend class gc::Collector;

  /// 标记-清除用的轮次标记；0 表示本轮之外（从未被标记）。
  std::size_t gc_epoch_ = 0;

  /// 把父环境与变量表移出到调用方（只由 GC 调用）。返回值由调用方先
  /// 集中保管，等所有该断开的对象都断开后再销毁——否则清理一个环境
  /// 时可能因引用计数归零在自己的成员函数里被析构。
  void gc_detach_children(EnvPtr &parent_out,
                          std::unordered_map<std::string, Value> &vars_out);

  EnvPtr parent_;
  std::unordered_map<std::string, Value> vars_;
};

} // namespace lispy
