#pragma once

#include <cstddef>
#include <unordered_set>

#include "lispy/value.hpp"

namespace lispy {
class Env;
struct Function;
} // namespace lispy

namespace lispy::gc {

/**
 * 简单的标记-清除（mark-sweep）循环回收器。
 *
 * 背景：程序用 shared_ptr 做引用计数，环形结构永远到不了 0。
 * 解释器里最典型的环是：
 *
 *     Env.vars_["f"] -> Value -> shared_ptr<Function> -> Function::env -> Env
 *
 * 只要函数对象被保存在它自己捕获的环境里（递归定义、返回的局部闭包等），
 * 就会形成这种环，shared_ptr 无能为力。
 *
 * 本回收器只处理“不可达的环”，不替代引用计数：
 *
 *   1. 每个 Env / Function 构造时登记、析构时注销（见 add_/remove_）；
 *   2. collect(root) 先把 root 可达的对象打上本轮标记；
 *   3. 没被标记的对象就是垃圾，清空它们内部的 shared_ptr（parent_/vars_/
 *      body/env），环被打断后引用计数归零，析构函数随即执行。
 *
 * 安全点契约：collect 只能在没有“宿主侧持有的 Value”时调用。
 * 求值过程中 C++ 栈上的 Value 不是根，如果此时收集，会把只在栈上的
 * 函数/环境误判为垃圾。因此收集点固定在 REPL 每行求值完成之后；
 * 测试里由 Machine::collect() 显式触发。解释器本身是单线程的，
 * 注册表不加锁。
 */
class Collector {
public:
  void add_env(Env *env);
  void remove_env(Env *env);
  void add_function(Function *fn);
  void remove_function(Function *fn);

  /// 从 root 出发标记，然后断开所有不可达对象；返回本轮实际回收的对象数。
  std::size_t collect(const EnvPtr &root);

  /// 当前登记在册的对象数（测试用来确认没有泄漏）。
  std::size_t live_envs() const;
  std::size_t live_functions() const;

private:
  void mark_env(Env *env);
  void mark_function(Function *fn);
  void mark_value(const Value &value);

  std::unordered_set<Env *> envs_;
  std::unordered_set<Function *> fns_;
  std::size_t epoch_ = 0;
};

/// 进程内唯一的回收器（故意用 new 泄漏，避开静态析构顺序问题）。
Collector &collector();

/// 等价于 collector().collect(root) 的便捷入口。
std::size_t collect(const EnvPtr &root);

} // namespace lispy::gc
