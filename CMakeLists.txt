cmake_minimum_required(VERSION 3.24)

# 顶层工程同时容纳：
#   lisp/  —— 原版 C 实现（保留作参考，用 makefile 构建，不参与 CMake）
#   cpp/   —— C++20 重构版（CMake + CTest）
project(BuildMyOwnLisp VERSION 0.2.0 LANGUAGES CXX)

# 顶层开启 CTest，子目录里 add_test 的用例才能被 ctest 发现。
enable_testing()

add_subdirectory(cpp)

# ---------------------------------------------------------------- 打包
# 配置后即可用 `cmake --build --preset release --target package`
# 或直接在构建目录执行 `cpack` 生成 lispy-<version>-<platform>.tar.gz / .zip。
set(CPACK_PACKAGE_NAME "lispy")
set(CPACK_PACKAGE_VENDOR "BuildMyOwnLisp")
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_GENERATOR "TGZ;ZIP")
set(CPACK_PACKAGE_FILE_NAME "lispy-${PROJECT_VERSION}-${CMAKE_SYSTEM_NAME}")
include(CPack)
