# 垃圾回收与尾调用优化（C++ 版）

本文讲两件在 Lisp 解释器里经常被“下一版再说”的事：

1. **垃圾回收（GC）**：`shared_ptr` 引用计数已经能处理大多数内存，
   但处理不了引用环；
2. **尾调用优化（TCO）**：递归是 Lisp 唯一的循环手段，不做 TCO，
   递归深度就直接等于 C++ 调用栈深度，几万层就会爆栈。

两份实现的分工：C++ 版（`cpp/`）实现 RC + 标记-清除环回收和 TCO；
原版 C 版（`lisp/`）保持“手动 free、无 TCO”，继续作为对照。
两版的匹配/求值语义在这里没有分叉。

建议先读 [architecture.md](architecture.md) 的第 2～4 节，了解值、环境与求值器。

---

## 1. 为什么需要 GC：引用计数漏掉的环

C++ 版的值与环境用 `shared_ptr` 管理：

```cpp
using EnvPtr = std::shared_ptr<Env>;

struct Function {
  std::vector<std::string> params;
  std::optional<std::string> rest;
  Value body;
  EnvPtr env;   // 定义时的环境（闭包）
};
```

`shared_ptr` 是**引用计数**：最后一个持有者离开时立刻析构。对树状结构足够，
但下面这段 Lisp 会造出一个环：

```lisp
(def {make} (\ {dummy} {list (= {f} (\ {} {f})) f}))
(make 0)   ; 返回的列表里含有 f
```

调用 `make` 时新建了一个调用环境 `call_env`，函数体在它里面执行：

```
call_env.vars_["f"] ──► Value ──► shared_ptr<Function> f
        ▲                                   │
        └──────────── f.env（捕获的环境）────┘
```

宿主把返回值丢掉以后：

- `f` 还被 `call_env` 的表引用（计数 1）；
- `call_env` 还被 `f.env` 引用（计数 1）。

互相引用，计数永远不会到 0，两个对象都泄漏。全局递归函数也有同样的环
（`root env` ↔ `Function`），只是它被根环境引用，属于“可达垃圾”，不需要回收；
一旦根环境本身被释放（比如测试里 `Machine` 析构），这个环才变成真正的垃圾。

> 结论：**引用计数 + 一个专门回收“不可达环”的标记-清除器**。既保留了 RC
> 的即时回收，又不需要把整个值系统改成追踪式 GC。

---

## 2. 方案对比

| 方案 | 优点 | 缺点 | 本项目是否采用 |
| ---- | ---- | ---- | -------------- |
| 只用 `shared_ptr` | 零额外代码、即时回收 | 环泄漏 | ✗（现状） |
| RC + 环回收（本文） | 改动小、保留即时析构、教学清晰 | 需要登记表、只能在安全点收集 | ✓ |
| 纯标记-清除/复制 GC | 一劳永逸 | 要把所有 `shared_ptr`/`Value` 改成受管指针，改动巨大 | ✗ |

“环回收”的关键观察：**不可达的环，其内部所有引用都来自环内**。只要把环内
对象之间的引用断开，引用计数自然归零，RC 会完成剩下的析构和级联释放。

---

## 3. 实现地图

| 文件 | 职责 |
| ---- | ---- |
| `cpp/include/lispy/gc.hpp` | `gc::Collector` 的接口与安全点契约说明 |
| `cpp/src/gc.cpp` | 登记表、标记、清扫 |
| `cpp/include/lispy/env.hpp`、`src/env.cpp` | 构造登记 / 析构注销；`gc_detach_children` |
| `cpp/include/lispy/value.hpp`、`src/value.cpp` | `Function` 的登记、注销与 detach；禁止复制 |
| `cpp/src/eval.cpp` | TCO 循环（与 GC 无耦合） |
| `cpp/app/main.cpp` | REPL/文件模式的安全点：每行/每个文件后调用 `gc::collect(env)` |
| `cpp/tests/test_gc.cpp`、`test_tco.cpp` | 行为规格 |

### 3.1 登记表与轮次标记

`Env` 和 `Function` 在构造时把自己登记进回收器，析构时注销：

```cpp
Env::Env(EnvPtr parent) : parent_(std::move(parent))
{
  gc::collector().add_env(this);
}
Env::~Env() { gc::collector().remove_env(this); }
```

`Function` 还额外**禁止复制**。这不是洁癖：如果先构造一个临时 `Function`
再拷贝进 `make_shared`，登记表里存的是临时对象的地址，GC 永远找不到真正的
那个。所以 `Value::lambda` 直接用 `std::make_shared<Function>(...)` 就地构造，
让构造函数只执行一次。

回收器维护两个裸指针集合（`envs_`、`fns_`）和一个轮次号 `epoch_`。
每个对象有一个 `gc_epoch` 字段：等于当前轮次表示“本轮已标记为可达”。

### 3.2 标记：从根出发走一遍对象图

`collect(root)` 先把轮次加一（所有对象自动变为“未标记”），然后从根环境出发：

```
mark_env(root)
  ├── parent_（父环境，递归）
  └── vars_ 中的每个 Value
        ├── expression → 递归所有 items
        └── function   → mark_function
                            ├── Function::env
                            └── Function::body 中的所有 Value
```

数字、符号、字符串、错误、内建函数都不含指向 `Env`/`Function` 的引用，
标记阶段直接跳过。内建函数的 `std::function` 当前都不捕获环境；如果以后
有内建函数捕获了闭包，这里必须补上（文档与代码注释里都留了提醒）。

### 3.3 清扫：先 detach，再统一销毁

最直觉的写法是“把不可达对象的孩子清空”：

```cpp
for (Env *e : dead) e->parent_.reset(), e->vars_.clear();  // 错误示范
```

这会踩一个隐蔽的坑：清空 `vars_` 时，最后一个 `shared_ptr<Function>` 被释放，
若该函数正好持有**当前这个 Env**，`Env` 的引用计数归零，会在
`gc_clear_children()` 成员函数内部把自己析构掉，随后继续访问已释放的
`this`——use-after-free。

正确做法是**搬运而不是销毁**：

1. 把所有垃圾对象的 `parent_`、`vars_`、`Function::env`、`Function::body`
   用 `std::move` 搬进回收器里的临时容器。移动只转移所有权，引用计数不变，
   因此这一步不会触发任何析构；
2. 所有对象都断开后，让临时容器析构。此时垃圾对象之间已经没有边，
   引用计数级联归零，析构函数按正常顺序执行并注销自己。

`Env::gc_detach_children` 与 `Function::gc_detach_children` 就是这两个搬运点。
清扫结束后返回“登记表减少了多少对象”，方便测试断言。

### 3.4 不变式

- 每个 `Env` / `Function` 恰好登记一次（复制被禁止，构造即登记）；
- 回收器本身用 `new` 故意泄漏（`gc::collector()` 中的静态指针），
  保证它比所有对象活得久，避开静态析构顺序问题；
- 解释器是单线程的，登记表不加锁。

---

## 4. 安全点契约（务必先读）

**`gc::collect` 只能在没有宿主侧 `Value` 的时候调用。**

标记阶段的根只有显式传入的 `root`。求值过程中，C++ 栈上的中间值（正在求值的
参数、刚算出的闭包）不是根；此时收集会把它们误判为垃圾，轻则逻辑错误，
重则拿到已销毁的对象。

因此，收集点固定在：

- REPL：每行表达式**全部求值并打印完**之后（`app/main.cpp` 的 `run_repl`）；
- 文件模式：每个 `.lisp` 文件执行完之后；
- 测试：`Machine::collect()` 显式触发，调用前先把测试持有的 `Value` 释放。

这也是为什么**没有**提供 `(gc)` 这样的内建函数：内建函数运行时，
调用方的实参还活在 C++ 栈上，收集是不安全的。统计信息可以安全读取
（`gc::collector().live_envs()` / `live_functions()`），测试里就是这么做的。

---

## 5. 动手实验

```bash
cmake --preset debug && cmake --build --preset debug

# 只跑 GC 用例
./build/debug/cpp/lispy_tests "[gc]"

# ASan/UBSan 下再跑一遍（环回收最容易暴露生命周期错误）
cmake --preset asan && cmake --build --preset asan
./build/asan/cpp/lispy_tests "[gc]"
```

`test_gc.cpp` 里有一个值得跟着断点走一遍的用例：

```cpp
m.eval("(def {make} (\\ {dummy} {list (= {f} (\\ {} {f})) f}))");
const Counts before = snapshot();
{
  const Value leaked = m.eval("(make 0)");   // 宿主持有返回值
}                                            // 宿主放手：环还在
const std::size_t reclaimed = m.collect();   // 标记 → 清扫
CHECK(reclaimed >= 2);                       // Env + Function
```

观察点：

1. 在 `Value::lambda` 里下断点，确认只构造一次，`add_function` 得到的是
   最终对象的地址；
2. 在 `Collector::mark_value` 里看 `f` 是否被标记（不可达时不会）；
3. 在 `Collector::collect` 末尾看 `envs_`/`fns_` 的大小变化；
4. 打开 ASan 跑，确认 detach 顺序没有 use-after-free。

也可以在 REPL 里手动验证“每行结束后自动收集”：

```lisp
lispy> (def {make} (\ {dummy} {list (= {f} (\ {} {f})) f}))
()
lispy> (make 0)
{() (\ {} {f})}
lispy> (+ 1 2)
3
```

第二行打印出的环在打印完成后立即被本行的安全点回收；第三行照常工作。
想观察计数，请用测试里的 `snapshot()`，而不是在语言里暴露 GC 给用户。

---

## 6. 尾调用优化

### 6.1 问题

不做 TCO 时，每次函数调用都对应一次 C++ 递归调用 `call(...)`：

```cpp
// 旧实现（示意）
Value call(const EnvPtr &env, const Value &fn, std::vector<Value> args)
{
  // ...绑定参数、变参打包...
  return evaluate(call_env, Value::sexpr(function.body.items())); // 递归
}
```

`(sum 100000 0)` 这种尾递归会压 10 万层 C++ 栈，直接段错误。
而 Lisp 里“用递归写循环”是常态，所以 TCO 不是锦上添花，而是可用性要求。

**尾调用**的判定：函数调用的结果被直接返回，调用方拿到结果后不再做任何事。
例如：

```lisp
(def {sum} (\ {n acc} {if (== n 0) {acc} {(sum (- n 1) (+ acc n))}}))
```

`(sum ...)` 在 `if` 的分支里，是尾位置；`(+ acc n)` 是它的实参，不是尾位置。
反过来 `(* n (fact (- n 1)))` 里的 `fact` 调用算完还要乘，不是尾调用。

### 6.2 蹦床（trampoline）

`evaluate` 改成一个循环，当前环境和当前表达式是循环变量：

```cpp
Value evaluate(const EnvPtr &env, Value expr)
{
  EnvPtr current = env;
  while (true)
  {
    // 符号 / 自求值：直接返回
    // S-表达式：若是 if/eval 特判 → expr = 下一个表达式; continue;
    //            否则求值完实参后调用 apply_call
    auto outcome = apply_call(current, fn, std::move(args));
    if (auto *tail = std::get_if<TailCall>(&outcome))
    {
      current = std::move(tail->env);   // 换环境
      expr    = std::move(tail->expr);  // 换表达式
      continue;                          // 复用同一个栈帧
    }
    return std::get<Value>(outcome);
  }
}
```

`apply_call` 把原来 `call` 的“准备调用”拆出来，返回：

```cpp
using CallOutcome = std::variant<Value, TailCall>;
```

- 内建函数、部分应用、错误 → `Value`（最终结果）；
- 用户 lambda 的完整调用 → `TailCall{call_env, body_sexpr}`，交给循环继续。

公开的 `call()` 仍然保留，语义不变（内部转调 `apply_call`，遇到 `TailCall`
再调用 `evaluate`），只是外部入口本身不做 TCO。

### 6.3 if / eval 特判

如果让 `if` 走普通内建函数，`if_impl` 内部还要调用一次 `evaluate`，每层
`if` 又会多一帧，TCO 前功尽弃。所以求值循环在求值实参前识别：

- 头部符号解析到**内建的** `if`，且形状是 `(if cond then else)`：
  先求值 `cond`，然后直接跳到被选中分支（不额外建帧）；
- 头部符号解析到**内建的** `eval`，且形如 `(eval q)`：
  先求值 `q`，得到 Q-表达式后直接跳进它的 `items`。

两个细节保证语义不变：

1. **用户重定义同名函数时特判失效**：先 `env->lookup`，只有拿到 `Builtin`
   且名字匹配才走快路径。`(def {if} (\ {a b c} {42}))` 之后，`(if ...)`
   就是普通函数调用（实参全部先求值）。
2. **错误文本逐字保留**：参数个数/类型不合法时，把已求值的实参交给原内建
   函数去报错，而不在求值器里另写一套错误信息。

此外，单元素 S-表达式 `(x)` 也改成“把 `x` 设为下一轮表达式再 continue”，
而不是递归求值。否则 `if` 分支 `{(f ...)}` 会多出一帧，正好抵消上面的优化。

### 6.4 局限（有意保留）

- 只有**尾位置**的调用被优化。非尾递归（阶乘、树遍历等）深度仍然受栈限制；
- 内建函数内部的 `evaluate`（除了 `if`/`eval` 的特判）不是尾调用；
- C++ 调试器的调用栈里看不到“深递归的每一层”，只剩循环——这是 TCO 的
  正常现象，调试时把断点打在 `evaluate` 的循环体内观察 `expr`；
- 原版 C 实现没有 TCO，深度递归会栈溢出（见 `docs/c-implementation.md`）。

---

## 7. 与原版 C 的差异

| 方面 | `lisp/main.c` | `cpp/` |
| ---- | ------------- | ------ |
| 内存管理 | `lval_del` / `lenv_del` 手动释放，漏一处就泄漏 | `shared_ptr` 自动 RC |
| 引用环 | 不会形成（环境是裸指针 + 手动栈式管理） | RC 无法回收环；由 `gc::Collector` 在安全点回收 |
| 尾调用 | 无，深递归栈溢出 | 蹦床 + `if`/`eval` 特判，尾递归栈深恒定 |
| 收集时机 | 每次 `lval_del` 立即释放 | RC 立即释放；环在 REPL 每行/每个文件之后统一回收 |

语义（包括错误文本和 `if` 的惰性）两版保持一致；这些差异属于实现方式，
不是语言差异。

---

## 8. 建议阅读顺序

1. `cpp/include/lispy/gc.hpp`：先看注释里的安全点契约；
2. `cpp/src/gc.cpp`：标记和 detach 清扫；
3. `cpp/src/env.cpp`、`cpp/src/value.cpp`：登记/注销与就地构造；
4. `cpp/src/eval.cpp`：`tail_form` → `apply_call` → 主循环；
5. `cpp/tests/test_gc.cpp`、`cpp/tests/test_tco.cpp`：把行为当作规格来读；
6. 回到 [architecture.md](architecture.md) 第 3、4 节，对照整体结构。

---

## 9. 如果从零实现，按这个顺序做

1. 先写复现泄漏的测试（用登记表计数或 `weak_ptr` 观察），确认 RC 漏环；
2. 给 `Env`/`Function` 加构造登记、析构注销，禁止复制；
3. 实现标记：根 → 父环境 → 变量表 → 表达式 items → 函数 → 函数体；
4. 实现清扫：**先 move 出所有孩子，再让容器析构**（不要边清边析构）；
5. 在 REPL 每行结束后调用 `collect`，补“可达环不被回收”的测试；
6. 改 `evaluate` 为循环 + `apply_call` 返回 `variant<Value, TailCall>`；
7. 特判 `if`/`eval` 和单元素表达式，跑深度 10 万的尾递归测试；
8. 在 ASan 下跑全部用例，再跑 Release 与 demo。
