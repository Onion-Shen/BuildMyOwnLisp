# AGENTS.md

本仓库是《Build Your Own Lisp》的练习项目，包含两份**有意并存**的实现：

- `lisp/`：原版 C 实现（C99 + mpc），保持与书中章节对照，**动态作用域**；
- `cpp/`：C++20 重构版，手写解析器、词法作用域、`shared_ptr` + 环回收、尾调用优化。

修改时优先保证**语义正确、错误文本稳定、测试可复现**，不要把两版强行“对齐”。
两版的行为差异是教学材料的一部分，见 `docs/architecture.md` 第 7 节与
`docs/c-implementation.md` 第 5 节。

## 环境

- C++：CMake ≥ 3.24、Ninja、支持 C++20 `<format>` 的编译器（clang 16+ / gcc 13+）。
  无运行时依赖；Catch2 以单文件形式内置于 `cpp/third_party/catch2`。
- C：任意 C99 编译器 + make；readline/libedit 可选，makefile 会自动探测。
- 所有命令都在**仓库根目录**执行（C 命令用 `-C lisp` 或先 `cd lisp`）。

## 常用命令

```bash
# C++ 测试环境
cmake --preset debug
cmake --build --preset debug
ctest --preset debug                  # unit_tests + demo_script

# 直接跑测试/示例
./build/debug/cpp/lispy_tests                 # 全部用例
./build/debug/cpp/lispy_tests "[gc]"          # 环回收
./build/debug/cpp/lispy_tests "[tco]"         # 尾调用
./build/debug/cpp/lispy cpp/examples/demo.lisp

# C++ 内存/未定义行为检查（改 GC、eval、Value 时必须跑）
cmake --preset asan
cmake --build --preset asan
ctest --preset asan

# C++ 发布环境（改 CMake/exports/安装布局时必跑）
cmake --preset release
cmake --build --preset release
ctest --preset release
cmake --install build/release --prefix build/stage
(cd build/release && cpack)

# 原版 C
make -C lisp                # 生成 lisp/a.out
make -C lisp test           # 单元测试 + REPL/文件模式集成测试
make -C lisp asan           # ASan + UBSan（mpc 不参与 UBSan）

# 清理中间产物（只留源码）
./scripts/clean.sh --dry-run
./scripts/clean.sh
```

提交前至少：`ctest --preset debug` 全绿 + `./build/debug/cpp/lispy cpp/examples/demo.lisp`
输出 `demo ok`。改动 GC/eval/Value/Env 时再加 `ctest --preset asan`；
改动 CMake、安装或发布相关配置时再加 release 的构建与打包。

## 构建与清理

- **debug**：`build/debug`，保留符号，日常开发与本地测试。
- **asan**：`build/asan`，Debug + AddressSanitizer + UBSan，GC 生命周期问题的兜底。
- **release**：`build/release`，优化构建；`install`/`cpack` 只从这里取产物。
- 中间产物（`build/`、`lisp/a.out`、`lisp/build/`、`*.dSYM`、`lispy-*.tar.gz`）
  均由 `.gitignore` 排除，提交或打包前可用 `scripts/clean.sh` 清空。
- 不要把 `build/` 里的任何文件、Sanitizer 日志或调试符号提交进仓库。
- `.vscode` 已按“只装 cpptools + lldb-dap”配置；不要引入 CodeLLDB 或 CMake Tools 专用字段。

## 目录

```
docs/        中文文档（lisp-guide / compilation / architecture / gc-and-tco / c-implementation）
lisp/        原版 C：main.c、makefile、lib/mpc、tests/
cpp/         C++20：include/lispy、src、app、tests、examples、third_party/catch2
scripts/     clean.sh
CMakeLists.txt + CMakePresets.json   顶层工程与三套环境
```

C++ 管线：`parser → Value(AST) → eval（Env + GC）→ printer`。
对外入口是 `cpp/include/lispy/lispy.hpp`；`app/main.cpp` 负责 REPL 与文件模式。

## 架构不变量（C++ 版）

- **Value**：`std::variant`，不可变；求值产生新值，不原地修改。
- **Env**：`shared_ptr` 链；`define` 只写当前作用域（`=`），
  `define_global` 走到根（`def`）。闭包捕获**定义时**的环境（词法作用域）。
- **eval**：`evaluate` 是循环（蹦床），当前环境/表达式是循环变量。
  `apply_call` 返回 `variant<Value, TailCall>`；尾调用只做赋值 + `continue`。
  - 单元素 S-表达式返回该元素的值，**不调用**（`(+)` 返回内建函数本身）。
  - `if` / `eval` 在循环内特判；仅当头部解析到**内建**同名函数且参数形状正确时生效。
    错误文本必须由原内建函数生成，不要在求值器里另写一份。
  - 非尾递归保持原语义，允许受栈深限制。
- **GC**：`Env`/`Function` 构造登记、析构注销；`Function` 禁止复制，
  只能 `make_shared<Function>(...)` 就地构造。
  - `gc::collect(root)` 只能在没有宿主侧 `Value` 时调用（安全点：REPL 每行、
    每个文件之后、测试显式调用）。求值栈上的 `Value` 不是根。
  - 清扫必须“先 detach（move 到临时容器）、后统一销毁”，不能边 clear 边析构，
    否则对象可能在自己的成员函数里被销毁。
  - 不要新增 `(gc)` 之类可触发收集的内建函数；统计只读接口
    `gc::collector().live_envs()/live_functions()` 可以用于测试。
- **parser**：手写词法 + 递归下降；token 带行列号；字符串在词法阶段解转义；
  注释在词法阶段丢弃；`12abc` 报错而不是拆成两个表达式。
- **builtins**：签名 `Value(const EnvPtr&, std::vector<Value>)`；
  错误文本是接口，测试逐字断言。
- **load**：文件内运行时错误打印到 stderr 后继续执行；打不开/解析失败返回 Error。
- **错误模型**：运行时错误是 `Value::Error`（不抛异常）；只有解析错误抛 `ParseError`。

## 语义约定（两版共用）

- `if` 只求值选中的分支；分支必须是 Q-表达式，选中后转成 S-表达式求值。
- 布尔用数字 0/1 表示；非零即真。
- `head` 返回单元素列表而不是元素本身；`tail` 不修改原列表。
- 支持部分应用与 `&` 变参；实参不足时返回记住已绑定参数的新函数。
- 单元素 S-表达式不调用（因此无法零参数调用函数）。
- 空 S-表达式求值为 `()`；`if` 的空分支结果也是空 S-表达式。
- **C 版是动态作用域**（调用时接调用者环境），C++ 版是词法作用域。
  这是有意差异：修 C 版作用域前先确认是否要同步书中语义与文档。

## 测试要求

- C++：使用 Catch2（`TEST_CASE("...", "[tag]")`）。
  引擎行为优先通过 `test_util.hpp` 的 `Machine`（独立环境 + 全部内建）驱动源码字符串。
- 每个用例至少覆盖：正常路径、边界（空串/空列表/Unicode 不需要，但空表达式要）、错误路径。
- **错误文本逐字断言**；改文案时同步更新 `test_builtins.cpp` / `test_eval.cpp` / 文档示例。
- **GC 测试**（`[gc]`）：注册表是进程级的，先 `m.collect()` 清掉其他用例的垃圾；
  收集前必须释放测试持有的 `Value`；用计数增量断言，不要假设绝对数量。
- **TCO 测试**（`[tco]`）：深度要显著超过默认 C 栈能承受的帧数（5～10 万），
  同时保留非尾递归回归用例，确认结果不变。
- 改 `evaluate` / `apply_call` / `tail_form`：跑 `[tco]` + 全量 + asan。
- 改 GC / Env / Function 生命周期：跑 `[gc]` + 全量 + asan。
- 原版 C：`lisp/tests/test_lispy.c` 通过 `#define main` 包含 `main.c`，
  自制 `CHECK_*` 宏；`lisp/tests/repl_test.sh` 覆盖 EOF、退出码与文件模式。
  `mpc.o` 在 `make asan` 中不打 sanitizer（vendored 代码的 `-fsanitize=function` 误报）。
- 不要为了让测试通过而放宽断言；先判断是测试期望错还是实现错。

## 修改检查清单

**新增内建函数**
1. `cpp/src/builtins.cpp` 实现 + 注册，错误文本与既有风格一致；
2. `cpp/tests/test_builtins.cpp` 覆盖正常/数量/类型/边界；
3. 更新 `docs/architecture.md` 的内建函数表、`docs/lisp-guide.md`、README 特性列表。

**新增语法**
1. parser/lexer（错误带行列号）→ `printer.cpp` → `eval.cpp`（及 TCO 路径）；
2. 补解析、打印、求值测试与错误路径；
3. 更新 `docs/lisp-guide.md` 语法说明与 `docs/architecture.md`。

**改动 GC**
1. 保持“登记一次、detach 后销毁”的顺序；
2. `[gc]` 用例覆盖可达/不可达、重复收集、部分应用闭包；
3. ASan 必须干净；更新 `docs/gc-and-tco.md`。

**改动求值/TCO**
1. 保留单元素规则、`if`/`eval` 特判的“仅内建生效”条件；
2. 不改变现有错误文本；`[tco]` 深递归 + 非尾递归回归都要跑；
3. 同步 `docs/architecture.md` 第 4 节与 `docs/gc-and-tco.md`。

**改动构建/打包/安装**
1. 从零验证：`./scripts/clean.sh` → release 构建 → `ctest` → `cpack`；
2. 检查发布包只含二进制/示例/文档，不含 `src/`、`build/`、`*.dSYM`；
3. 跑一次 `make -C lisp test` 确认两套构建互不影响。

## 代码风格

- C++20，无运行时依赖；C++ 源文件名小写（`gc.cpp`、`eval.cpp`）。
- 头文件用 `#pragma once`；公开头文件放在 `cpp/include/lispy/`。
- 编译警告视为错误基线：`-Wall -Wextra -Wpedantic -Wshadow` 不应新增警告。
- 注释解释“为什么”和算法不变量，别复述代码；教学模块可写必要步骤说明。
- 文档是交付物：行为、错误文本、构建流程变更必须同步到 `docs/` 与 README。
- 不要用环境变量分叉两版语义；两版差异必须写在文档里。
