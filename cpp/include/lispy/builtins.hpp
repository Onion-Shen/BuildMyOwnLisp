#pragma once

#include <string>

#include "lispy/env.hpp"
#include "lispy/value.hpp"

namespace lispy {

/**
 * 把所有内建函数注册到环境里。
 *
 * 与原版 lenv_add_builtins 对应：
 *   \\ def =          定义与赋值、lambda
 *   list head tail eval join
 *   + - * /          四则运算
 *   if == != > < >= <=
 *   load error print 文件与 IO
 */
void install_builtins(const EnvPtr &env);

/**
 * 读取并执行一个 .lisp 文件（供 builtin_load 和命令行文件模式复用）。
 *
 * 文件中的每个表达式依次求值；求值产生的错误会打印到 stderr，
 * 但不会中断后续表达式。文件打不开或解析失败时返回 Error 值。
 */
Value load_file(const EnvPtr &env, const std::string &path);

} // namespace lispy
