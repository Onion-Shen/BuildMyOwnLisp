#pragma once

#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "lispy/value.hpp"

namespace lispy {

/**
 * 语法错误。带上行列号，方便 REPL 里定位问题。
 *
 * 原版用 mpc 解析失败后打印 mpc 的英文错误；这里我们手写词法器/解析器，
 * 错误信息是“行:列: 描述”。
 */
class ParseError : public std::runtime_error {
public:
  ParseError(std::string message, int line, int column);

  int line() const noexcept { return line_; }
  int column() const noexcept { return column_; }

private:
  int line_;
  int column_;
};

/**
 * 解析一段源码，返回其中的所有顶层表达式。
 *
 * 语法（对应原版 main.c 里的 mpc 文法）：
 *
 *   number  := -?[0-9]+
 *   symbol  := [a-zA-Z0-9_+*-/\\=<>!&]+
 *   string  := "..."（支持转义）
 *   comment := ; 到行尾（直接跳过）
 *   sexpr   := '(' expr* ')'
 *   qexpr   := '{' expr* '}'
 *   program := expr*
 *
 * 解析失败会抛 ParseError。
 */
std::vector<Value> parse(std::string_view source);

} // namespace lispy
