#include "lispy/eval.hpp"

#include <format>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>

namespace lispy {

namespace {

/// 一次尾调用：把“在这个环境里求值这个表达式”交还给 evaluate 的循环。
struct TailCall {
  EnvPtr env;
  Value expr;
};

/// 函数调用的结果：要么是最终值，要么是一个待继续求值的尾调用。
using CallOutcome = std::variant<Value, TailCall>;

/// 把 Q-表达式转成要执行的 S-表达式（与原实现一样复制 items）。
Value body_sexpr(const Value &qexpr) { return Value::sexpr(qexpr.items()); }

/**
 * 内建 if / eval 的尾位置特判。
 *
 * 这两个函数本身不“产生”结果，只是换一个表达式继续求值。如果让它们走
 * 普通内建函数路径，每次都会多压一层 C++ 栈帧，尾递归照样会爆栈。
 * 这里在求值器循环内部识别它们，直接返回下一个要执行的表达式。
 *
 * 只有在头部符号确实解析到内建 if/eval 时才拦截；用户重新定义同名函数
 * 时走通用路径，语义不受影响。参数形状不合法时同样交给通用路径，
 * 让内建函数自己生成错误文本，保证错误信息与原实现逐字一致。
 */
std::optional<Value> tail_form(const EnvPtr &env, const std::vector<Value> &items)
{
  if (items.empty() || !items.front().is_symbol()) return std::nullopt;

  const std::string &name = items.front().as_symbol();
  if (name != "if" && name != "eval") return std::nullopt;

  // 通用路径会先求值头部符号再求值实参；这里等价地先查一次环境。
  auto head = env->lookup(name);
  if (!head || !head->is_builtin() || head->as_builtin().name != name)
  {
    return std::nullopt;
  }

  if (name == "if")
  {
    if (items.size() != 4) return std::nullopt;

    Value cond = evaluate(env, items[1]);
    if (cond.is_error()) return cond; // 与通用路径一致：条件错误立即短路

    if (!cond.is_number() || !items[2].is_q_expr() || !items[3].is_q_expr())
    {
      // 类型不合法：借内建函数生成原文一致的错误（它不会求值分支）。
      std::vector<Value> args{std::move(cond), items[2], items[3]};
      return head->as_builtin().fn(env, std::move(args));
    }

    const Value &branch = cond.as_number() != 0 ? items[2] : items[3];
    return body_sexpr(branch);
  }

  // eval：实参求值后若是 Q-表达式，就把它当作下一段程序。
  if (items.size() != 2) return std::nullopt;

  Value arg = evaluate(env, items[1]);
  if (arg.is_error()) return arg;
  if (!arg.is_q_expr())
  {
    std::vector<Value> args{std::move(arg)};
    return head->as_builtin().fn(env, std::move(args));
  }
  return body_sexpr(arg);
}

/**
 * 应用一个函数值（原递归版 call 的主体）。
 *
 * 返回 TailCall 表示“请继续在 env 中求值 expr”（用户 lambda 的完整调用）；
 * 返回 Value 表示这是最终结果（内建函数、部分应用、错误）。
 *
 * 把“求值函数体”这一步交给调用方，是尾调用优化的关键：evaluate 的循环
 * 可以直接换掉当前环境和表达式，而不需要在 C++ 栈上再开一帧。
 */
CallOutcome apply_call(const EnvPtr &env, const Value &fn, std::vector<Value> args)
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
    std::vector<std::string> remaining(
        function.params.begin() + static_cast<std::ptrdiff_t>(given),
        function.params.end());
    return Value::lambda(std::move(remaining), function.rest, function.body,
                         std::move(call_env));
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

  // 函数体是 Q-表达式；转成 S-表达式后交给求值循环，而不是递归调用。
  return TailCall{std::move(call_env), body_sexpr(function.body)};
}

} // namespace

Value call(const EnvPtr &env, const Value &fn, std::vector<Value> args)
{
  CallOutcome outcome = apply_call(env, fn, std::move(args));
  if (auto *tail = std::get_if<TailCall>(&outcome))
  {
    return evaluate(tail->env, std::move(tail->expr));
  }
  return std::move(std::get<Value>(outcome));
}

Value evaluate(const EnvPtr &env, Value expr)
{
  // 尾调用优化的核心：当前环境与当前表达式是循环变量，尾调用只做赋值，
  // 不再递归。非尾位置的子表达式仍然递归求值（它们本来就要等结果）。
  EnvPtr current = env;

  while (true)
  {
    // 符号：查环境。
    if (expr.is_symbol())
    {
      if (auto found = current->lookup(expr.as_symbol()))
      {
        return std::move(*found);
      }
      return Value::error(std::format("Unbound Symbol '{}'", expr.as_symbol()));
    }

    // 其余（数字、字符串、Q-表达式、函数）都是自求值的。
    if (!expr.is_s_expr()) return expr;

    std::vector<Value> items = std::move(expr.items());

    // (if ...) / (eval ...) 不产生结果，只是“下一段程序”，可以原地跳转。
    if (auto next = tail_form(current, items))
    {
      expr = std::move(*next);
      continue;
    }

    // () 求值为它自己。
    if (items.empty()) return Value::sexpr();

    // 只有一项：返回该项的求值结果。这里不递归调用 evaluate，而是把该项
    // 设为下一轮表达式——否则 if 的分支（形如 {(f ...)}）每层都会多压一帧，
    // 尾调用优化就被这一帧抵消掉了。
    if (items.size() == 1)
    {
      expr = std::move(items.front());
      continue;
    }

    std::vector<Value> evaluated;
    evaluated.reserve(items.size());

    // 逐个求值子表达式，并原地替换；遇到错误立即返回（短路）。
    for (Value &item : items)
    {
      evaluated.push_back(evaluate(current, std::move(item)));
      if (evaluated.back().is_error())
      {
        return std::move(evaluated.back());
      }
    }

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

    CallOutcome outcome = apply_call(current, fn, std::move(args));
    if (auto *tail = std::get_if<TailCall>(&outcome))
    {
      current = std::move(tail->env);
      expr = std::move(tail->expr);
      continue; // 尾调用：复用同一个 C++ 栈帧
    }
    return std::move(std::get<Value>(outcome));
  }
}

} // namespace lispy
