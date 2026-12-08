#include "lispy/parser.hpp"

#include <cctype>
#include <format>
#include <stdexcept>
#include <utility>

namespace lispy {

ParseError::ParseError(std::string message, int line, int column)
    : std::runtime_error(std::format("{}:{}: {}", line, column, message)),
      line_(line),
      column_(column)
{
}

namespace {

// ---------------------------------------------------------------- 词法分析

enum class Kind {
  LParen,   // (
  RParen,   // )
  LBrace,   // {
  RBrace,   // }
  Number,
  Symbol,
  String,
  End,
};

struct Token {
  Kind kind = Kind::End;
  long number = 0;   // Kind::Number 时有效
  std::string text;  // Symbol 名字，或 String 的（已解转义的）内容
  int line = 1;
  int column = 1;
};

/// 符号允许的字符，对应原版文法 /[a-zA-Z0-9_+\-*\/\\=<>!&]+/。
bool is_symbol_char(char c)
{
  return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '+' ||
         c == '-' || c == '*' || c == '/' || c == '\\' || c == '=' ||
         c == '<' || c == '>' || c == '!' || c == '&';
}

bool is_digit(char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; }

/**
 * 把源码切成 token。
 *
 * 与 mpc 的差异：注释在这里被当作空白直接跳过，不再进入语法树；
 * 原版是把 comment 当作一种 expr 节点，读取时再丢弃。
 */
class Lexer {
public:
  explicit Lexer(std::string_view source) : src_(source) {}

  Token next()
  {
    skip_space_and_comments();

    Token token;
    token.line = line_;
    token.column = column_;

    if (at_end())
    {
      token.kind = Kind::End;
      return token;
    }

    const char c = peek();
    switch (c)
    {
    case '(': advance(); token.kind = Kind::LParen; return token;
    case ')': advance(); token.kind = Kind::RParen; return token;
    case '{': advance(); token.kind = Kind::LBrace; return token;
    case '}': advance(); token.kind = Kind::RBrace; return token;
    case '"': return lex_string(token);
    default: break;
    }

    // "-" 后面跟数字才算负数，否则 "-" 本身是合法符号
    // （原版文法里 /-?[0-9]+/ 和符号字符集存在同样的歧义）。
    if (is_digit(c) || (c == '-' && is_digit(peek(1))))
    {
      return lex_number(token);
    }
    if (is_symbol_char(c))
    {
      return lex_symbol(token);
    }

    throw ParseError(std::format("unexpected character '{}'", c), line_, column_);
  }

private:
  bool at_end() const { return pos_ >= src_.size(); }

  char peek(std::size_t offset = 0) const
  {
    return pos_ + offset < src_.size() ? src_[pos_ + offset] : '\0';
  }

  char advance()
  {
    const char c = src_[pos_++];
    if (c == '\n')
    {
      ++line_;
      column_ = 1;
    }
    else
    {
      ++column_;
    }
    return c;
  }

  void skip_space_and_comments()
  {
    while (!at_end())
    {
      const char c = peek();
      if (std::isspace(static_cast<unsigned char>(c)))
      {
        advance();
      }
      else if (c == ';')
      {
        while (!at_end() && peek() != '\n') advance();
      }
      else
      {
        break;
      }
    }
  }

  Token lex_number(Token token)
  {
    std::string digits;
    if (peek() == '-') digits += advance();
    while (!at_end() && is_digit(peek())) digits += advance();

    // "12abc" 这类写法直接报错，而不是像原版那样拆成两个表达式。
    if (!at_end() && is_symbol_char(peek()))
    {
      throw ParseError(std::format("invalid number '{}'", digits + peek()),
                       token.line, token.column);
    }

    token.kind = Kind::Number;
    try
    {
      token.number = std::stol(digits);
    }
    catch (const std::out_of_range &)
    {
      throw ParseError(std::format("number out of range: '{}'", digits),
                       token.line, token.column);
    }
    return token;
  }

  Token lex_symbol(Token token)
  {
    std::string name;
    while (!at_end() && is_symbol_char(peek())) name += advance();
    token.kind = Kind::Symbol;
    token.text = std::move(name);
    return token;
  }

  Token lex_string(Token token)
  {
    advance(); // 开引号

    std::string value;
    while (true)
    {
      if (at_end())
      {
        throw ParseError("unterminated string", token.line, token.column);
      }

      const char c = advance();
      if (c == '"') break;

      if (c != '\\')
      {
        value += c;
        continue;
      }

      if (at_end())
      {
        throw ParseError("unterminated string", token.line, token.column);
      }

      const char escaped = advance();
      switch (escaped)
      {
      case 'n': value += '\n'; break;
      case 't': value += '\t'; break;
      case 'r': value += '\r'; break;
      case '\\': value += '\\'; break;
      case '"': value += '"'; break;
      default:
        throw ParseError(std::format("unknown escape sequence '\\{}'", escaped),
                         token.line, token.column);
      }
    }

    token.kind = Kind::String;
    token.text = std::move(value);
    return token;
  }

  std::string_view src_;
  std::size_t pos_ = 0;
  int line_ = 1;
  int column_ = 1;
};

// ---------------------------------------------------------------- 语法分析

/**
 * 递归下降解析器。
 *
 * program := expr*
 * expr    := number | string | symbol | '(' expr* ')' | '{' expr* '}'
 */
class Parser {
public:
  explicit Parser(std::string_view source) : lexer_(source) { advance(); }

  std::vector<Value> parse_program()
  {
    std::vector<Value> exprs;
    while (cur_.kind != Kind::End)
    {
      exprs.push_back(parse_expr());
    }
    return exprs;
  }

private:
  void advance() { cur_ = lexer_.next(); }

  Value parse_expr()
  {
    switch (cur_.kind)
    {
    case Kind::Number:
    {
      const long n = cur_.number;
      advance();
      return Value::number(n);
    }
    case Kind::Symbol:
    {
      std::string name = std::move(cur_.text);
      advance();
      return Value::symbol(std::move(name));
    }
    case Kind::String:
    {
      std::string text = std::move(cur_.text);
      advance();
      return Value::string(std::move(text));
    }
    case Kind::LParen:
      return parse_list(Kind::RParen, '(', /*is_sexpr=*/true);
    case Kind::LBrace:
      return parse_list(Kind::RBrace, '{', /*is_sexpr=*/false);
    case Kind::RParen:
      throw ParseError("unexpected ')'", cur_.line, cur_.column);
    case Kind::RBrace:
      throw ParseError("unexpected '}'", cur_.line, cur_.column);
    case Kind::End:
      break;
    }
    throw ParseError("unexpected end of input", cur_.line, cur_.column);
  }

  Value parse_list(Kind close, char open, bool is_sexpr)
  {
    const int open_line = cur_.line;
    const int open_column = cur_.column;
    advance(); // 吃掉 ( 或 {

    std::vector<Value> items;
    while (cur_.kind != close)
    {
      if (cur_.kind == Kind::End)
      {
        throw ParseError(
            std::format("unclosed '{}' opened at {}:{}", open, open_line, open_column),
            cur_.line, cur_.column);
      }
      items.push_back(parse_expr());
    }
    advance(); // 吃掉 ) 或 }

    return is_sexpr ? Value::sexpr(std::move(items))
                    : Value::qexpr(std::move(items));
  }

  Lexer lexer_;
  Token cur_;
};

} // namespace

std::vector<Value> parse(std::string_view source)
{
  return Parser(source).parse_program();
}

} // namespace lispy
