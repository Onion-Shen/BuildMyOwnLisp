# ---------------------------------------------------------------- 核心库

add_library(lispy_core STATIC
  src/value.cpp
  src/env.cpp
  src/gc.cpp
  src/parser.cpp
  src/printer.cpp
  src/eval.cpp
  src/builtins.cpp
)

target_include_directories(lispy_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(lispy_core PUBLIC cxx_std_20)

if(NOT MSVC)
  target_compile_options(lispy_core PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
endif()

# ---------------------------------------------------------------- REPL

# readline（macOS 上由 libedit 提供兼容层）是可选的：
# 找不到时自动退化为 std::getline，单元测试完全不依赖它。
option(LISPY_USE_READLINE "Use readline/libedit for the interactive REPL" ON)

add_executable(lispy app/main.cpp)
target_link_libraries(lispy PRIVATE lispy_core)

if(NOT MSVC)
  target_compile_options(lispy PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
endif()

if(LISPY_USE_READLINE)
  find_path(READLINE_INCLUDE_DIR NAMES readline/readline.h)
  find_library(READLINE_LIBRARY NAMES readline edit)
  if(READLINE_INCLUDE_DIR AND READLINE_LIBRARY)
    target_include_directories(lispy PRIVATE ${READLINE_INCLUDE_DIR})
    target_link_libraries(lispy PRIVATE ${READLINE_LIBRARY})
    target_compile_definitions(lispy PRIVATE LISPY_HAVE_READLINE=1)
    message(STATUS "Lispy REPL: using ${READLINE_LIBRARY}")
  else()
    message(STATUS "Lispy REPL: readline not found, falling back to std::getline")
  endif()
endif()

# ---------------------------------------------------------------- 测试

option(LISPY_BUILD_TESTS "Build the unit test suite (Catch2)" ON)

if(LISPY_BUILD_TESTS)
  enable_testing()

  add_executable(lispy_tests
    third_party/catch2/catch_amalgamated.cpp
    tests/test_parser.cpp
    tests/test_printer.cpp
    tests/test_env.cpp
    tests/test_eval.cpp
    tests/test_builtins.cpp
    tests/test_load.cpp
    tests/test_gc.cpp
    tests/test_tco.cpp
  )

  target_link_libraries(lispy_tests PRIVATE lispy_core)
  target_include_directories(lispy_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/catch2
  )

  # 让测试能找到 examples/ 下的 .lisp 文件。
  target_compile_definitions(lispy_tests PRIVATE
    LISPY_EXAMPLES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/examples"
  )

  # 第三方代码不参与本项目的警告策略。
  if(NOT MSVC)
    set_source_files_properties(third_party/catch2/catch_amalgamated.cpp
      PROPERTIES COMPILE_OPTIONS "-w")
    target_compile_options(lispy_tests PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
  endif()

  add_test(NAME unit_tests COMMAND lispy_tests)

  # 端到端冒烟测试：用可执行文件加载并执行演示脚本。
  add_test(NAME demo_script COMMAND lispy ${CMAKE_CURRENT_SOURCE_DIR}/examples/demo.lisp)
  set_tests_properties(demo_script PROPERTIES
    PASS_REGULAR_EXPRESSION "demo ok")
endif()

# ---------------------------------------------------------------- 发布/安装
#
# 对应“发布环境”：
#   cmake --install build/release   安装到 CMAKE_INSTALL_PREFIX
#   cpack                           在 build 目录生成 .tar.gz/.zip 分发包

include(GNUInstallDirs)

install(TARGETS lispy RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/examples/
        DESTINATION ${CMAKE_INSTALL_DATADIR}/lispy/examples)
install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/../docs/
        DESTINATION ${CMAKE_INSTALL_DATADIR}/lispy/docs)
