#include "lispy/gc.hpp"

#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "lispy/env.hpp"

namespace lispy::gc {

void Collector::add_env(Env *env) { envs_.insert(env); }

void Collector::remove_env(Env *env) { envs_.erase(env); }

void Collector::add_function(Function *fn) { fns_.insert(fn); }

void Collector::remove_function(Function *fn) { fns_.erase(fn); }

std::size_t Collector::live_envs() const { return envs_.size(); }

std::size_t Collector::live_functions() const { return fns_.size(); }

void Collector::mark_env(Env *env)
{
  // env 可能为空（根环境没有父环境）。
  if (!env || env->gc_epoch_ == epoch_) return;
  env->gc_epoch_ = epoch_;

  mark_env(env->parent_.get());
  for (const auto &[name, value] : env->vars_)
  {
    (void)name;
    mark_value(value);
  }
}

void Collector::mark_function(Function *fn)
{
  if (!fn || fn->gc_epoch == epoch_) return;
  fn->gc_epoch = epoch_;

  mark_env(fn->env.get());
  mark_value(fn->body);
}

void Collector::mark_value(const Value &value)
{
  if (value.is_function())
  {
    // as_function() 返回的就是 shared_ptr 指向的那个对象，取地址即可
    // 与注册表里的裸指针对应。
    mark_function(const_cast<Function *>(&value.as_function()));
  }
  else if (value.is_expression())
  {
    for (const Value &item : value.items()) mark_value(item);
  }
  // 数字、符号、字符串、错误、内建函数不含指向 Env/Function 的引用。
}

std::size_t Collector::collect(const EnvPtr &root)
{
  // 新一轮标记：epoch 自增，所有对象暂时视为未标记。
  ++epoch_;
  if (root) mark_env(root.get());

  // 先记录候选垃圾，再统一清理。清理会级联触发析构（析构会修改注册表），
  // 所以不能在遍历注册表的同时清理；快照 + 成员检查能安全处理级联。
  std::vector<Env *> dead_envs;
  dead_envs.reserve(envs_.size());
  for (Env *env : envs_)
  {
    if (env->gc_epoch_ != epoch_) dead_envs.push_back(env);
  }

  std::vector<Function *> dead_fns;
  dead_fns.reserve(fns_.size());
  for (Function *fn : fns_)
  {
    if (fn->gc_epoch != epoch_) dead_fns.push_back(fn);
  }

  const std::size_t before = envs_.size() + fns_.size();

  {
    // 关键细节：先把垃圾对象的内部引用“搬”进局部容器。搬运（move）
    // 不会改变引用计数，因此不会在对象的成员函数执行期间把它自己析构；
    // 等所有对象都断开后，容器析构时引用计数才清零，级联析构随之发生。
    // 若直接 clear()/reset()，可能刚清空一个 Env 就把它自己析构掉，
    // 随后在其成员函数里继续访问已释放的内存。
    std::vector<EnvPtr> orphan_parents(dead_envs.size());
    std::vector<std::unordered_map<std::string, Value>> orphan_vars(dead_envs.size());
    for (std::size_t i = 0; i < dead_envs.size(); ++i)
    {
      if (envs_.contains(dead_envs[i]))
      {
        dead_envs[i]->gc_detach_children(orphan_parents[i], orphan_vars[i]);
      }
    }

    std::vector<EnvPtr> orphan_fn_envs(dead_fns.size());
    std::vector<Value> orphan_bodies(dead_fns.size(), Value::sexpr());
    for (std::size_t i = 0; i < dead_fns.size(); ++i)
    {
      if (fns_.contains(dead_fns[i]))
      {
        dead_fns[i]->gc_detach_children(orphan_fn_envs[i], orphan_bodies[i]);
      }
    }
  }

  return before - (envs_.size() + fns_.size());
}

Collector &collector()
{
  // 故意泄漏：回收器要活得比任何 Environment/Function 更久。
  static Collector *instance = new Collector();
  return *instance;
}

std::size_t collect(const EnvPtr &root) { return collector().collect(root); }

} // namespace lispy::gc
