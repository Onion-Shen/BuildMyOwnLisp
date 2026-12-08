#include "lispy/eval.hpp"

#include <format>
#include <memory>
#include <utility>

namespace lispy {

namespace {

/// 求值一个 S-表达式：先求值所有子项，再调用第一个（函数）项。
Value eval_sexpr(const EnvPtr &env, std::vector<Value> items)
{
  std::vector<Value> evaluated;
  evaluated.reserve(items.size());

  // 逐个求值子表达式，并原地替换；遇到错误立即返回（短路）。
  for (Value &item : items)
  {
    evaluated.push_back(evaluate(env, std::move(item)));
    if (evaluated.back().is_error())
    {
      return std::move(evaluated.back());
    }
  }

  // () 求值为它自己。
  if (evaluated.empty()) return Value::sexpr();

  // 只有一项：直接返回该项的求值结果。
  if (evaluated.size() == 1) return std::move(evaluated.front());

  Value fn = std::move(evaluated.front());
  if (!fn.is_callable())
  {
    return Value::error(std::format(
        "S-Expression starts with incorrect type. Got {}, Expected Function.",
        fn.type_name()));
  }

  std::vector<Value> args;
  args.reserve(evaluated.size() - 1);
  for (std::size_t i = 1; i < evaluated.size(); ++i)
  {
    args.push_back(std::move(evaluated[i]));
  }
  return call(env, fn, std::move(args));
}

} // namespace

Value evaluate(const EnvPtr &env, Value expr)
{
  // 符号：查环境。
  if (expr.is_symbol())
  {
    if (auto found = env->lookup(expr.as_symbol()))
    {
      return std::move(*found);
    }
    return Value::error(std::format("Unbound Symbol '{}'", expr.as_symbol()));
  }

  // S-表达式：求值子项并调用。
  if (expr.is_s_expr())
  {
    return eval_sexpr(env, std::move(expr.items()));
  }

  // 其余（数字、字符串、Q-表达式、函数）都是自求值的。
  return expr;
}

Value call(const EnvPtr &env, const Value &fn, std::vector<Value> args)
{
  if (fn.is_builtin())
  {
    return fn.as_builtin().fn(env, std::move(args));
  }

  const Function &function = fn.as_function();
  const std::size_t fixed = function.params.size();
  const std::size_t given = args.size();

  // 无变参却给了太多实参：报错。
  if (!function.rest && given > fixed)
  {
    return Value::error(std::format(
        "Function passed too many arguments. Got {}, Expected {}.", given, fixed));
  }

  // 每次调用都新建一个环境，父作用域是函数定义时的环境（词法作用域）。
  auto call_env = std::make_shared<Env>(function.env);

  // 实参不足：部分应用。返回一个记住了已绑定参数的新函数。
  // 这是原版就支持的特性，例如：
  //   (def {add} (\ {x y} {+ x y}))
  //   (def {add10} (add 10))   ; add10 记住了 x = 10
  //   (add10 5)                ; => 15
  if (given < fixed)
  {
    for (std::size_t i = 0; i < given; ++i)
    {
      call_env->define(function.params[i], std::move(args[i]));
    }
    std::vector<std::string> remaining(function.params.begin() + static_cast<std::ptrdiff_t>(given),
                                       function.params.end());
    return Value::lambda(std::move(remaining), function.rest,
                         function.body, std::move(call_env));
  }

  // 绑定固定参数。
  for (std::size_t i = 0; i < fixed; ++i)
  {
    call_env->define(function.params[i], std::move(args[i]));
  }

  // & 之后的变参：把剩余实参打包成一个 Q-表达式。
  if (function.rest)
  {
    std::vector<Value> rest;
    rest.reserve(given - fixed);
    for (std::size_t i = fixed; i < given; ++i)
    {
      rest.push_back(std::move(args[i]));
    }
    call_env->define(*function.rest, Value::qexpr(std::move(rest)));
  }

  // 函数体是 Q-表达式；转成 S-表达式后求值。
  std::vector<Value> body = function.body.items();
  return evaluate(call_env, Value::sexpr(std::move(body)));
}

} // namespace lispy
