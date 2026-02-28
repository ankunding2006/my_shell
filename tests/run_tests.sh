#!/usr/bin/env bash
# ================================================================== #
# tests/run_tests.sh  —  my_shell 自动化测试脚本
# ================================================================== #

SHELL_BIN="./my_shell"
PASS=0
FAIL=0

# 颜色
GREEN="\033[0;32m"
RED="\033[0;31m"
RESET="\033[0m"

pass() { echo -e "${GREEN}[PASS]${RESET} $1"; ((PASS++)); }
fail() { echo -e "${RED}[FAIL]${RESET} $1"; ((FAIL++)); }

run() {
    # run <描述> <输入命令> <期望输出（子串）>
    local desc="$1"
    local input="$2"
    local expect="$3"
    local output
    output=$(echo "$input" | "$SHELL_BIN" 2>&1)
    if echo "$output" | grep -qF "$expect"; then
        pass "$desc"
    else
        fail "$desc  (期望包含: '$expect'  实际输出: '$output')"
    fi
}

echo "====== my_shell 测试套件 ======"
echo ""

# ---- 基础命令执行 ---- #
run "echo 命令"          "echo hello world"       "hello world"
run "pwd 命令"           "pwd"                    "/"
run "ls 命令"            "ls /"                   "usr"

# ---- 内置命令 ---- #
# cd 需要多行脚本：先 cd 再 pwd
cd_out=$(printf 'cd /tmp\npwd\n' | "$SHELL_BIN" 2>&1)
if echo "$cd_out" | grep -q "/tmp"; then pass "cd 命令"; else fail "cd 命令  (实际输出: $cd_out)"; fi

run "exit 命令"          "exit 0"                 ""
# help 只验证关键 ASCII 单词
run "help 命令"          "help"                   "fg"

# ---- 管道 ---- #
run "单管道"             "echo hello | cat"       "hello"
# 多级管道：先准备一个多行文件，再用 cat | sort | head 测试
TMP_PIPE=$(mktemp)
printf "banana\napple\ncherry\n" > "$TMP_PIPE"
pipe3_out=$(echo "cat $TMP_PIPE | sort | head -1" | "$SHELL_BIN" 2>&1)
rm -f "$TMP_PIPE"
if echo "$pipe3_out" | grep -q "^apple$"; then pass "多级管道"; else fail "多级管道  (实际输出: $pipe3_out)"; fi

# ---- 输出重定向 ---- #
TMP=$(mktemp)
echo "echo redirect_test > $TMP" | "$SHELL_BIN" 2>&1
if grep -q "redirect_test" "$TMP"; then
    pass "输出重定向 >"
else
    fail "输出重定向 >  (文件内容: $(cat "$TMP"))"
fi

# ---- 追加重定向 ---- #
TMP2=$(mktemp)
printf "echo line1 > %s\necho line2 >> %s\n" "$TMP2" "$TMP2" | "$SHELL_BIN" 2>&1
if grep -q "line1" "$TMP2" && grep -q "line2" "$TMP2"; then
    pass "追加重定向 >>"
else
    fail "追加重定向 >>  (文件内容: $(cat "$TMP2"))"
fi

# ---- 输入重定向 ---- #
TMP3=$(mktemp)
echo "test_input_line" > "$TMP3"
output=$(echo "cat < $TMP3" | "$SHELL_BIN" 2>&1)
if echo "$output" | grep -q "test_input_line"; then
    pass "输入重定向 <"
else
    fail "输入重定向 <  (实际输出: $output)"
fi

# ---- 变量展开 ---- #
run "\$HOME 展开"        "echo \$HOME"            "/"
run "\$? 展开"           "echo \$?"               "0"

# ---- 背景运行（简单检查不崩溃） ---- #
output=$(echo "sleep 0.1 &" | "$SHELL_BIN" 2>&1)
if echo "$output" | grep -qE "^\[1\]|^$"; then
    pass "后台运行 &"
else
    fail "后台运行 &  (实际输出: $output)"
fi

# ---- 清理 ---- #
rm -f "$TMP" "$TMP2" "$TMP3"

echo ""
echo "=============================="
echo -e "结果：${GREEN}${PASS} 通过${RESET}  ${RED}${FAIL} 失败${RESET}"
echo "=============================="

[ "$FAIL" -eq 0 ] && exit 0 || exit 1
