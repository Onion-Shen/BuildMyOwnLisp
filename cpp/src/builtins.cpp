#include "lispy/builtins.hpp"

#include <format>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <utility>

#include "lispy/eval.hpp"
#include "lispy/parser.hpp"
#include "lispy/printer.hpp"

namespace lispy {

namespace {

// ------------------------------------------------------------ 错误信息工具
//
// 这些错误文本与原版 main.c 中的 LASSERT_* 宏保持一致，
// 方便对照原版学习和编写测试。

Value count_error(std::string_view fn, std::size_t got, std::size_t expected)
{
  return Value::error(std::format(
      "Function '{}' passed incorrect number of arguments. Got {}, Expected {}.",
      fn, got, expected));
}

Value type_error(std::string_view fn, std::size_t index,
                 const Value &value, std::string_view expected)
{
  return Value::error(std::format(
      "Function '{}' passed incorrect type for argument {}. Got {}, Expected {}.",
      fn, index, value.type_name(), expected));
}

Value empty_error(std::string_view fn, std::size_t index)
{
  return Value::error(std::format(
      "Function '{}' passed {{}} for argument {}.", fn, index));
}

// ------------------------------------------------------------ 数学

Value arithmetic_impl(std::string_view name, const std::vector<Value> &args)
{
  // 原版在 (+) 这种零参数时会越界读 cell[0]；这里改成明确的错误。
  if (args.empty()) return count_error(name, 0, 1);

  for (std::size_t i = 0; i < args.size(); ++i)
  {
    if (!args[i].is_number()) return type_error(name, i, args[i], "Number");
  }

  long result = args[0].as_number();

  // 单参数减号表示取负，例如 (- 5) => -5。
  if (name == "-" && args.size() == 1) return Value::number(-result);

  for (std::size_t i = 1; i < args.size(); ++i)
  {
    const long rhs = args[i].as_number();
    if (name == "+")
    {
      result += rhs;
    }
    else if (name == "-")
    {
      result -= rhs;
    }
    else if (name == "*")
    {
      result *= rhs;
    }
    else if (name == "/")
    {
      if (rhs == 0) return Value::error("Division By Zero.");
      result /= rhs;
    }
  }

  return Value::number(result);
}

// ------------------------------------------------------------ 比较

Value comparison_impl(std::string_view name, const std::vector<Value> &args)
{
  if (args.size() != 2) return count_error(name, args.size(), 2);
  for (std::size_t i = 0; i < 2; ++i)
  {
    if (!args[i].is_number()) return type_error(name, i, args[i], "Number");
  }

  const long lhs = args[0].as_number();
  const long rhs = args[1].as_number();

  bool result = false;
  if (name == ">") result = lhs > rhs;
  if (name == "<") result = lhs < rhs;
  if (name == ">=") result = lhs >= rhs;
  if (name == "<=") result = lhs <= rhs;

  // 与 Lisp 传统一致：布尔用数字 0/1 表示。
  return Value::number(result ? 1 : 0);
}

Value equality_impl(std::string_view name, const std::vector<Value> &args)
{
  if (args.size() != 2) return count_error(name, args.size(), 2);

  const bool equal = args[0] == args[1];
  const bool result = (name == "==") ? equal : !equal;
  return Value::number(result ? 1 : 0);
}

// ------------------------------------------------------------ 列表操作

Value head_impl(const std::vector<Value> &args)
{
  if (args.size() != 1) return count_error("head", args.size(), 1);
  if (!args[0].is_q_expr()) return type_error("head", 0, args[0], "Q-Expression");
  if (args[0].items().empty()) return empty_error("head", 0);

  std::vector<Value> out{args[0].items().front()};
  return Value::qexpr(std::move(out));
}

Value tail_impl(const std::vector<Value> &args)
{
  if (args.size() != 1) return count_error("tail", args.size(), 1);
  if (!args[0].is_q_expr()) return type_error("tail", 0, args[0], "Q-Expression");
  if (args[0].items().empty()) return empty_error("tail", 0);

  const std::vector<Value> &items = args[0].items();
  std::vector<Value> out(items.begin() + 1, items.end());
  return Value::qexpr(std::move(out));
}

Value join_impl(const std::vector<Value> &args)
{
  // 原版 join 在零参数时同样会越界；这里明确报错。
  if (args.empty()) return count_error("join", 0, 1);

  std::vector<Value> out;
  for (std::size_t i = 0; i < args.size(); ++i)
  {
    if (!args[i].is_q_expr()) return type_error("join", i, args[i], "Q-Expression");
    const std::vector<Value> &items = args[i].items();
    out.insert(out.end(), items.begin(), items.end());
  }
  return Value::qexpr(std::move(out));
}

Value eval_impl(const EnvPtr &env, const std::vector<Value> &args)
{
  if (args.size() != 1) return count_error("eval", args.size(), 1);
  if (!args[0].is_q_expr()) return type_error("eval", 0, args[0], "Q-Expression");

  std::vector<Value> items = args[0].items();
  return evaluate(env, Value::sexpr(std::move(items)));
}

// ------------------------------------------------------------ 定义与 lambda

Value vars_impl(const EnvPtr &env, const std::vector<Value> &args, bool global)
{
  const std::string_view name = global ? "def" : "=";

  if (args.empty()) return count_error(name, 0, 1);
  if (!args[0].is_q_expr()) return type_error(name, 0, args[0], "Q-Expression");

  const std::vector<Value> &symbols = args[0].items();
  for (const Value &symbol : symbols)
  {
    if (!symbol.is_symbol())
    {
      return Value::error(std::format(
          "Function '{}' cannot define non-symbol. Got {}, Expected Symbol.",
          name, symbol.type_name()));
    }
  }

  // {x y} 里有两个名字，就必须给两个值，否则报错。
  if (symbols.size() != args.size() - 1)
  {
    return Value::error(std::format(
        "Function '{}' passed too many arguments for symbols. Got {}, Expected {}.",
        name, symbols.size(), args.size() - 1));
  }

  for (std::size_t i = 0; i < symbols.size(); ++i)
  {
    if (global)
    {
      env->define_global(symbols[i].as_symbol(), args[i + 1]);
    }
    else
    {
      env->define(symbols[i].as_symbol(), args[i + 1]);
    }
  }

  return Value::sexpr();
}

Value lambda_impl(const EnvPtr &env, const std::vector<Value> &args)
{
  if (args.size() != 2) return count_error("\\", args.size(), 2);
  if (!args[0].is_q_expr()) return type_error("\\", 0, args[0], "Q-Expression");
  if (!args[1].is_q_expr()) return type_error("\\", 1, args[1], "Q-Expression");

  const std::vector<Value> &formals = args[0].items();
  std::vector<std::string> params;
  std::optional<std::string> rest;

  for (std::size_t i = 0; i < formals.size(); ++i)
  {
    const Value &formal = formals[i];
    if (!formal.is_symbol())
    {
      return Value::error(std::format(
          "Cannot define non-symbol. Got {}, Expected Symbol.", formal.type_name()));
    }

    if (formal.as_symbol() == "&")
    {
      // & 必须位于倒数第二个位置，后面恰好跟一个变参名。
      const bool valid = i + 2 == formals.size() && formals[i + 1].is_symbol() &&
                         formals[i + 1].as_symbol() != "&";
      if (!valid)
      {
        return Value::error(
            "Function format invalid. Symbol '&' not followed by single symbol.");
      }
      rest = formals[i + 1].as_symbol();
      ++i; // 跳过变参名
      continue;
    }

    params.push_back(formal.as_symbol());
  }

  // 捕获定义时的环境：这就是词法闭包。
  return Value::lambda(std::move(params), std::move(rest), args[1], env);
}

// ------------------------------------------------------------ 条件

Value if_impl(const EnvPtr &env, const std::vector<Value> &args)
{
  if (args.size() != 3) return count_error("if", args.size(), 3);
  if (!args[0].is_number()) return type_error("if", 0, args[0], "Number");
  if (!args[1].is_q_expr()) return type_error("if", 1, args[1], "Q-Expression");
  if (!args[2].is_q_expr()) return type_error("if", 2, args[2], "Q-Expression");

  // 只求值被选中的分支——另一个分支里的错误不会发生。
  const Value &branch = (args[0].as_number() != 0) ? args[1] : args[2];
  std::vector<Value> items = branch.items();
  return evaluate(env, Value::sexpr(std::move(items)));
}

// ------------------------------------------------------------ IO

Value print_impl(const std::vector<Value> &args)
{
  for (const Value &arg : args)
  {
    std::cout << to_string(arg) << ' ';
  }
  std::cout << '\n';
  return Value::sexpr();
}

Value error_impl(const std::vector<Value> &args)
{
  if (args.size() != 1) return count_error("error", args.size(), 1);
  if (!args[0].is_string()) return type_error("error", 0, args[0], "String");

  // 原版把字符串直接当 printf 格式串（含 % 时会出错），这里按普通文本处理。
  return Value::error(args[0].as_string());
}

} // namespace

Value load_file(const EnvPtr &env, const std::string &path)
{
  std::ifstream file(path);
  if (!file)
  {
    return Value::error(std::format("Could not load Library: cannot open '{}'", path));
  }

  const std::string source((std::istreambuf_iterator<char>(file)),
                           std::istreambuf_iterator<char>());

  std::vector<Value> exprs;
  try
  {
    exprs = parse(source);
  }
  catch (const ParseError &e)
  {
    return Value::error(std::format("Could not load Library: {}", e.what()));
  }

  // 逐个求值；错误打印出来但继续执行后面的表达式。
  for (Value &expr : exprs)
  {
    Value result = evaluate(env, std::move(expr));
    if (result.is_error())
    {
      std::cerr << to_string(result) << '\n';
    }
  }

  return Value::sexpr();
}

void install_builtins(const EnvPtr &env)
{
  // 注册内建函数的小助手：建一个 Builtin 并放进全局作用域。
  auto add = [&env](std::string name,
                    std::function<Value(const EnvPtr &, std::vector<Value>)> fn)
  {
    auto b = std::make_shared<Builtin>();
    b->name = std::move(name);
    b->fn = std::move(fn);
    env->define_global(b->name, Value::builtin(std::move(b)));
  };

  // 定义、赋值、lambda
  add("\\", [](const EnvPtr &e, std::vector<Value> args) {
    return lambda_impl(e, args);
  });
  add("def", [](const EnvPtr &e, std::vector<Value> args) {
    return vars_impl(e, args, /*global=*/true);
  });
  add("=", [](const EnvPtr &e, std::vector<Value> args) {
    return vars_impl(e, args, /*global=*/false);
  });

  // 列表
  add("list", [](const EnvPtr &, std::vector<Value> args) {
    return Value::qexpr(std::move(args));
  });
  add("head", [](const EnvPtr &, std::vector<Value> args) { return head_impl(args); });
  add("tail", [](const EnvPtr &, std::vector<Value> args) { return tail_impl(args); });
  add("join", [](const EnvPtr &, std::vector<Value> args) { return join_impl(args); });
  add("eval", [](const EnvPtr &e, std::vector<Value> args) { return eval_impl(e, args); });

  // 数学
  add("+", [](const EnvPtr &, std::vector<Value> args) { return arithmetic_impl("+", args); });
  add("-", [](const EnvPtr &, std::vector<Value> args) { return arithmetic_impl("-", args); });
  add("*", [](const EnvPtr &, std::vector<Value> args) { return arithmetic_impl("*", args); });
  add("/", [](const EnvPtr &, std::vector<Value> args) { return arithmetic_impl("/", args); });

  // 条件与比较
  add("if", [](const EnvPtr &e, std::vector<Value> args) { return if_impl(e, args); });
  add("==", [](const EnvPtr &, std::vector<Value> args) { return equality_impl("==", args); });
  add("!=", [](const EnvPtr &, std::vector<Value> args) { return equality_impl("!=", args); });
  add(">", [](const EnvPtr &, std::vector<Value> args) { return comparison_impl(">", args); });
  add("<", [](const EnvPtr &, std::vector<Value> args) { return comparison_impl("<", args); });
  add(">=", [](const EnvPtr &, std::vector<Value> args) { return comparison_impl(">=", args); });
  add("<=", [](const EnvPtr &, std::vector<Value> args) { return comparison_impl("<=", args); });

  // 字符串 / IO
  add("load", [](const EnvPtr &e, std::vector<Value> args) {
    if (args.size() != 1) return count_error("load", args.size(), 1);
    if (!args[0].is_string()) return type_error("load", 0, args[0], "String");
    return load_file(e, args[0].as_string());
  });
  add("print", [](const EnvPtr &, std::vector<Value> args) {
    return print_impl(args);
  });
  add("error", [](const EnvPtr &, std::vector<Value> args) {
    return error_impl(args);
  });
}

} // namespace lispy
