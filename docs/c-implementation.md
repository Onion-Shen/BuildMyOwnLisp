# 原版 C 实现：构建、测试与修复记录

`lisp/` 目录是《Build Your Own Lisp》书中的 C 实现。保留它是为了和
`cpp/` 下的 C++20 重构版对照，同时也作为“不用 CMake 的简单工程”示例。

这份文档说明它怎么构建、怎么测试，以及相对书中代码修了哪些问题。

---

## 1. 快速开始

```bash
cd lisp

make            # 生成 ./a.out
./a.out         # 交互式 REPL，Ctrl+D 退出
./a.out script.lisp   # 执行文件，失败时退出码为 1

make test       # 单元测试 + REPL/文件模式集成测试
make asan       # AddressSanitizer + UBSan 下跑单元测试
make clean      # 删除 build/ 与 a.out（可重复执行）
```

依赖：

- C99 编译器（`cc` 即可，Apple clang / gcc 都行）；
- readline：macOS 自带 libedit；Linux 安装 `libreadline-dev`
  （或 `libedit-dev`）。

makefile 会真正编译+链接一个小程序来探测用哪种 readline：

| 探测结果 | 头文件 | 链接库 | 宏 |
| -------- | ------ | ------ | -- |
| GNU readline | `<readline/readline.h>` | `-lreadline` | `USE_GNU_READLINE` |
| libedit 兼容层 | `<editline/readline.h>` | `-ledit` | `USE_EDITLINE` |

macOS 的 `-lreadline` 实际指向系统 libedit，API 兼容，REPL 行为一致。

### 构建产物

| 路径 | 说明 |
| ---- | ---- |
| `a.out` | REPL / 文件解释器（与书中一致的名字） |
| `build/main.o`、`build/mpc.o` | 目标文件；mpc 是 vendored 第三方代码 |
| `build/tests` | 单元测试 |
| `build/tests-asan` | 消毒器版本单元测试 |

`build/` 与 `a.out` 都在 `.gitignore` 里；根目录的 `./scripts/clean.sh`
也会一并清理（发布前从干净状态开始，见 `docs/compilation.md` §6.4）。

---

## 2. 代码结构

`main.c` 是单文件实现，按下面的顺序组织，每段开头有注释：

| 段落 | 主要内容 |
| ---- | -------- |
| 1. Lisp 值 | `lval` 结构、构造/复制/删除、打印、结构相等、类型名 |
| 2. 环境 | `lenv`（父指针 + 符号/值数组）、`get`/`put`/`def` |
| 3. 内建函数 | 算术、比较、列表、`lambda`、`if`、`load`/`print`/`error`；`LASSERT` 宏族做参数校验 |
| 4. 求值 | `lval_eval`、`lval_eval_sexpr`、`lval_call`（含部分应用与 `&` 变参） |
| 5. 读取 | `lval_read`：把 mpc 语法树转成 `lval` |
| 6. 入口 | 解析器初始化、REPL 循环、文件模式、退出码 |

值用带 `type` 标签的结构体表示（C 没有 `std::variant`）；字符串错误、
Q-Expression、lambda 都挂在同一个结构体里。每次求值都会构造/复制/释放
`lval`，所有权规则是：**函数返回新值，参数由被调方释放**。

---

## 3. 相对书中代码修复的问题

### 3.1 Ctrl-D（EOF）段错误

书中的 REPL：

```c
char *input = readline("lispy> ");
add_history(input);
mpc_parse("<stdin>", input, Lispy, &r);
```

readline 在 EOF 时返回 `NULL`。`add_history(NULL)` 会崩溃；即使跳过它，
`mpc_parse` 内部也会对 `NULL` 做 `strlen`。修复：

```c
if (!input) { break; }          /* EOF：干净退出 */
if (input[0]) { add_history(input); }  /* 空行不入历史 */
```

同时集成测试用 `printf '' | ./a.out` 固定住这个行为。

### 3.2 整数边界上的未定义行为

- `(- LONG_MIN)`：一元取负溢出，是 UB；
- `(/ LONG_MIN -1)`：x86 上直接 SIGFPE。

两处在 `builtin_op` 里显式返回 `Integer Overflow.`。加减乘的普通溢出
通过 makefile 里的 `-fwrapv` 定义为补码回绕（解释器语义），而不是依赖
编译器对 UB 的任意选择。

### 3.3 错误信息截断

`lval_err` 原来固定 512 字节缓冲，长文件名/长错误会被截断。现在先用
`vsnprintf(NULL, 0, ...)` 量长度再分配。

### 3.4 GCC 兼容性

`#pragma mark` 是 Xcode/MSVC 的扩展，GCC 会报 unknown pragma。
改成普通注释分段，macOS 与 Linux 都能干净编译。

### 3.5 文件模式退出码

原来 load 失败/语法错误只打印信息，进程仍然返回 0。现在只要有一个文件
出错就最终返回 1，便于脚本和 CI 判断。

### 3.6 makefile

| 问题 | 修复 |
| ---- | ---- |
| `clean` 用 `rm -r`，文件不存在时报错 | `rm -rf`，可重复执行 |
| 写死 `-ledit`，Linux 上常找不到 | 编译+链接探测 GNU readline / libedit |
| 每次全量编译，mpc 警告混在一起 | 分别产出 `build/*.o`，mpc 单独 `-w` |
| 没有测试入口 | `make test`、`make asan` |
| 编译产物散落 | 目标文件进 `build/`，二进制仍是 `a.out` |

### 3.7 其他小修

- 启动文案从 “Press Ctrl+c” 改为 “Press Ctrl+D”（Ctrl+C 仍是信号终止）；
- `load` 失败信息补上冒号：`Could not load Library: ...`；
- `lval_sexpr()` / `lval_qexpr()` / `lenv_new()` 改为 `(void)` 原型。

---

## 4. 测试

### 4.1 单元测试

`tests/test_lispy.c` 不依赖第三方框架。关键技巧是把实现以“测试模式”
包含进来：

```c
#define main lispy_cli_main
#include "../main.c"
#undef main
```

这样可以直接复用 `lval`、`lenv`、求值器和解析器初始化，而无需把单文件
拆成库；同时测试自己的 `main` 不会被冲突。

每个用例都是真实源码字符串，走完整链路
`mpc 解析 → lval_read → 求值`：

- 数字、一元负号、多参数算术；
- 除零、类型错误、未绑定符号、`error`、空 Q-Expression 校验；
- `LONG_MIN` 取负/除法溢出；
- `def`/`=` 作用域、非法符号定义、参数个数错误；
- lambda、部分应用、`&` 变参、递归（`fact 5 = 120`）；
- `list`/`head`/`tail`/`join`/`eval`；
- `if`、比较、结构相等、字符串相等、空分支；
- `load` 成功/文件不存在/语法错误。

运行：

```bash
make test
# ./build/tests
# 41 checks, 0 failures
```

### 4.2 集成测试

`tests/repl_test.sh` 直接跑二进制，覆盖 REPL 与文件模式的外部行为：

1. `printf '(+ 1 2)\n' | ./a.out`：输出 3，EOF 后退出码 0；
2. 立即 EOF：不崩溃；
3. 文件模式执行脚本；
4. 文件不存在：退出码非 0；
5. 文件语法错误：退出码非 0。

### 4.3 消毒器

```bash
make asan
```

- 单元测试用 `-fsanitize=address,undefined` 重新编译；
- vendored 的 mpc 不开启 UBSan：它把 `void*` 回调强转成函数指针调用，
  会触发 `-fsanitize=function` 的误报；ASan 的堆检查仍覆盖它的 `malloc`；
- Linux 上 ASan 默认还会做 leak 检测（macOS 的 ASan 不支持泄漏检测）。

### 4.4 新增用例

在 `tests/test_lispy.c` 里加一个 `test_xxx` 函数，使用现成的宏：

```c
#define CHECK_NUM(e, src, expected)
#define CHECK_ERR(e, src, needle)
#define CHECK_QEXPR(e, src, count)
```

例如：

```c
static void test_my_feature(lenv *e)
{
  CHECK_NUM(e, "(def {z} 5) (* z z)", 25);
}
```

然后在 `main` 里调用它。需要新的断言形式时，仿照 `check_num` 写一个
`check_xxx(lenv *, const char *, ..., int line)`，用 `report()` 记账。

---

## 5. 与 C++ 版的差异

| 维度 | 原版 C（lisp/） | C++20 版（cpp/） |
| ---- | --------------- | ---------------- |
| 解析 | vendored mpc 语法定义 | 手写词法 + 递归下降，错误带行列号 |
| 值表示 | 带 `type` 的结构体 + `void` 风格字段 | `std::variant`，类型安全 |
| 作用域 | 动态作用域（调用时接调用者环境） | 词法作用域（闭包捕获定义环境） |
| 环境生命周期 | 裸指针 + 复制 | `shared_ptr` + 标记-清除环回收 |
| 深递归 | 每层一个 C 栈帧，尾递归也会溢出 | 尾调用优化（TCO），尾递归常数栈深 |
| 错误信息 | 书中文本 | 基本一致，个别文案更明确 |
| 测试 | 自制断言 + shell 集成测试 | Catch2 + CTest |
| 构建 | makefile | CMake presets + CPack |

作用域差异的实际影响：C 版里嵌套 lambda 不能捕获定义时的变量，例如
`(\ {x} {\ {y} {+ x y}})` 返回的函数在 C 版中看不到 `x`；C++ 版可以。
保留 C 版行为是为了和书中章节对照，需要闭包语义请用 C++ 版。

GC 与 TCO 只实现在 C++ 版：C 版继续用手动 `lval_del`，保持与书中章节一致；
两者的机制见 [gc-and-tco.md](gc-and-tco.md)。

---

## 6. 调试

VS Code 已配置好：

- `Run and Debug` → `原版 C — a.out`：启动前自动 `make`；
- `Tasks: Run Task` → `make test (原版 C)` / `make asan (原版 C)`。

命令行 lldb：

```bash
cd lisp
make
lldb ./a.out
(lldb) run
(lldb) bt
```

调试 REPL 时，Ctrl+D 是正常退出路径；如果旧版本在这里崩溃，`bt` 会看到
`mpc_input_new_string` 对 `NULL` 取长度——这正是 3.1 修复的问题。

---

## 7. 已知限制

- **动态作用域**：见第 5 节，这是书中语义，未在 C 版改动；
- **没有垃圾回收/引用计数**：所有权靠人工约定，测试路径已通过 ASan；
- **mpc 的 `void*` 回调**：第三方代码的 UB，UBSan 无法覆盖它；
- **只支持 ASCII 符号**：与书中语法一致。

需要更安全的实现时，参考 `docs/architecture.md` 里的 C++ 版设计。
