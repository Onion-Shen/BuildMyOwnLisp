#pragma once

#include <concepts>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace lispy {

class Env;
struct Function;
struct Builtin;

namespace gc {
class Collector;
}

/// 环境用 shared_ptr 共享：闭包需要让函数体“记住”定义时的环境。
using EnvPtr = std::shared_ptr<Env>;

/**
 * Lispy 的运行时值。
 *
 * 对应原 C 版本 main.c 中的 `struct lval`：
 *
 *   原版类型      本类中的替代
 *   --------------------------------
 *   LVAL_NUM      Number
 *   LVAL_SYM      Symbol
 *   LVAL_STR      String
 *   LVAL_ERR      Error
 *   LVAL_SEXPR    SExpr
 *   LVAL_QEXPR    QExpr
 *   LVAL_FUN      Function（用户 lambda）或 Builtin（内建函数）
 *
 * 原版用一个 int 标签 + 一堆并列字段（num/err/sym/str/count/cell…），
 * 这里换成 std::variant：任一时刻只可能持有一种值，编译器会检查我们
 * 是否漏处理了某个分支，内存也由 variant 自动管理，不再需要手写
 * lval_del / lval_copy。
 *
 * 约定：Value 是“不可变”的，求值总是产生新值，而不是原地修改。
 * 这样闭包捕获的值、测试中的期望值都不会被求值过程意外改写。
 */
class Value {
public:
  // ---- 各种值的载荷类型 ------------------------------------------------

  struct Number {
    long value;
  };

  struct Symbol {
    std::string name;
  };

  struct String {
    std::string value;
  };

  struct Error {
    std::string message;
  };

  /// S-表达式，例如 (+ 1 2)。会被求值。
  struct SExpr {
    std::vector<Value> items;
  };

  /// Q-表达式，例如 {1 2 3}。不会被求值，相当于“被引用的数据”。
  struct QExpr {
    std::vector<Value> items;
  };

  /**
   * 所有可能的值。Function/Builtin 只声明了前置类型，用 shared_ptr 持有，
   * 因此这里不需要它们的完整定义（也避免了值类型之间的无限递归）。
   */
  using Payload = std::variant<Number,
                               Symbol,
                               String,
                               Error,
                               SExpr,
                               QExpr,
                               std::shared_ptr<Function>,
                               std::shared_ptr<Builtin>>;

  // ---- 构造 ------------------------------------------------------------

  /// 允许直接用任意一种载荷构造：Value::Number{42}、Value::SExpr{{...}} 等。
  template <class T>
    requires std::constructible_from<Payload, T &&>
  Value(T &&payload) : payload_(std::forward<T>(payload))
  {
  }

  // ---- 命名构造函数（比裸写载荷更清楚） -------------------------------

  static Value number(long n) { return Number{n}; }
  static Value symbol(std::string name) { return Symbol{std::move(name)}; }
  static Value string(std::string text) { return String{std::move(text)}; }
  static Value error(std::string message) { return Error{std::move(message)}; }
  static Value sexpr(std::vector<Value> items = {}) { return SExpr{std::move(items)}; }
  static Value qexpr(std::vector<Value> items = {}) { return QExpr{std::move(items)}; }

  /// 构造用户定义的 lambda；body 通常是一个 QExpr。
  static Value lambda(std::vector<std::string> params,
                      std::optional<std::string> rest,
                      Value body,
                      EnvPtr env);

  static Value builtin(std::shared_ptr<Builtin> fn);

  // ---- 类型查询 --------------------------------------------------------

  bool is_number() const { return std::holds_alternative<Number>(payload_); }
  bool is_symbol() const { return std::holds_alternative<Symbol>(payload_); }
  bool is_string() const { return std::holds_alternative<String>(payload_); }
  bool is_error() const { return std::holds_alternative<Error>(payload_); }
  bool is_s_expr() const { return std::holds_alternative<SExpr>(payload_); }
  bool is_q_expr() const { return std::holds_alternative<QExpr>(payload_); }
  bool is_expression() const { return is_s_expr() || is_q_expr(); }
  bool is_function() const { return std::holds_alternative<std::shared_ptr<Function>>(payload_); }
  bool is_builtin() const { return std::holds_alternative<std::shared_ptr<Builtin>>(payload_); }
  bool is_callable() const { return is_function() || is_builtin(); }

  /// 人类可读的类型名，与原版 ltype_name 保持一致（用于错误信息）。
  std::string type_name() const;

  // ---- 载荷访问 --------------------------------------------------------

  long as_number() const { return std::get<Number>(payload_).value; }
  const std::string &as_symbol() const { return std::get<Symbol>(payload_).name; }
  const std::string &as_string() const { return std::get<String>(payload_).value; }
  const std::string &error_message() const { return std::get<Error>(payload_).message; }

  const std::vector<Value> &items() const;
  std::vector<Value> &items();

  const Function &as_function() const { return *std::get<std::shared_ptr<Function>>(payload_); }
  const Builtin &as_builtin() const { return *std::get<std::shared_ptr<Builtin>>(payload_); }

  // ---- 结构相等（对应原版 lval_eq） ------------------------------------

  friend bool operator==(const Value &lhs, const Value &rhs);
  friend bool operator!=(const Value &lhs, const Value &rhs) { return !(lhs == rhs); }

private:
  Payload payload_;
};

/**
 * 用户定义的函数（lambda）。
 *
 * 与原版的区别：原版把“环境”存进 lval 并靠动态作用域（调用时把
 * f->env->par 指向调用方环境）解析自由变量；这里我们直接保存定义时
 * 的环境 EnvPtr，实现真正的词法作用域（闭包）。
 *
 * 生命周期：函数对象构造时登记到 gc::Collector，析构时注销。为了
 * 保证“一个对象只登记一次”，它禁止复制，只能由 shared_ptr 持有；
 * 请始终用 std::make_shared<Function>(...) 直接构造最终对象。
 */
struct Function {
  Function(std::vector<std::string> params,
           std::optional<std::string> rest,
           Value body,
           EnvPtr env);
  ~Function();

  Function(const Function &) = delete;
  Function &operator=(const Function &) = delete;

  std::vector<std::string> params;         ///< 固定参数名
  std::optional<std::string> rest;         ///< & 之后的变参名，可为空
  Value body;                              ///< 函数体，通常是一个 QExpr
  EnvPtr env;                              ///< 定义时所在环境（闭包）

private:
  friend class gc::Collector;

  /// 标记-清除用的轮次标记；0 表示本轮之外（从未被标记）。
  std::size_t gc_epoch = 0;

  /// 把环境和函数体移出到调用方，用来打破引用环（只由 GC 调用）。
  /// 移动期间引用计数不变，调用方销毁这些值时才触发级联析构。
  void gc_detach_children(EnvPtr &env_out, Value &body_out);
};

/// 内建函数。名字用于错误信息和打印。
struct Builtin {
  std::string name;
  std::function<Value(const EnvPtr &, std::vector<Value>)> fn;
};

} // namespace lispy
