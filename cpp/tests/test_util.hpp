#pragma once

#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>

#include "lispy/gc.hpp"
#include "lispy/lispy.hpp"

namespace lispy::test {

/**
 * 测试用的“迷你 REPL”。
 *
 * 每个 Machine 拥有独立的全局环境（含全部内建函数），
 * 因此不同测试用例之间互不影响。
 */
class Machine {
public:
  Machine() : env_(std::make_shared<Env>()) { install_builtins(env_); }

  const EnvPtr &env() const { return env_; }

  /// 解析并依次求值，返回最后一个表达式的值。
  Value eval(std::string_view source) {
    Value last = Value::sexpr();
    for (Value &expr : parse(source)) {
      last = evaluate(env_, std::move(expr));
    }
    return last;
  }

  /// 求值并格式化成字符串。
  std::string eval_to_string(std::string_view source) {
    return to_string(eval(source));
  }

  /**
   * 在安全点触发一次循环回收，返回回收的对象数。
   *
   * 注意：调用前必须先销毁测试里持有的 Value（尤其是 lambda），
   * 否则 GC 看不到这个根，会把仍然需要的闭包当垃圾收掉。
   */
  std::size_t collect() { return gc::collect(env_); }

private:
  EnvPtr env_;
};

/// 捕获 fn 执行期间写到 std::cout 的内容。
template <class Fn>
std::string capture_stdout(Fn &&fn) {
  std::ostringstream captured;
  std::streambuf *saved = std::cout.rdbuf(captured.rdbuf());

  struct Restore {
    std::streambuf *saved;
    ~Restore() { std::cout.rdbuf(saved); }
  } restore{saved};

  std::forward<Fn>(fn)();
  return captured.str();
}

/// 捕获 fn 执行期间写到 std::cerr 的内容。
template <class Fn>
std::string capture_stderr(Fn &&fn) {
  std::ostringstream captured;
  std::streambuf *saved = std::cerr.rdbuf(captured.rdbuf());

  struct Restore {
    std::streambuf *saved;
    ~Restore() { std::cerr.rdbuf(saved); }
  } restore{saved};

  std::forward<Fn>(fn)();
  return captured.str();
}

} // namespace lispy::test
