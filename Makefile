# 协程栈切换 demo（x86-64 + Linux）
#
#   make            构建
#   make run        构建并运行
#   make disasm     反汇编，看这次编译真正生成了什么指令
#   make clean      清理
#
# 若你的环境默认打开了 CET 且 CPU 支持 IBT，个别指令可能被拦；
# 此时可以追加 -fcf-protection=none 重新编译（见 README “常见坑”）。

CXX      ?= g++
CXXFLAGS ?= -std=c++17 -O1 -g -Wall -Wextra -fno-omit-frame-pointer
LDFLAGS  ?=

TARGET := fcontext_demo
OBJS   := src/context.o src/demo.o

all: $(TARGET)


src/%.o: src/%.cpp src/context.h
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(TARGET): $(OBJS)
	$(CXX) $(CXXFLAGS) $(OBJS) $(LDFLAGS) -o $@

run: $(TARGET)
	./$(TARGET)

# context.o 里就是两段手写汇编；demo.o 里可以看到 coro_entry 的序言
disasm: $(OBJS)
	@echo "==================== context.o（切换汇编本体） ===================="
	objdump -d --no-show-raw-insn src/context.o
	@echo
	@echo "==================== demo.o（看 coro_entry 的序言） ===================="
	objdump -d --no-show-raw-insn src/demo.o | awk '/coro_entry.*>:/,/^$$/'

clean:
	rm -f $(OBJS) $(TARGET)

.PHONY: all run disasm clean
