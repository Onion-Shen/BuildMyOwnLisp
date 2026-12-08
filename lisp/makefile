# 原版 C 实现的构建入口（这一层不经过 CMake）。
#
#   make         构建 ./a.out
#   make test    单元测试 + REPL/文件模式集成测试
#   make asan    AddressSanitizer + UBSan 下跑单元测试
#   make clean   删除所有产物（可重复执行）
#
# 依赖：C99 编译器 + readline。macOS 自带 libedit；
# Linux 安装 libreadline-dev（或 libedit-dev）即可，见下方探测逻辑。

CC       ?= cc
BUILD    := build
TARGET   := a.out

# -Wno-unused-parameter：内建函数统一签名 (lenv*, lval*)，部分实现用不到 env。
# -fwrapv：整数加减乘按补码回绕（解释器语义），避免把溢出当 UB 优化掉；
#          取负/除法里真正会致命的 LONG_MIN 情形在 main.c 中单独拦截。
# 这些是工程必需的选项，放在 PROJECT_CFLAGS 里，避免被 CFLAGS=... 覆盖掉。
PROJECT_CFLAGS := -std=c99 -Wall -Wextra -Wno-unused-parameter -g -fwrapv
CFLAGS ?=

# ------------------------------------------------------------------
# readline 探测
# 优先 GNU readline（Linux: libreadline-dev），否则 libedit 兼容层
# （macOS 自带 / Linux: libedit-dev）。用真实的编译+链接来探测，
# 避免“头文件在但库不在”的情况。
# ------------------------------------------------------------------
READLINE_KIND := $(shell \
  printf '\#include <readline/readline.h>\n\#include <stdlib.h>\nint main(void){free(readline(""));return 0;}\n' \
  | $(CC) -std=c99 -x c - -lreadline -o /dev/null >/dev/null 2>&1 && echo gnu)

ifeq ($(READLINE_KIND),gnu)
  READLINE_CPPFLAGS := -DUSE_GNU_READLINE
  READLINE_LDLIBS   := -lreadline
else
  READLINE_KIND := $(shell \
    printf '\#include <editline/readline.h>\n\#include <stdlib.h>\nint main(void){free(readline(""));return 0;}\n' \
    | $(CC) -std=c99 -x c - -ledit -o /dev/null >/dev/null 2>&1 && echo edit)
  ifeq ($(READLINE_KIND),edit)
    READLINE_CPPFLAGS := -DUSE_EDITLINE
    READLINE_LDLIBS   := -ledit
  else
    $(warning 找不到 readline/libedit：请安装 libreadline-dev 或 libedit-dev)
    READLINE_CPPFLAGS :=
    READLINE_LDLIBS   := -ledit
  endif
endif

CPPFLAGS ?=
CPPFLAGS += $(READLINE_CPPFLAGS)

OBJ := $(BUILD)/main.o $(BUILD)/mpc.o

.PHONY: all test asan clean

all: $(TARGET)

$(TARGET): $(OBJ)
	$(CC) $(PROJECT_CFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $(OBJ) $(READLINE_LDLIBS)

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/main.o: main.c lib/mpc.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(PROJECT_CFLAGS) $(CFLAGS) -c main.c -o $@

$(BUILD)/mpc.o: lib/mpc.c lib/mpc.h | $(BUILD)
	@# vendored 的 mpc 是第三方代码，单独关掉它的警告
	$(CC) $(CPPFLAGS) $(PROJECT_CFLAGS) $(CFLAGS) -w -c lib/mpc.c -o $@

# 单元测试把 main.c 以测试模式编译进同一个翻译单元（见 tests/test_lispy.c），
# 所以这里只需要再链接 mpc。
$(BUILD)/tests: tests/test_lispy.c main.c lib/mpc.h $(BUILD)/mpc.o | $(BUILD)
	$(CC) $(CPPFLAGS) $(PROJECT_CFLAGS) $(CFLAGS) -o $@ tests/test_lispy.c $(BUILD)/mpc.o $(READLINE_LDLIBS)

test: $(TARGET) $(BUILD)/tests
	./$(BUILD)/tests
	sh tests/repl_test.sh ./$(TARGET)

# 消毒器产物单独命名，避免和普通构建互相污染。
# 注意：vendored 的 mpc 不开启 UBSan —— 它用 void* 回调强转函数指针，
# 会触发 -fsanitize=function 的误报；ASan 的堆检查仍然覆盖它的 malloc。
asan: | $(BUILD)
	$(CC) $(CPPFLAGS) $(PROJECT_CFLAGS) $(CFLAGS) -w -c lib/mpc.c -o $(BUILD)/mpc-asan.o
	$(CC) $(CPPFLAGS) $(PROJECT_CFLAGS) $(CFLAGS) -fsanitize=address,undefined -fno-omit-frame-pointer \
	  -o $(BUILD)/tests-asan tests/test_lispy.c $(BUILD)/mpc-asan.o $(READLINE_LDLIBS)
	./$(BUILD)/tests-asan

clean:
	rm -rf $(BUILD)
	rm -rf $(TARGET) $(TARGET).dSYM
