#include "lispy/value.hpp"

#include <stdexcept>
#include <utility>

#include "lispy/gc.hpp"

namespace lispy {

Function::Function(std::vector<std::string> params_, std::optional<std::string> rest_,
                   Value body_, EnvPtr env_)
    : params(std::move(params_)), rest(std::move(rest_)), body(std::move(body_)),
      env(std::move(env_))
{
  gc::collector().add_function(this);
}

Function::~Function() { gc::collector().remove_function(this); }

void Function::gc_detach_children(EnvPtr &env_out, Value &body_out)
{
  env_out = std::move(env);
  body_out = std::move(body);
}

Value Value::lambda(std::vector<std::string> params,
                    std::optional<std::string> rest,
                    Value body,
                    EnvPtr env)
{
  // 必须在最终对象上就地构造：make_shared 会直接调用 Function 的构造函数，
  // 从而完成登记。若先建临时对象再拷贝（而拷贝已被禁止），注册表里保存的
  // 就是临时对象的地址，GC 永远找不到真正的函数对象。
  return Value(std::make_shared<Function>(std::move(params), std::move(rest),
                                          std::move(body), std::move(env)));
}

Value Value::builtin(std::shared_ptr<Builtin> fn)
{
  return Value(std::move(fn));
}

std::string Value::type_name() const
{
  if (is_number()) return "Number";
  if (is_symbol()) return "Symbol";
  if (is_string()) return "String";
  if (is_error()) return "Error";
  if (is_function()) return "Function";
  if (is_builtin()) return "Function";
  if (is_s_expr()) return "S-Expression";
  if (is_q_expr()) return "Q-Expression";
  // variant 的可选类型是封闭的，理论上到不了这里。
  throw std::logic_error("Value holds an unknown alternative");
}

namespace {

/// 取出 S/Q 表达式共有的 items 容器；若当前不是表达式则抛异常。
/// （调用方应先通过 is_expression() 判断类型。）
std::vector<Value> &items_of(Value::Payload &payload)
{
  if (auto *se = std::get_if<Value::SExpr>(&payload)) return se->items;
  if (auto *qe = std::get_if<Value::QExpr>(&payload)) return qe->items;
  throw std::logic_error("items() called on a non-expression value");
}

} // namespace

const std::vector<Value> &Value::items() const
{
  if (const auto *se = std::get_if<SExpr>(&payload_)) return se->items;
  if (const auto *qe = std::get_if<QExpr>(&payload_)) return qe->items;
  throw std::logic_error("items() called on a non-expression value");
}

std::vector<Value> &Value::items()
{
  return items_of(payload_);
}

bool operator==(const Value &lhs, const Value &rhs)
{
  if (lhs.is_number() && rhs.is_number()) return lhs.as_number() == rhs.as_number();
  if (lhs.is_symbol() && rhs.is_symbol()) return lhs.as_symbol() == rhs.as_symbol();
  if (lhs.is_string() && rhs.is_string()) return lhs.as_string() == rhs.as_string();
  if (lhs.is_error() && rhs.is_error()) return lhs.error_message() == rhs.error_message();
  if (lhs.is_s_expr() && rhs.is_s_expr()) return lhs.items() == rhs.items();
  if (lhs.is_q_expr() && rhs.is_q_expr()) return lhs.items() == rhs.items();

  // 内建函数按名字比较：两次 install_builtins 会创建不同的对象，
  // 但它们代表同一个函数。
  if (lhs.is_builtin() && rhs.is_builtin())
  {
    return lhs.as_builtin().name == rhs.as_builtin().name;
  }

  // 用户函数比较参数表和函数体（与原版 lval_eq 一致，忽略环境）。
  if (lhs.is_function() && rhs.is_function())
  {
    const Function &a = lhs.as_function();
    const Function &b = rhs.as_function();
    return a.params == b.params && a.rest == b.rest && a.body == b.body;
  }

  // 类型不同（或一边函数一边内建）。
  return false;
}

} // namespace lispy
