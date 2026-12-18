/*
 * 精简版上下文切换接口（x86-64 + Linux）
 *
 * 汇编本体来自 brpc 的 bthread/context.cpp，其源头是 libcontext
 * （boost::context 的一个便携版本），遵循 Boost Software License 1.0。
 * 这里只保留 linux_x86_64 那两段，做成一个可以单文件编译、单步调试的最小 demo。
 */
#ifndef FCONTEXT_DEMO_CONTEXT_H
#define FCONTEXT_DEMO_CONTEXT_H

#include <stddef.h>
#include <stdint.h>

#if !defined(__linux__) || !defined(__x86_64__) || !defined(__GNUC__)
#error "本 demo 只提供 linux + x86_64 + gcc/clang 的汇编实现"
#endif

/* 上下文句柄：本质是一个指向“栈上存档区”的指针，对使用者完全不透明 */
typedef void* bthread_fcontext_t;

#ifdef __cplusplus
extern "C" {
#endif

/*
 * 从当前上下文切换到 nfc，切换前把自己（rsp + 6 个被调用者保存寄存器）
 * 存到 *ofc；切换后用 vp 作为“对方的返回值和第一个实参”。
 * 返回的是：本次切换之后，别人再次切回本上下文时传进来的那个 vp。
 * preserve_fpu 为 true 时额外保存 / 恢复 SSE 与 x87 控制字。
 */
intptr_t bthread_jump_fcontext(bthread_fcontext_t* ofc, bthread_fcontext_t nfc,
                               intptr_t vp, bool preserve_fpu = false);

/*
 * 在 sp 指向的栈内存上造一个全新上下文，入口函数是 fn。
 * sp 要传“栈的最高地址”（x86-64 的栈向低地址增长），汇编内部会
 * 把它向下对齐到 16 字节，再往下留 0x48 字节当存档区。
 * 注意：参数 size 只是给调用方自己记录用的，汇编并不读它。
 * fn 若正常 return，会落到汇编里的 finish 标号 —— 直接 _exit 结束进程。
 */
bthread_fcontext_t bthread_make_fcontext(void* sp, size_t size,
                                         void (*fn)(intptr_t));

#ifdef __cplusplus
}
#endif

#endif  /* FCONTEXT_DEMO_CONTEXT_H */
