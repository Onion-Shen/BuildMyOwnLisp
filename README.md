# BuildMyOwnLisp

《Build Your Own Lisp》的练习项目，包含两份实现：

- `lisp/` —— 原版 C 实现（单文件 `main.c` + makefile），保留作对照参考；
- `cpp/`  —— **C++20 重构版**：`std::variant` 值类型、手写解析器（不再依赖 mpc）、
  CMake + CTest + Catch2、Debug/Sanitizer/Release 三套构建环境、完整中文文档；
  引用计数 + 标记-清除环回收、尾调用优化（TCO）。

## 快速开始

需要 CMake ≥ 3.24、Ninja、支持 C++20 `<format>` 的编译器（clang 16+/gcc 13+）。

```bash
# 测试环境：Debug 构建 + 单元测试
cmake --preset debug
cmake --build --preset debug
ctest --preset debug

# 交互式 REPL
./build/debug/cpp/lispy

# 运行示例脚本
./build/debug/cpp/lispy cpp/examples/demo.lisp

# 内存/未定义行为检查
cmake --preset asan
cmake --build --preset asan
ctest --preset asan

# 发布环境：Release 构建 + 测试 + 安装 + 打包
cmake --preset release
cmake --build --preset release
ctest --preset release
cmake --install build/release --prefix build/stage
(cd build/release && cpack)

# 清理所有中间产物（build/、a.out、*.dSYM、发布包等，只留源码）
./scripts/clean.sh --dry-run   # 先预览
./scripts/clean.sh

# 发布推荐：先清理，再从零构建
./scripts/clean.sh
cmake --preset release && cmake --build --preset release
ctest --preset release && (cd build/release && cpack)
```

REPL 里按 `Ctrl+D` 退出（两份实现都已修复 Ctrl-D 段错误）。

## 文档

| 文档 | 内容 |
| ---- | ---- |
| [docs/lisp-guide.md](docs/lisp-guide.md) | Lisp 入门：语法、Q-表达式、闭包、递归、与 C/JS/Python 对照、练习 |
| [docs/compilation.md](docs/compilation.md) | 编译流程：预处理→编译→汇编→链接、CMake、测试环境、发布环境、调试 |
| [docs/architecture.md](docs/architecture.md) | 实现架构：value/env/eval/parser 设计、与 C 原版的差异清单 |
| [docs/gc-and-tco.md](docs/gc-and-tco.md) | 垃圾回收与尾调用优化：为什么需要、方案对比、实现地图、安全点、动手实验 |
| [docs/c-implementation.md](docs/c-implementation.md) | 原版 C 实现：构建、make test/asan、修复记录、与 C++ 版差异 |

## 目录结构

```
.
├── CMakeLists.txt         顶层工程（含 CPack 打包配置）
├── CMakePresets.json      debug / asan / release 三套环境
├── scripts/clean.sh       一键清理中间产物
├── docs/                  中文文档
├── lisp/                  原版 C 实现（make 构建，不参与 CMake）
│   ├── main.c
│   ├── makefile
│   ├── lib/mpc.{c,h}
│   └── tests/             自制断言的单元测试 + REPL 集成测试
└── cpp/                   C++20 重构版
    ├── CMakeLists.txt
    ├── include/lispy/     公开头文件
    ├── src/               实现
    ├── app/main.cpp       REPL / 文件模式
    ├── tests/             Catch2 单元测试
    ├── examples/          stdlib.lisp、demo.lisp
    └── third_party/catch2 内置的 Catch2（单文件合并版，BSL-1.0）
```

## 语言特性

数字、字符串、符号、注释；S-表达式与 Q-表达式；`def`/`=` 两种作用域语义；
lambda、闭包、部分应用、`&` 变参；`list`/`head`/`tail`/`join`/`eval`；
`if` 与比较、结构相等；`load`/`print`/`error`。
详见 [docs/lisp-guide.md](docs/lisp-guide.md)。

## 原版 C 实现

```bash
cd lisp
make          # 生成 a.out（自动探测 readline/libedit）
./a.out       # REPL，Ctrl+D 退出
./a.out x.lisp

make test     # 单元测试 + REPL/文件模式集成测试
make asan     # ASan + UBSan
make clean    # 删除 build/、a.out、.dSYM
```

修复记录、测试说明和设计细节见 [docs/c-implementation.md](docs/c-implementation.md)。

## 测试覆盖

```bash
# C++20 版
./build/debug/cpp/lispy_tests            # 全部用例（89 个测试用例）
./build/debug/cpp/lispy_tests "[eval]"   # 按标签过滤
./build/debug/cpp/lispy_tests "[gc]"     # 引用环回收
./build/debug/cpp/lispy_tests "[tco]"    # 尾调用优化

# 原版 C
cd lisp && make test                     # 41 个断言 + 5 项集成检查
```

C++ 单元测试覆盖解析、打印、环境、求值、内建函数、文件加载、GC 与 TCO；
`ctest` 还包含用编译产物执行 `examples/demo.lisp` 的端到端冒烟测试。
C 版测试复用同一套语义用例，并额外覆盖 EOF、退出码和 `LONG_MIN` 边界。

## License

原项目许可证见 [LICENSE](LICENSE)。Catch2 采用 BSL-1.0，见
`cpp/third_party/catch2/LICENSE.txt`。
