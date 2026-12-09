#include <catch_amalgamated.hpp>

#include "test_util.hpp"

using namespace lispy;
using lispy::test::Machine;

namespace {

/// 注册表快照。用增量断言，避免受同一进程里其它用例创建的全局环境影响。
struct Counts {
  std::size_t envs;
  std::size_t fns;
};

Counts snapshot() {
  return {gc::collector().live_envs(), gc::collector().live_functions()};
}

} // namespace

// ---------------------------------------------------------------- 回收不可达环
//
// (= {f} (\ {} {f})) 在调用环境里定义 f，而 f 又捕获了这个调用环境：
//
//     call_env.vars_["f"] -> Function f -> f.env -> call_env
//
// 一旦宿主丢弃返回值，shared_ptr 依然无法回收它们（引用计数不为 0），
// 这正是标记-清除回收器要处理的场景。

TEST_CASE("collect reclaims an unreachable closure cycle", "[gc]") {
  Machine m;
  // 注册表是进程级的：先把之前用例留下的垃圾清掉，计数才有可比性。
  m.collect();

  m.eval("(def {make} (\\ {dummy} {list (= {f} (\\ {} {f})) f}))");

  const Counts before = snapshot();

  // 求值 (make 0)：返回的 Q-表达式持有 f；f 与它的调用环境成环。
  {
    const Value leaked = m.eval("(make 0)");
    REQUIRE(leaked.is_q_expr());
    REQUIRE(leaked.items().size() == 2);
    REQUIRE(leaked.items()[1].is_function());
  }

  // 宿主放手之后，环还在，引用计数不会自动回收。
  const Counts leaked = snapshot();
  CHECK(leaked.fns == before.fns + 1);
  CHECK(leaked.envs == before.envs + 1);

  const std::size_t reclaimed = m.collect();
  CHECK(reclaimed >= 2);

  const Counts after = snapshot();
  CHECK(after.fns == before.fns);
  CHECK(after.envs == before.envs);
}

TEST_CASE("collect keeps cycles reachable from the root environment", "[gc]") {
  Machine m;
  m.collect();

  // 全局递归函数本身就是 root <-> Function 的环；root 是可达的，不能收集。
  m.eval("(def {loop} (\\ {n} {if (== n 0) {0} {(loop (- n 1))}}))");

  CHECK(m.collect() == 0);
  CHECK(m.eval("(loop 5)").as_number() == 0);
  CHECK(m.eval("(loop 100)").as_number() == 0);
}

TEST_CASE("collect sees ordinary values through the environment chain", "[gc]") {
  Machine m;
  m.collect();

  m.eval("(def {add} (\\ {x y} {+ x y}))");
  // 部分应用：add10 是一个新函数，捕获保存 x = 10 的调用环境。
  m.eval("(def {add10} (add 10))");

  // 两者都在全局环境里可达，收集后必须仍然可用。
  CHECK(m.collect() == 0);
  CHECK(m.eval("(add10 5)").as_number() == 15);
}

TEST_CASE("collect is a no-op when there is no garbage", "[gc]") {
  Machine m;
  m.collect();

  m.eval("(def {x} 42)");
  CHECK(m.collect() == 0);
  CHECK(m.eval("(+ x 1)").as_number() == 43);

  // 普通（无环）闭包本来就由引用计数回收，不需要 GC 介入。
  {
    const Value v = m.eval("((\\ {n} {(\\ {x} {+ x n})}) 7)");
    REQUIRE(v.is_function());
  }
  CHECK(m.collect() == 0);

  // 闭包真的能用（确认没有被误收）。
  m.eval("(def {add7} ((\\ {n} {(\\ {x} {+ x n})}) 7))");
  CHECK(m.eval("(add7 3)").as_number() == 10);
}

TEST_CASE("collect can run repeatedly and keeps the registry consistent", "[gc]") {
  Machine m;
  m.collect();

  m.eval("(def {make} (\\ {dummy} {list (= {f} (\\ {} {f})) f}))");

  for (int i = 0; i < 3; ++i) {
    {
      const Value leaked = m.eval("(make 0)");
      REQUIRE(leaked.is_q_expr());
    }
    CHECK(m.collect() >= 2);
  }

  // 收集之后解释器仍然工作。
  CHECK(m.eval("(+ 1 2)").as_number() == 3);
}
