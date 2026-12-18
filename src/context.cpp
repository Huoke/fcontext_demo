/*
 * 上下文切换的汇编实现（原样取自 brpc bthread/context.cpp 的 linux_x86_64 段）
 *
 * 与原文的唯一差别：在两个函数的入口各加了一条 endbr64。
 * endbr64 是 Intel CET / IBT 要求的“合法间接跳转目标”标记，在不支持 CET 的
 * CPU 上它就是一条多字节 NOP，加了没坏处；Ubuntu 等发行版的 GCC 可能默认
 * 打开 -fcf-protection，补上这一条可避免间接调用被硬件拦下。
 *
 * 存档区布局（以返回的句柄为基准，共 9 个 8 字节槽，合计 0x48 字节）：
 *   0x00  浮点控制字（SSE 的 mxcsr 占 4 字节 + x87 的 cw 占 2 字节）
 *   0x08  r12      0x10  r13      0x18  r14
 *   0x20  r15      0x28  rbx      0x30  rbp
 *   0x38  入口函数 fn（被 popq 取走后 jmp 过去）
 *   0x40  finish（fn 的“返回地址”，fn 一 ret 就落到这里）
 */

#if !defined(__linux__) || !defined(__x86_64__)
#error "本文件只包含 linux + x86_64 的汇编实现"
#endif

__asm (
".text\n"
".globl bthread_jump_fcontext\n"
".type bthread_jump_fcontext,@function\n"
".align 16\n"
"bthread_jump_fcontext:\n"
"    endbr64\n"                              /* 本 demo 补的 CET 标记（NOP 性质） */
/* ---------- 第一步：把自己现在的现场压进自己的栈 ---------- */
"    pushq  %rbp  \n"                       /* 6 个被调用者保存寄存器，顺序固定 */
"    pushq  %rbx  \n"
"    pushq  %r15  \n"
"    pushq  %r14  \n"
"    pushq  %r13  \n"
"    pushq  %r12  \n"
"    leaq  -0x8(%rsp), %rsp\n"              /* 再让出 8 字节，给浮点控制字留位 */
"    cmp  $0, %rcx\n"                       /* 第 4 个参数 preserve_fpu 为 0？ */
"    je  1f\n"                              /* 为 0 就跳过浮点状态 */
"    stmxcsr  (%rsp)\n"                     /* 存 SSE 控制字 */
"    fnstcw   0x4(%rsp)\n"                  /* 存 x87 控制字 */
"1:\n"
"    movq  %rsp, (%rdi)\n"                  /* 关键一步：把 rsp 写进 *ofc，= “我停在哪” */
/* ---------- 第二步：换成对方的栈，把对方的现场弹回来 ---------- */
"    movq  %rsi, %rsp\n"                    /* 一条指令换掉整套栈，这就是“切换”本身 */
"    cmp  $0, %rcx\n"
"    je  2f\n"
"    ldmxcsr  (%rsp)\n"
"    fldcw  0x4(%rsp)\n"
"2:\n"
"    leaq  0x8(%rsp), %rsp\n"               /* 跨过浮点槽，回到寄存器区 */
"    popq  %r12  \n"
"    popq  %r13  \n"
"    popq  %r14  \n"
"    popq  %r15  \n"
"    popq  %rbx  \n"
"    popq  %rbp  \n"
"    popq  %r8\n"                           /* 取出对方要接着执行的位置 */
"    movq  %rdx, %rax\n"                    /* vp 变成对方的返回值 */
"    movq  %rdx, %rdi\n"                    /* vp 同时变成对方的第一个实参 */
"    jmp  *%r8\n"                           /* 跳过去，从此在对方的现场里继续跑 */
".size bthread_jump_fcontext,.-bthread_jump_fcontext\n"
".section .note.GNU-stack,\"\",%progbits\n"
".previous\n"
);

__asm (
".text\n"
".globl bthread_make_fcontext\n"
".type bthread_make_fcontext,@function\n"
".align 16\n"
"bthread_make_fcontext:\n"
"    endbr64\n"                              /* 本 demo 补的 CET 标记（NOP 性质） */
"    movq  %rdi, %rax\n"                    /* rax = 调用方给的栈顶（高地址） */
"    andq  $-16, %rax\n"                    /* 向下对齐到 16 字节，System V ABI 的硬要求 */
"    leaq  -0x48(%rax), %rax\n"             /* 往下留 0x48 字节当存档区，返回值就是它 */
"    movq  %rdx, 0x38(%rax)\n"              /* 入口函数 fn 放进 0x38 槽 */
"    stmxcsr  (%rax)\n"                     /* 0x00 槽存 SSE 控制字 */
"    fnstcw   0x4(%rax)\n"                  /* 0x04 槽存 x87 控制字 */
"    leaq  finish(%rip), %rcx\n"            /* rcx = finish 标号的地址 */
"    movq  %rcx, 0x40(%rax)\n"              /* 放进 0x40 槽，作为 fn 的返回地址 */
"    ret \n"                                /* 返回 rax（新上下文句柄） */
"finish:\n"
"    xorq  %rdi, %rdi\n"                    /* 协程函数不该 return；真 return 就走这里 */
"    call  _exit@PLT\n"                     /* _exit(0)：直接结束整个进程 */
"    hlt\n"
".size bthread_make_fcontext,.-bthread_make_fcontext\n"
".section .note.GNU-stack,\"\",%progbits\n"
".previous\n"
);
