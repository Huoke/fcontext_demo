![fcontext_demo 封面：x86-64 单线程内两块协程栈通过 jmp 完成上下文切换](doc/images/fcontext_cover.png)

# fcontext_demo —— 在同一个线程里创建 / 切换协程栈（x86-64 + Linux）

这是一份可以单步调试的最小 demo，用的就是 brpc `bthread/context.cpp` 里那段
`linux_x86_64` 汇编。它演示两件事：

1. **造栈**：用 `mmap` 申请一块内存，交给 `bthread_make_fcontext` 造出一个全新上下文；
2. **换栈**：用 `bthread_jump_fcontext` 在"主上下文"与若干"协程上下文"之间来回跳，
   整个过程 **只在一个操作系统线程内完成**，没有创建任何线程、也没有任何系统调用。

---

## 一、目录结构

```
fcontext_demo/
├── CMakeLists.txt  CMake 构建配置
├── Makefile        构建脚本
├── src/
│   ├── context.h   接口说明书：平台判断 + 两个函数声明
│   ├── context.cpp 汇编本体：bthread_make_fcontext / bthread_jump_fcontext
│   └── demo.cpp    演示程序：建两个协程栈，来回切换并打印栈探针
├── doc/            原理与调试笔记（含配图 doc/images/）
├── LICENSE         BSD 3-Clause 许可证
└── README.md       本文件
```

汇编源码的出处：brpc 的 `bthread/context.cpp`，其源头是 libcontext
（boost::context 的一个便携版本），遵循 Boost Software License 1.0。
本项目只保留 `linux_x86_64` 那两段，函数名保持原样，方便和上游代码对照。

---

## 二、构建与运行

### CMake（推荐）

需要 CMake 3.16 或更新版本，以及支持该项目的 Linux x86-64 GCC/Clang 工具链：

```bash
cmake -S . -B build
cmake --build build
./build/fcontext_demo
```

清理 CMake 构建产物：

```bash
cmake --build build --target clean
```

### Make

```bash
make            # 构建
make run        # 构建并运行
make disasm     # 反汇编，看这次编译真正生成了什么指令
make clean      # 清理
```

也可以手动编译：

```bash
g++ -std=c++17 -O1 -g -Wall -Wextra -fno-omit-frame-pointer src/context.cpp src/demo.cpp -o fcontext_demo
./fcontext_demo
```

只用得到 g++ 和 libc，没有第三方依赖。

---

## 三、真实运行输出

```sh
q@q:~/fcontext_demo$ ./fcontext_demo 
[main       ] 启动  主栈上探针=0x7fffa5e861cd
[main       ] 创建协程 A  栈区间=[0x789392547000,0x789392558000)  句柄(fctx)=0x789392557fb8
[main       ] 创建协程 B  栈区间=[0x789392532000,0x789392543000)  句柄(fctx)=0x789392542fb8
[coro 1 A    ] 首次进入  arg=0x7fffa5e861d0  栈区间=[0x789392547000,0x789392558000)  栈上探针=0x789392557fd6  落在本协程栈内 OK
[coro 1 A    ] 第 1 次干活 from_main=0    存档=0x789392557fb8 栈上探针=0x789392557fd7
[main       ] 第 1 次切回 <- A 交回 1001 主栈上探针=0x7fffa5e861ce
[coro 2 B    ] 首次进入  arg=0x7fffa5e86200  栈区间=[0x789392532000,0x789392543000)  栈上探针=0x789392542fd6  落在本协程栈内 OK
[coro 2 B    ] 第 1 次干活 from_main=0    存档=0x789392542fb8 栈上探针=0x789392542fd7
[main       ] 第 2 次切回 <- B 交回 2001 主栈上探针=0x7fffa5e861ce
[coro 1 A    ] 第 2 次干活 from_main=3    存档=0x789392557f90 栈上探针=0x789392557fd7
[main       ] 第 3 次切回 <- A 交回 1002 主栈上探针=0x7fffa5e861ce
[coro 2 B    ] 第 2 次干活 from_main=4    存档=0x789392542f90 栈上探针=0x789392542fd7
[main       ] 第 4 次切回 <- B 交回 2002 主栈上探针=0x7fffa5e861ce
[coro 1 A    ] 第 3 次干活 from_main=5    存档=0x789392557f90 栈上探针=0x789392557fd7
[main       ] 第 5 次切回 <- A 交回 1003 主栈上探针=0x7fffa5e861ce
[coro 2 B    ] 第 3 次干活 from_main=6    存档=0x789392542f90 栈上探针=0x789392542fd7
[main       ] 第 6 次切回 <- B 交回 2003 主栈上探针=0x7fffa5e861ce
[main       ] 校验：主上下文探针不在任何协程栈内 -> 是 OK
[main       ] 演示结束，main 正常 return；两个协程仍挂在自己的栈上，随进程退出被回收
```

这 19 行输出要读出四个结论：

- **三块栈**：主上下文探针在 `0x7ffc…`（主线程栈），A 在 `0x7fb11d42…`，B 在 `0x7fb11d41…`
  （都是 `mmap` 区）。三者互不相交，每次执行都落在自己的栈上。
- **局部状态跨切换存活**：A 的 `steps` 依次是 1、2、3，B 也是 1、2、3。这些变量只存在于
  各自协程的栈里，切回来还在。
- **双向传值**：main → 协程传的是 `round`（协程打印成 `from_main=3/4/5/6`），
  协程 → main 传的是 `id*1000+steps`（main 打印成 `1001…2003`）。
- **存档地址**：协程第一次显示的是 `make_fcontext` 造出来的初始存档地址（`…fb8`），
  之后稳定在 `…f90`——那是"协程每次跳出去时的 rsp"，位置固定，说明现场被原地复用。

---

## 四、代码要搭配汇编读

汇编里每一步在干什么，`context.cpp` 里逐行有中文注释。核心只有三件事：

**1）存档区布局（9 个 8 字节槽，共 0x48 字节）**

| 偏移 | 内容 |
|---|---|
| 0x00 | 浮点控制字（SSE 的 mxcsr 4 字节 + x87 的 cw 2 字节） |
| 0x08 / 0x10 / 0x18 | r12 / r13 / r14 |
| 0x20 / 0x28 / 0x30 | r15 / rbx / rbp |
| 0x38 | 入口函数 fn（被 `popq %r8` 取走后 `jmp` 过去） |
| 0x40 | `finish` 标号（fn 的"返回地址"，fn 一 `ret` 就落到这里） |

只有这 6 个寄存器需要保存，因为按 SysV ABI 它们是"被调用者保存"寄存器；
其余寄存器调用方自己负责，不用管。

**2）栈顶对齐**：`andq $-16, %rax` 把栈顶向下对齐到 16 字节（ABI 硬要求），
再 `leaq -0x48(%rax)` 往下留出存档区。所以 `make_fcontext` 返回的句柄
= 对齐后的栈顶 − 0x48。传进去的 `size` 参数汇编并不读，只是给调用方自己记录用。

**3）两个上下文之间的通信**：`movq %rdx,%rax` 和 `movq %rdx,%rdi` 把第三个参数 `vp`
一分为二——既当对方的返回值，又当对方的第一个实参。这就是 demo 里
"`from_main` 与 `交回值`"能互相传递的全部机制。

---

## 五、三个必须记住的机制

### 1. 新协程第一次收到的实参 = 第一次跳转时传的 vp

`bthread_make_fcontext(sp, size, fn)` 只是把 `fn` 存进 0x38 槽；`fn` 的**第一个参数**
并不来自这里，而是来自第一次 `bthread_jump_fcontext(..., vp)` 的那个 `vp`
（汇编恢复阶段用 `movq %rdx,%rdi` 塞进 rdi）。

本 demo 就踩过这个坑：main 第一次跳转传的是 `round`（整数 1），协程却把它当 `Coro*`
解引用，立刻段错误。正确做法是见 `demo.cpp` 的 `started` 标志——首次传 `&c`，之后才传编号。

### 2. 协程函数不能 return

`fn` 一 `ret`，就落到汇编里的 `finish` → `_exit(0)`，**整个进程直接结束**。
本 demo 里 `coro_entry` 用 `for(;;)` 永不返回，靠 main 停止恢复它来"结束"。

实测：写一个只打印两行就 return 的协程函数，进程以退出码 0 静默结束，
`main` 里跟在跳转后面的那行永远不会被执行。

### 3. 用 jmp 而不是 call

切换的最后一步是 `popq %r8; jmp *%r8`，不是 `call`。因为"对方从哪继续"这件事
**不需要额外保存**——那个地址本来就压在对方自己的栈上（对普通调用而言就是
当年 `call` 的下一条指令）。走的时候不压返回地址，回来时靠别人的栈把自己弹回来。

---

## 六、怎么调试

切换类代码的难点是"断点一停就换了栈"。三条建议：

**1）先看打印**：demo 每行都带"栈上探针"地址，比 gdb 更快能看出"现在站在哪块栈上"。
`stdout` 已用 `setvbuf(..., _IONBF, 0)` 关掉缓冲，即使中途 SIGSEGV 也不会丢日志。

**2）用 gdb 在汇编处下断点**（本 demo 未内置，需你本机有 gdb）：

```bash
gdb ./fcontext_demo
(gdb) break bthread_jump_fcontext      # 切换入口
(gdb) break bthread_make_fcontext      # 造上下文
(gdb) set disassemble-next-line on     # 单步时自动显示下一条指令
(gdb) run
(gdb) info registers rsp rdi rsi rdx rcx r8   # 看切换时的寄存器
(gdb) x/9gx $rsp                       # 看存档区 9 个槽
(gdb) stepi                            # 逐条指令走，观察 rsp 什么时候换掉
```

**注意**：`context.cpp` 里没有 `.cfi` 调试信息，**`bt`（backtrace）会断在切换处**，
这是正常现象，不代表出错。要跨上下文看回溯，得自己按存档区布局手工解析，或改用
"打印 + 断点"的方式定位。

**3）反汇编对照**：

```bash
make disasm    # 看 context.o 里的两段汇编，以及 coro_entry 的序言
```

---

## 七、常见坑

- **栈必须传最高地址**：x86-64 的栈向低地址增长，`bthread_make_fcontext` 拿到的
  `sp` 要指向这块内存的**末尾**（高地址），它会自己向下对齐、向下分配存档区。
- **栈要留够余量**：存档区占 0x48 字节，`printf`、递归等还要更多。
  demo 用 64 KiB + `mmap` 保护页（最低一页 `PROT_NONE`），栈一旦越界立刻 SIGSEGV。
- **私有上下文不能跨线程 / 跨进程**：这套实现假定"同一线程内切换"。
  换个 OS 线程去恢复另一个线程的上下文，TLS（`%fs` 基址）、信号栈都会错。
- **协程函数里别用会阻塞的库调用**：换了栈之后，那些库若依赖线程栈的某些假设
  （如 `pthread` 的清理栈、栈边界探测）可能出问题。
- **CET / IBT**：本机 GCC 11 默认带 `-fcf-protection`，会给函数生成 `endbr64`
  （见 `make disasm` 输出）。所以本项目在汇编里也补了 `endbr64`，
  否则"间接调用 `bthread_jump_fcontext`"或"`jmp` 进协程"在启用 IBT 的机器上可能被拦。
  上游 brpc 那段汇编没有这一行，是因为它按不启用 CET 的假设写。
  若你的环境另有要求，可加 `-fcf-protection=none` 重新编译。
- **不要拿它做信号栈或 C++ 异常跨越**：异常展开和 `__cxa_*` 依赖完整的栈帧链，
  跨上下文抛异常是未定义行为。

---

## 八、性能参考

本机（x86-64 Linux，`-O2`）实测：`preserve_fpu=true` 时往返切换 20 万次共 1.39 ms，
**单程约 3.5 ns**；`preserve_fpu=false` 时还会更快一些。这就是"零系统调用、
每次只动 6 个寄存器 + 一条换栈指令"的代价量级，也是 bthread 能在一个线程里
塞进海量任务的原因。

> 该数字为单机单次测量，仅作量级参考；不同 CPU 与优化级别会有差异。

---

## 九、开源协议

本项目以 **BSD 3-Clause License** 开源，详见 [LICENSE](LICENSE)。

`src/context.cpp` 里的两段汇编源自 brpc 的 `bthread/context.cpp`（其源头为
libcontext / boost::context），遵循 Boost Software License 1.0，相关声明见
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。
