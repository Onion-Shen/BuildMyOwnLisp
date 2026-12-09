# 编译、测试与发布流程说明

这份文档解释本项目从“一堆 .cpp 文件”到“可执行的 lispy”到底发生了什么，
以及测试环境（Debug + Sanitizer）和发布环境（Release + 安装/打包）怎么用。

适合刚重新捡起编译型项目、想搞清楚每一步的人。

---

## 1. 本项目的工具链要求

| 工具    | 最低版本 | 本机验证版本 | 用途                          |
| ------- | -------- | ------------ | ----------------------------- |
| CMake   | 3.24     | 4.4.4        | 配置、构建、测试、打包        |
| Ninja   | 任意     | 1.13.2       | 实际的构建执行器（比 make 快）|
| clang++ | 支持 C++20 与 `<format>` | Apple clang 21 | 编译 C++ 源码     |

> 关于 `std::format`：本项目用它在错误信息里做字符串格式化。
> 需要 libc++ 17+ 或 libstdc++ 13+；太老的编译器会报 `'format' file not found`。

`lisp/` 下的原版 C 实现不用 CMake，只需要 C99 编译器 + readline：
macOS 自带 libedit，Linux 安装 `libreadline-dev` 或 `libedit-dev`。
它的构建、测试与修复记录见 [c-implementation.md](c-implementation.md)。

检查你的环境：

```bash
cmake --version
ninja --version
clang++ --version
```

---

## 2. 从一个 .cpp 到可执行文件：四个阶段

CMake 只是“帮你生成构建命令并调用编译器”。真正把源码变成二进制的是编译器，
它内部经历四个阶段（以 `cpp/src/parser.cpp` 为例）：

```bash
cd cpp

# 1) 预处理：展开 #include / #define，得到纯 C++ 文本
clang++ -std=c++20 -Iinclude -E src/parser.cpp -o /tmp/parser.i

# 2) 编译：C++ 文本 -> 汇编
clang++ -std=c++20 -Iinclude -S src/parser.cpp -o /tmp/parser.s

# 3) 汇编：汇编 -> 目标文件（机器码 + 符号表）
clang++ -std=c++20 -Iinclude -c src/parser.cpp -o /tmp/parser.o

# 4) 链接：多个 .o + 系统库 -> 可执行文件
clang++ /tmp/parser.o /tmp/value.o ... -ledit -o /tmp/lispy
```

理解这四步有助于排查三类典型问题：

| 报错出现在   | 常见原因                                     |
| ------------ | -------------------------------------------- |
| 预处理阶段   | 头文件找不到（`-I` 路径不对）                |
| 编译阶段     | 语法/类型错误（C++ 代码问题）                |
| 链接阶段     | 函数“声明了没定义”，或没链接对应库（如 readline）|

本项目里，`-Iinclude` 对应 `cpp/include`；`-ledit` 对应 macOS 自带的
libedit（它提供了 `<readline/readline.h>` 的兼容实现）。

---

## 3. 本项目的构建单元

```
cpp/
├── include/lispy/          公开头文件（接口声明）
│   ├── value.hpp           值类型 Value / Function / Builtin
│   ├── env.hpp             作用域链 Env
│   ├── parser.hpp          词法 + 语法分析入口
│   ├── printer.hpp         值 -> 文本
│   ├── eval.hpp            求值器
│   ├── builtins.hpp        内建函数注册
│   └── lispy.hpp           汇总头文件
├── src/                    实现（6 个 .cpp -> liblispy_core.a）
├── app/main.cpp            REPL / 文件模式（-> 可执行文件 lispy）
├── tests/                  Catch2 单元测试（-> 可执行文件 lispy_tests）
└── examples/               .lisp 示例脚本
```

依赖方向很简单：

```
app/main.cpp ──> lispy_core ──(include)──> lispy/*.hpp
tests/*.cpp  ──> lispy_core
lispy_core   = value + env + parser + printer + eval + builtins
```

核心库不依赖 readline；只有 REPL 可执行文件需要它。所以单元测试可以在
没有 readline 的机器上编译运行。

---

## 4. CMake 是怎么工作的

### 4.1 三个阶段

```bash
cmake --preset debug      # 1. configure：探测编译器、生成 build/debug/build.ninja
cmake --build --preset debug  # 2. build：ninja 按依赖关系编译、链接
ctest --preset debug      # 3. test：运行注册过的测试
```

`CMakePresets.json` 把常用参数固化下来，避免每次手敲一长串选项：

| Preset    | 构建目录        | 用途                                  |
| --------- | --------------- | ------------------------------------- |
| `debug`   | `build/debug`   | 日常开发：`-g`、无优化、带断言        |
| `asan`    | `build/asan`    | 内存/未定义行为检查：ASan + UBSan     |
| `release` | `build/release` | 发布：优化、可用于安装与打包          |

对应关系（CMake 术语）：

- `CMAKE_BUILD_TYPE=Debug` 会加 `-g`（调试符号），`Release` 会加 `-O3 -DNDEBUG`；
- Debug 构建允许 lldb 精确停在源码行；Release 构建代码更快，但单步调试体验会变差。

### 4.2 生成器为什么用 Ninja

`-G Ninja` 让 CMake 生成 Ninja 构建文件。它和 Make 做同一件事，
只是更快、输出更清晰。你仍然可以直接用 `cmake --build`，不需要记住 ninja 命令。

### 4.3 编译选项

`cpp/CMakeLists.txt` 里对项目代码开启：

```
-Wall -Wextra -Wpedantic -Wshadow
```

Catch2 的打包源码用 `-w` 关闭警告，避免第三方代码噪音。

C++ 标准通过 `target_compile_features(lispy_core PUBLIC cxx_std_20)` 传播给所有使用方。

---

## 5. 测试环境

测试环境的目标是“尽可能早、尽可能狠地发现问题”。

### 5.1 组成

| 组件       | 作用                                             |
| ---------- | ------------------------------------------------ |
| Catch2     | 单元测试框架（`cpp/third_party/catch2`，已内置） |
| CTest      | CMake 的测试驱动，统一执行测试并汇报             |
| Debug 构建 | 保留符号、便于断言和断点                         |
| ASan/UBSan | 运行时检查越界、悬垂指针、未定义行为等           |

### 5.2 常用命令

```bash
# 跑全部测试（unit_tests + demo_script）
ctest --preset debug

# 看详细输出
./build/debug/cpp/lispy_tests

# 只跑某个标签（标签写在 TEST_CASE 的第二个参数里，如 "[eval]"）
./build/debug/cpp/lispy_tests "[eval]"

# 只跑名字匹配的用例
./build/debug/cpp/lispy_tests "*variadic*"

# 内存检查
cmake --preset asan && cmake --build --preset asan && ctest --preset asan
```

### 5.3 测试都覆盖了什么

| 文件                 | 内容                                              |
| -------------------- | ------------------------------------------------- |
| `tests/test_parser.cpp`  | 词法/语法、转义、注释、各类语法错误           |
| `tests/test_printer.cpp` | 值 -> 文本、字符串转义、lambda 打印           |
| `tests/test_env.cpp`     | 作用域链、`define` / `define_global` 语义     |
| `tests/test_eval.cpp`    | 求值、算术、闭包、变参、部分应用、递归、条件  |
| `tests/test_builtins.cpp`| list/head/tail/join/eval/print/error          |
| `tests/test_load.cpp`    | `load` 成功、失败、文件内错误继续执行         |
| `tests/test_gc.cpp`      | 不可达环被回收、可达环保留、登记表计数一致    |
| `tests/test_tco.cpp`     | 5～10 万层尾递归、互递归、错误文本不变        |

`demo_script` 是端到端测试：用编译出来的 `lispy` 可执行文件跑
`cpp/examples/demo.lisp`，检查输出里有 `demo ok`。

GC 与 TCO 的原理、安全点契约和实验步骤见 [gc-and-tco.md](gc-and-tco.md)。

### 5.4 新增一个测试

1. 在 `cpp/tests/` 新建 `test_xxx.cpp`，`#include <catch_amalgamated.hpp>`；
2. 写 `TEST_CASE("名字", "[标签]") { ... }`；
3. 把文件加到 `cpp/CMakeLists.txt` 的 `lispy_tests` 源文件列表；
4. `cmake --build --preset debug && ctest --preset debug`。

---

## 6. 发布环境

发布环境的目标是“可安装、可分发的优化构建”。

### 6.1 Release 构建与测试

```bash
cmake --preset release
cmake --build --preset release
ctest --preset release        # 发布前同样跑一遍测试
```

### 6.2 安装

```bash
cmake --install build/release --prefix build/stage
```

安装后的目录结构：

```
build/stage/
├── bin/lispy
└── share/lispy/
    ├── examples/  (stdlib.lisp, demo.lisp)
    └── docs/      (本目录下的文档)
```

### 6.3 打包

```bash
cd build/release && cpack
# 生成 lispy-0.2.0-Darwin.tar.gz 和 .zip
```

`CPack` 的配置在顶层 `CMakeLists.txt` 里。

### 6.4 清理中间产物

`build/` 下的目标文件、install stage、cpack 包，以及原版 C 的 `lisp/a.out`
都只是中间产物，**不进入版本库，也不应该出现在发布流程的起点**。
根目录的 `.gitignore` 已经排除它们；一键清理由 `scripts/clean.sh` 完成：

```bash
./scripts/clean.sh --dry-run   # 先看会删什么
./scripts/clean.sh             # 真正删除
```

删除范围：

| 路径 | 说明 |
| ---- | ---- |
| `build/`、`build-*/` | 各 preset 构建树、`build/stage` 安装目录、打包产物 |
| `lisp/a.out`、`lisp/build/`、`*.dSYM/` | 原版 C 的二进制、对象文件、测试程序与 macOS 调试符号 |
| 根目录 `lispy-*.tar.gz` / `.zip` | 兜底：误在根目录执行 cpack 生成的包 |
| `.cache/`、`Testing/` | clangd 缓存、误在源码根目录跑 ctest 的记录 |

脚本不会碰源码、`.git` 和 `cpp/third_party/catch2`，删掉的都能重新生成。
原版 C 实现另有 `cd lisp && make clean`。

**发布时从零开始**，避免旧产物混进包里：

```bash
./scripts/clean.sh
cmake --preset release
cmake --build --preset release
ctest --preset release
cmake --install build/release --prefix build/stage
(cd build/release && cpack)
```

VS Code 任务 `release: 从零构建并打包` 就是这条命令链；
`clean: 清理中间产物` / `clean: 预览将删除的内容` 对应上面两个脚本调用。

CI 里也有对应保障：构建 + 测试完成后执行 `git status --porcelain`，
要求源码树完全干净——构建只允许写 `build/`（已被忽略），
一旦有文件被写进源码目录，CI 直接失败。

### 6.5 持续集成（CI）

`.github/workflows/ci.yml` 定义了三类任务，和本地环境一一对应：

- **test**：Ubuntu / macOS 上 Debug 构建 + CTest；
- **sanitizers**：macOS 上 ASan/UBSan 构建 + CTest；
- **release**：Release 构建 + CTest + `cpack`，并上传打包产物。

---

## 7. 调试

### 7.1 VS Code（推荐）

需要扩展：`ms-vscode.cpptools`（调试与 IntelliSense，仓库已在
`.vscode/extensions.json` 中推荐）。`ms-vscode.cmake-tools` 可选，
装上后会自动读取 `CMakePresets.json`。

仓库自带 `.vscode/launch.json` 和 `.vscode/tasks.json`：

- `Tasks: Run Task` → `cmake: configure (debug)` / `cmake: build (debug)` /
  `ctest (debug)` / `cmake: build (asan)` / `package (release)` /
  `release: 从零构建并打包` / `clean: 清理中间产物` / `make (原版 C)`
- `Run and Debug` 选择：
  - **Lispy C++ — REPL**：交互式调试（在集成终端里可直接输入表达式）；
  - **Lispy C++ — demo.lisp**：带参数运行示例脚本；
  - **Lispy C++ — 单元测试**：调试 Catch2 用例；
  - **原版 C — a.out**：调试 `lisp/` 下的 C 实现。

所有配置都设置了 `preLaunchTask`，按下 F5 时会自动先 configure + build，
不需要手动编译。

断点建议：

- `cpp/src/eval.cpp`：`evaluate` / `apply_call`，观察值的流转；尾递归时
  调用栈里只有一层 `evaluate`，循环变量 `expr`/`current` 会不断变化；
- `cpp/src/gc.cpp`：`Collector::collect` / `mark_value`，观察标记与清扫；
- `cpp/src/parser.cpp`：`Parser::parse_expr`，观察 token 如何变成树；
- `cpp/src/builtins.cpp`：任意内建函数，观察参数检查。

### 7.2 命令行 lldb

```bash
lldb build/debug/cpp/lispy
(lldb) breakpoint set --name lispy::evaluate
(lldb) run cpp/examples/demo.lisp
(lldb) bt            # 调用栈
(lldb) frame variable # 当前帧的局部变量
(lldb) p expr        # 打印表达式对象
```

对 REPL 调试时可以直接 `run`（无参数），在终端里输入表达式触发断点。

### 7.3 Sanitizer 辅助

```bash
cmake --preset asan && cmake --build --preset asan
./build/asan/cpp/lispy cpp/examples/demo.lisp
```

如果出现 ASan 报告，它会直接给出越界/悬垂访问的源码行号，比崩溃后猜要快得多。

---

## 8. 常见问题

**Q: `cmake --preset` 报找不到 Ninja？**
安装 Ninja（`brew install ninja` 或 `apt install ninja-build`），或修改
`CMakePresets.json` 里的 generator。

**Q: 提示 `'format' file not found`？**
编译器太老，需要支持 C++20 `<format>` 的版本（clang 16+/gcc 13+）。
如果无法升级，可以把 `std::format` 替换为 `std::ostringstream`。

**Q: 链接时报 `Undefined symbols: _readline / _add_history`？**
REPL 需要 readline/libedit。Linux 上安装 `libreadline-dev`；
或配置时加 `-DLISPY_USE_READLINE=OFF`，REPL 会退化为 `std::getline`（无历史/补全）。

**Q: 为什么 `(+)` 不报“参数不够”而是返回 `<builtin>`？**
这是 Lisp 的求值规则：只有一个元素的 S-表达式直接返回该元素的值，
不会被当成零参数调用。详见 `docs/lisp-guide.md` 第 9.1 节。

---

## 9. 修改项目时的检查清单

- [ ] 新增 `.cpp`：加入 `cpp/CMakeLists.txt` 对应 target 的源文件列表；
- [ ] 新增公开头文件：放在 `cpp/include/lispy/`，必要时加入 `lispy.hpp`；
- [ ] 新增内建函数：在 `cpp/src/builtins.cpp` 里注册，并补单元测试；
- [ ] 修改语义：先改/加测试，再改实现（测试即规格）；
- [ ] 提交前跑：`ctest --preset debug && ctest --preset asan && ctest --preset release`；
- [ ] 提交前确认：`git status` 里只有源码改动，没有 `build/`、`a.out`、
      `*.dSYM` 或 `lispy-*.tar.gz`（必要时先 `./scripts/clean.sh`）；
- [ ] 发布前从干净状态开始：`./scripts/clean.sh` 后再走 Release 构建/测试/打包。
