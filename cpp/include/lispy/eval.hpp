#pragma once

#include <vector>

#include "lispy/env.hpp"
#include "lispy/value.hpp"

namespace lispy {

/**
 * 求值一个表达式（对应原版 lval_eval）。
 *
 * 规则：
 *   - 数字/字符串/Q-表达式/函数：求值后仍是自己；
 *   - 符号：在环境中查找，未绑定则返回 Error；
 *   - S-表达式：先依次求值子表达式，再把第一个作为函数调用，
 *     其余作为实参。
 *
 * 所有“运行时错误”都以 Error 值返回，而不是抛异常——调用方可以像
 * 普通值一样处理它（原版也是这个设计）。
 */
Value evaluate(const EnvPtr &env, Value expr);

/**
 * 调用一个函数值（对应原版 lval_call）。
 *
 * 支持：
 *   - 内建函数；
 *   - 用户 lambda，包括 & 变参；
 *   - 部分应用：实参不足时返回一个“记住已绑定参数”的新函数。
 */
Value call(const EnvPtr &env, const Value &fn, std::vector<Value> args);

} // namespace lispy
