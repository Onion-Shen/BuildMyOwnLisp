#include "lispy/printer.hpp"

#include <string>
#include <vector>

namespace lispy {

namespace {

void print_value(std::string &out, const Value &value);

/// 字符串转义，对应原版使用的 mpcf_escape。
std::string escape_string(const std::string &text)
{
  std::string out;
  out.reserve(text.size());
  for (const char c : text)
  {
    switch (c)
    {
    case '"': out += "\\\""; break;
    case '\\': out += "\\\\"; break;
    case '\n': out += "\\n"; break;
    case '\t': out += "\\t"; break;
    case '\r': out += "\\r"; break;
    default: out += c; break;
    }
  }
  return out;
}

void print_items(std::string &out, const std::vector<Value> &items, char open, char close)
{
  out += open;
  for (std::size_t i = 0; i < items.size(); ++i)
  {
    if (i != 0) out += ' ';
    print_value(out, items[i]);
  }
  out += close;
}

void print_value(std::string &out, const Value &value)
{
  if (value.is_number())
  {
    out += std::to_string(value.as_number());
    return;
  }
  if (value.is_symbol())
  {
    out += value.as_symbol();
    return;
  }
  if (value.is_string())
  {
    out += '"';
    out += escape_string(value.as_string());
    out += '"';
    return;
  }
  if (value.is_error())
  {
    out += "Error: ";
    out += value.error_message();
    return;
  }
  if (value.is_s_expr())
  {
    print_items(out, value.items(), '(', ')');
    return;
  }
  if (value.is_q_expr())
  {
    print_items(out, value.items(), '{', '}');
    return;
  }
  if (value.is_builtin())
  {
    out += "<builtin>";
    return;
  }

  // 用户 lambda 统一打印成 (\ {参数} {函数体})，与原版一致。
  const Function &fn = value.as_function();
  out += "(\\ {";
  for (std::size_t i = 0; i < fn.params.size(); ++i)
  {
    if (i != 0) out += ' ';
    out += fn.params[i];
  }
  if (fn.rest)
  {
    if (!fn.params.empty()) out += ' ';
    out += "& ";
    out += *fn.rest;
  }
  out += "} ";
  print_value(out, fn.body);
  out += ')';
}

} // namespace

std::string to_string(const Value &value)
{
  std::string out;
  print_value(out, value);
  return out;
}

} // namespace lispy
