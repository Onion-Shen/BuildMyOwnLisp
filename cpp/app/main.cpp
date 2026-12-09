#include <cstdlib>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "lispy/gc.hpp"
#include "lispy/lispy.hpp"

#if defined(LISPY_HAVE_READLINE)
#include <readline/history.h>
#include <readline/readline.h>
#endif

namespace {

/**
 * 读取一行输入。EOF（Ctrl-D）时返回 std::nullopt。
 *
 * 原版 C 实现没有判空：readline 在 Ctrl-D 时返回 NULL，随后被直接
 * 传给 mpc_parse，内部 strlen(NULL) 导致段错误。这里从源头修复。
 */
std::optional<std::string> read_line(const char *prompt)
{
#if defined(LISPY_HAVE_READLINE)
  char *raw = readline(prompt);
  if (!raw) return std::nullopt;
  std::string line(raw);
  std::free(raw);
  if (!line.empty()) add_history(line.c_str());
  return line;
#else
  std::cout << prompt << std::flush;
  std::string line;
  if (!std::getline(std::cin, line)) return std::nullopt;
  return line;
#endif
}

int run_repl(const lispy::EnvPtr &env)
{
  std::cout << "Lispy Version 2.0 (C++20)\n"
            << "Press Ctrl+D to exit\n\n";

  while (true)
  {
    std::optional<std::string> line = read_line("lispy> ");
    if (!line) break; // Ctrl-D / EOF：正常退出

    if (line->empty()) continue;

    try
    {
      // 一行里可以写多个表达式，逐个求值并打印。
      for (lispy::Value &expr : lispy::parse(*line))
      {
        const lispy::Value result = lispy::evaluate(env, std::move(expr));
        std::cout << lispy::to_string(result) << '\n';
      }
    }
    catch (const lispy::ParseError &e)
    {
      std::cerr << "Parse error: " << e.what() << '\n';
    }

    // 安全点：一行求值完成、结果已打印并销毁，此时回收不可达的引用环。
    // 求值过程中不能收集——C++ 栈上的 Value 不是 GC 的根。
    lispy::gc::collect(env);
  }

  std::cout << '\n';
  return 0;
}

int run_files(const lispy::EnvPtr &env, const std::vector<std::string> &paths)
{
  int exit_code = 0;
  for (const std::string &path : paths)
  {
    {
      const lispy::Value result = lispy::load_file(env, path);
      if (result.is_error())
      {
        std::cerr << lispy::to_string(result) << '\n';
        exit_code = 1;
      }
    }
    // 每个文件执行完毕同样是一个安全点。
    lispy::gc::collect(env);
  }
  return exit_code;
}

} // namespace

int main(int argc, char **argv)
{
  // 全局环境：所有内建函数都定义在这里。
  const auto env = std::make_shared<lispy::Env>();
  lispy::install_builtins(env);

  if (argc == 1) return run_repl(env);

  const std::vector<std::string> paths(argv + 1, argv + argc);
  return run_files(env, paths);
}
