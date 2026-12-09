# 实现架构与设计说明

本文解释 C++20 重构版的内部结构，以及它与原版 C 实现（`lisp/main.c`）的对应关系。
建议先读 `docs/lisp-guide.md` 了解语言本身。

---

## 1. 全景

```
                  ┌──────────────┐
   源码字符串 ──> │ parser.cpp   │ ──> std::vector<Value>（语法树）
                  └──────────────┘
                         │
                         ▼
                  ┌──────────────┐        ┌──────────────┐
                  │ eval.cpp     │ <────> │ env.cpp      │ 作用域链
                  └──────────────┘        └──────────────┘
                         │
                         ▼
                  ┌──────────────┐
                  │ printer.cpp  │ ──> 文本（REPL 输出、错误信息）
                  └──────────────┘

   builtins.cpp：把 +、head、if、load… 注册进 Env
   value.cpp   ：Value 类型本身（构造、类型名、相等比较）
   gc.cpp      ：登记 Env/Function，在安全点回收不可达的引用环
```

数据流是单向的：解析 → 求值 → 打印。求值过程中产生的错误也是普通 `Value`，
不会通过异常穿过求值器边界（只有解析错误用异常报告）。

---

## 2. 值：`std::variant` 代替手写 tag

原版的 `struct lval`：

```c
struct lval {
  int type;
  long num; char *err; char *sym; char *str;
  lbuiltin builtin; lenv *env; lval *formals; lval *body;
  int count; lval **cell;
};
```

问题：所有字段并存、靠 `type` 约定哪个有效；手动 `lval_del` 释放、`lval_copy` 深拷贝，
漏一个分支就是内存错误。

重构后（`cpp/include/lispy/value.hpp`）：

```cpp
class Value {
public:
  struct Number { long value; };
  struct Symbol { std::string name; };
  struct String { std::string value; };
  struct Error  { std::string message; };
  struct SExpr  { std::vector<Value> items; };
  struct QExpr  { std::vector<Value> items; };

  using Payload = std::variant<Number, Symbol, String, Error, SExpr, QExpr,
                               std::shared_ptr<Function>,
                               std::shared_ptr<Builtin>>;
  // ...
};
```

好处：

- **不可能同时是两种值**：variant 保证任一时刻只有一个替代类型；
- **自动内存管理**：字符串、vector、shared_ptr 的析构由编译器生成，不存在手写 free；
- **类型名/相等/打印集中实现**：`type_name()`、`operator==`、`to_string()` 都只写一次。

值是不可变的：求值返回新值，不修改原树。闭包捕获的值、测试里的期望值因此不会被意外改写。

### 为什么函数用 `shared_ptr<Function>` 持有

`Value` 的 variant 需要所有替代类型“完整”，但 `Function` 内含 `Value` 字段（函数体），
形成循环。用 `shared_ptr<Function>` 打破循环：`shared_ptr` 本身是完整类型，
不要求 `Function` 在定义 variant 时已完整。

---

## 3. 环境与闭包

```cpp
class Env {
  EnvPtr parent_;
  std::unordered_map<std::string, Value> vars_;
public:
  std::optional<Value> lookup(const std::string &name) const; // 沿父链向上
  void define(const std::string &name, Value value);          // =：当前作用域
  void define_global(const std::string &name, Value value);   // def：根作用域
};
```

与原版一致的两套定义语义：

- `def` → `define_global`：一直走到根环境再写；
- `=` → `define`：只写当前环境（函数调用时新建的那层）。

### 词法作用域（与原版的一处重要差异）

原版创建 lambda 时挂一个空环境，调用时执行 `f->env->par = e`，
让函数体在“调用方环境”下解析自由变量——这是动态作用域，会导致：

```lisp
(def {make} (\ {n} {(\ {x} {+ x n})}))
(def {f} (make 1))
(def {g} (make 2))
```

这类程序的行为依赖调用顺序，容易出错。

C++ 版改为：`Function::env` 保存**定义时**的环境，调用时新建子环境：

```cpp
auto call_env = std::make_shared<Env>(function.env); // 父作用域 = 定义环境
```

这样 `f` 和 `g` 各自记住自己的 `n`，是真正的闭包（详见 `test_eval.cpp`
的 "closures" 用例）。

### 共享与生命周期

环境用 `shared_ptr` 管理，因为闭包可能比创建它的栈帧活得更久。
引用计数能即时释放普通闭包，但处理不了引用环：把函数保存在它自己捕获的
环境里（局部递归定义、返回的局部闭包等），会形成
`Env -> Value -> Function -> Env` 的环，计数永远不为 0。

C++ 版为此加了一个**标记-清除环回收器**（`gc.hpp` / `gc.cpp`）：

- `Env` / `Function` 构造时登记、析构时注销；
- `gc::collect(root)` 从根环境标记可达对象，再把不可达对象的内部引用
  移到临时容器，最后统一销毁、打断引用环；
- 收集只发生在**安全点**（REPL 每行、每个文件之后），因为求值过程中
  C++ 栈上的 `Value` 不是根。

完整设计与安全点契约见 [gc-and-tco.md](gc-and-tco.md) 第 1～5 节。

---

## 4. 求值器

`cpp/src/eval.cpp` 对外只有两个函数，内部另有 `tail_form` / `apply_call`：

```cpp
Value evaluate(const EnvPtr &env, Value expr);                    // 求值循环
Value call(const EnvPtr &env, const Value &fn, std::vector<Value> args);

// 内部：
std::optional<Value> tail_form(...);        // if / eval 的尾位置特判
CallOutcome apply_call(...);                // variant<Value, TailCall>
```

求值规则（与原版 lval_eval 对应）：

1. **符号**：`env->lookup`；找不到 → `Error("Unbound Symbol 'x'")`；
2. **S-表达式**：逐个求值子项，遇到 Error 立即返回（短路）；
   - 空 → 返回 `()`；
   - 只有一个元素 → 把该元素设为下一轮表达式继续求值（**不调用**）；
   - 否则第一项必须是函数，其余作为实参交给 `apply_call`；
3. **其他**（数字、字符串、Q-表达式、函数）：自求值，原样返回。

`apply_call` 的职责与原来的 `call` 相同，但把“求值函数体”作为 `TailCall`
交还给调用者：

- 内建函数：直接调用，返回 `Value`；
- 用户 lambda：
  - 实参不足 → **部分应用**：把已给的参数绑进新环境，返回新函数；
  - 实参足够 → 绑定固定参数，`&` 变参打包成 Q-表达式，返回
    `TailCall{call_env, body}`；
  - 无变参却多给实参 → 错误。

错误一律作为 `Value::Error` 返回，因此 `if` 可以只求值一个分支、
`load` 可以跳过出错表达式继续执行。

### 尾调用优化

`evaluate` 是一个循环：当前环境与当前表达式是循环变量。`apply_call` 返回
`TailCall` 时，循环只做两次赋值（换环境、换表达式）然后 `continue`，
不会在 C++ 栈上新增帧。`if` / `eval` 在循环内被特判为“跳到下一个表达式”，
因此 `(if ... (f ...) ...)` 里的尾调用同样是常数栈深；用户重定义 `if` 时
特判自动失效。单元素表达式也改为 `continue`，避免分支多压一帧。

非尾递归不受影响（结果还要参与外层运算），仍受栈深限制。
细节和局限见 [gc-and-tco.md](gc-and-tco.md) 第 6 节。

---

## 5. 解析器：手写词法 + 递归下降

原版依赖 mpc（一个 C 正则解析库）。重构版完全移除该依赖，
`cpp/src/parser.cpp` 用一个 ~250 行的 Lexer + Parser 实现同一套文法：

```
number  := -?[0-9]+
symbol  := [a-zA-Z0-9_+*-/\\=<>!&]+
string  := "..."（转义：\n \t \r \\ \"）
comment := ; 到行尾（词法阶段直接跳过）
sexpr   := '(' expr* ')'
qexpr   := '{' expr* '}'
program := expr*
```

设计要点：

- **单 token 预读**的递归下降，读起来和文法一一对应；
- 每个 token 带行列号，`ParseError` 输出 `行:列: 描述`；
- 字符串在**词法阶段**完成解转义，解析器只处理值；
- 注释在词法阶段丢弃，不进语法树（原版是把 comment 当节点再过滤）。

为什么不用 mpc：去掉 C 依赖、错误信息可控、便于断点调试（可以直接在
`parse_expr` 观察递归过程），也更符合“用现代 C++ 重写”的目的。

---

## 6. 内建函数

`cpp/src/builtins.cpp` 里每个内建函数都是一个
`Value(const EnvPtr&, std::vector<Value>)`。错误文本与原版 `LASSERT_*` 宏一致：

| 原版宏             | 本版辅助函数      | 示例输出 |
| ------------------ | ----------------- | -------- |
| `LASSERT_NUM`      | `count_error`     | `Function 'head' passed incorrect number of arguments. Got 2, Expected 1.` |
| `LASSERT_TYPE`     | `type_error`      | `Function 'head' passed incorrect type for argument 0. Got Number, Expected Q-Expression.` |
| `LASSERT_NOT_EMPTY`| `empty_error`     | `Function 'head' passed {} for argument 0.` |

注册表（`install_builtins`）：

| 分类     | 函数 |
| -------- | ---- |
| 定义     | `\` `def` `=` |
| 列表     | `list` `head` `tail` `join` `eval` |
| 数学     | `+` `-` `*` `/` |
| 条件比较 | `if` `==` `!=` `>` `<` `>=` `<=` |
| IO       | `load` `print` `error` |

---

## 7. 与原版 C 的已知差异

除了语言级等价的重构，这里列出**有意**的行为差异（都有测试或注释说明）：

| # | 原版行为 | 本版行为 | 原因 |
|---|----------|----------|------|
| 1 | REPL 按 Ctrl-D 段错误（NULL 传给 mpc） | 正常退出（exit 0） | 修复崩溃 |
| 2 | `(error "%s")` 把用户字符串当 printf 格式串 | 原样作为错误文本 | 安全 |
| 3 | `12abc` 被拆成 `12` 和 `abc` 两个表达式 | 报 `invalid number` | 减少歧义 |
| 4 | 字符串未知转义交给 mpc（可能返回 NULL） | 报 `unknown escape sequence` | 明确失败 |
| 5 | 一行多个表达式时，顶层被当成一个 S-表达式 | 逐个求值、逐个打印 | REPL 更直观 |
| 6 | 动态作用域（`f->env->par = e`） | 词法作用域（闭包） | 语义更正确 |
| 7 | `load` 打印的运行时错误走 stdout | 走 stderr | 便于脚本区分输出与错误 |
| 8 | `(+ )`、`(join)` 等零参数路径会越界（不可达但危险） | 防御性返回错误 | 健壮性 |
| 9 | 注释是语法树节点 | 词法阶段跳过 | 简化 |
| 10 | 手动 `lval_del`，无引用环概念 | `shared_ptr` + 标记-清除环回收（安全点收集） | 长期运行不漏环 |
| 11 | 无尾调用优化，深递归栈溢出 | 蹦床 + `if`/`eval` 特判，尾递归常数栈深 | 递归即循环 |

保留的原版特性（不是 bug，是设计）：

- 单元素 S-表达式不求值调用（`(+)` 返回函数本身）；
- `if` 的空分支返回 `()` 而非 `{}`；
- `head` 返回单元素列表而不是元素本身；
- 布尔用 0/1 表示；
- 部分应用、`&` 变参。

---

## 8. 文件导读

| 文件 | 建议阅读顺序 | 内容 |
| ---- | ------------ | ---- |
| `include/lispy/value.hpp` | 1 | 值的表示，最重要的数据结构 |
| `src/value.cpp` | 2 | 构造函数、类型名、相等比较 |
| `include/lispy/env.hpp` + `src/env.cpp` | 3 | 作用域链、登记/注销 |
| `include/lispy/gc.hpp` + `src/gc.cpp` | 3.5 | 引用环回收（标记-清除） |
| `src/eval.cpp` | 4 | 求值核心（循环 + 尾调用） |
| `src/builtins.cpp` | 5 | 各内建函数与错误检查 |
| `src/parser.cpp` | 6 | 词法与语法分析 |
| `src/printer.cpp` | 7 | 打印 |
| `app/main.cpp` | 8 | REPL 与文件模式 |
| `tests/*.cpp` | 随时 | 可执行的行为规格 |

---

## 9. 测试策略

采用“测试先行”的边界：

- **解析器测试**只关心源码 → 值树（不涉及求值）；
- **求值测试**用 `test_util.hpp` 的 `Machine`（独立环境 + 全部内建函数），
  通过源码字符串驱动，断言结果值或错误文本；
- **错误文本**被逐字断言——因为对语言使用者来说，错误信息也是接口；
- **GC 测试**（`[gc]`）用登记表计数断言“不可达环被回收、可达环不被回收”；
- **TCO 测试**（`[tco]`）用 5～10 万层尾递归直接验证栈深恒定；
- **端到端测试**（CTest `demo_script`）验证可执行文件真的能跑 `.lisp` 文件；
- **ASan/UBSan** 在运行时兜底内存问题。

新增或修改行为时的推荐顺序：

1. 先写失败的测试（描述期望）；
2. 改实现直到测试通过；
3. 如果这是“对原版的修复”，在本文档第 7 节补一行差异说明。
