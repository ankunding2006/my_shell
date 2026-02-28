# ================================================================== #
# my_shell Makefile
# ================================================================== #

CC      := gcc
CFLAGS  := -Wall -Wextra -std=c11 -g -D_POSIX_C_SOURCE=200809L
LDFLAGS :=

# 目录
SRCDIR  := src
OBJDIR  := build
BINDIR  := .

TARGET  := $(BINDIR)/my_shell

# 源文件与目标文件
SRCS := $(wildcard $(SRCDIR)/*.c)
OBJS := $(patsubst $(SRCDIR)/%.c, $(OBJDIR)/%.o, $(SRCS))

# ---- 默认目标 ---- #
.PHONY: all
all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)
	@echo "✅ 编译成功：$@"

# ---- 编译目标文件 ---- #
$(OBJDIR)/%.o: $(SRCDIR)/%.c | $(OBJDIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJDIR):
	mkdir -p $(OBJDIR)

# ---- 清理 ---- #
.PHONY: clean
clean:
	rm -rf $(OBJDIR) $(TARGET)
	@echo "🧹 清理完成"

# ---- 运行 ---- #
.PHONY: run
run: $(TARGET)
	$(TARGET)

# ---- 测试 ---- #
.PHONY: test
test: $(TARGET)
	@bash tests/run_tests.sh

# ---- 帮助 ---- #
.PHONY: help
help:
	@echo "用法："
	@echo "  make          编译 my_shell"
	@echo "  make run      编译并运行 my_shell"
	@echo "  make test     运行测试用例"
	@echo "  make clean    清理编译产物"
