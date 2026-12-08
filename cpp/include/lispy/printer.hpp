#pragma once

#include <string>

#include "lispy/value.hpp"

namespace lispy {

/**
 * 把值格式化成 S-表达式文本（对应原版 lval_print 的字符串版）。
 *
 * 与原版行为一致：
 *   - 字符串带引号并转义；
 *   - lambda 打印为 (\ {参数} {函数体})；
 *   - 内建函数打印为 <builtin>；
 *   - 错误打印为 Error: 信息。
 */
std::string to_string(const Value &value);

} // namespace lispy
