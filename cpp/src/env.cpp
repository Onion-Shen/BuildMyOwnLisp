#include "lispy/env.hpp"

#include <utility>

namespace lispy {

std::optional<Value> Env::lookup(const std::string &name) const
{
  // 先找当前作用域，再沿父链递归向上。
  if (auto it = vars_.find(name); it != vars_.end()) return it->second;
  if (parent_) return parent_->lookup(name);
  return std::nullopt;
}

void Env::define(const std::string &name, Value value)
{
  // `=` 的语义：只在当前作用域定义/覆盖，不触碰父作用域。
  vars_.insert_or_assign(name, std::move(value));
}

void Env::define_global(const std::string &name, Value value)
{
  // `def` 的语义：一直走到根作用域再定义，因此全局可见。
  if (parent_)
  {
    parent_->define_global(name, std::move(value));
  }
  else
  {
    define(name, std::move(value));
  }
}

} // namespace lispy
