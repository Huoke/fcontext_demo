/*
 * 协程栈 demo：在同一个线程里创建两个协程栈，让主上下文与它们在同一个
 * 线程内来回切换，并把每次切换时“当前栈上的探针地址”打出来，
 * 用肉眼就能确认：每一段执行都跑在自己的那块栈内存上。
 *
 * 构建： make
 * 运行： make run    （或 ./fcontext_demo）
 */

#include "context.h"

#include <sys/mman.h>
#include <unistd.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace {

constexpr size_t kStackSize = 64 * 1024; // 每个协程 64 KiB 栈, 不含保护页
constexpr int    kCoroNum   = 2;         // 协程个数
constexpr int    kRounds    = 6;         // 主上下文一共切出去的次数

// 主线程上下文句柄: 第一次调用 bthread_jump_fcontext 时, 汇编把主协程的 rsp 保存到这里
bthread_fcontext_t g_main_fctx = nullptr;

struct Coro {
    int                id        = 0;
    const char*        name      = "?";
    bthread_fcontext_t fctx      = nullptr; // 本协程最近一次保存下来的上下文
    void*              stack_low = nullptr; // mmap 返回的低地址 (含 1 页保护页)
    void*              stack_top = nullptr; // 交给 bthread_make_fcontext 的高地址
    int                steps     = 0;       // 只活在本协程栈上的状态
    bool               started   = false;   // 首次跳入要传 &Coro, 之后才传编号 
};

// 取一个当前栈上局部变量的地址 —— 用它“指认”现在站在哪块栈上
uintptr_t stack_probe()
{
    volatile char marker = 0;
    return reinterpret_cast<uintptr_t>(const_cast<char*>(&marker));
}

bool in_stack(const Coro& c, uintptr_t sp)
{
    const uintptr_t lo = reinterpret_cast<uintptr_t>(c.stack_low);
    const uintptr_t hi = reinterpret_cast<uintptr_t>(c.stack_top);
    return sp >= lo && sp < hi;
}

/**
 * mmap 一段带保护页的栈: 最低一页设成 PROT_NONE, 栈一旦向下越界就立刻 SIGSEGV,
 * 而不是悄悄踩坏别的数据. 通过 low_out 回传低地址, 返回值是栈顶(高地址) */
void* alloc_stack(size_t size, void** low_out)
{
    const size_t page  = static_cast<size_t>(sysconf(_SC_PAGESIZE));
    const size_t total = size + page; // 多申请一页当保护页
    void* p = mmap(nullptr, total, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) {
        perror("mmap");
        std::exit(1);
    }
    if (mprotect(p, page, PROT_NONE) != 0) { // 最低一页不可读写
        perror("mprotect");
        std::exit(1);
    }
    *low_out = p;
    return static_cast<char*>(p) + total;
}

/** 
 * 协程入口 main 第一次跳进来时, arg 就是 main 传的 vp (这里是 &Coro).
 * 注意: 它永远不 return —— return 会落到汇编里的 finish 标号, 直接 _exit 结束进程
 */
void coro_entry(intptr_t arg)
{
    Coro* self = reinterpret_cast<Coro*>(arg);
    const uintptr_t sp0 = stack_probe();
    std::printf("[coro %d %-5s] 首次进入  arg=%p  栈区间=[%p,%p)  栈上探针=%p  %s\n",
                self->id, self->name, reinterpret_cast<void*>(arg),
                self->stack_low, self->stack_top,
                reinterpret_cast<void*>(sp0),
                in_stack(*self, sp0) ? "落在本协程栈内 OK" : "不在本栈!!");

    intptr_t from_main = 0;
    for (;;) {
        ++self->steps;
        const uintptr_t sp = stack_probe();
        std::printf("[coro %d %-5s] 第 %d 次干活 from_main=%-4ld 存档=%p 栈上探针=%p\n",
                    self->id, self->name, self->steps,
                    static_cast<long>(from_main), self->fctx,
                    reinterpret_cast<void*>(sp));
        // 把自己的现场存进 self->fctx, 切回 main, 顺手把进度交回给 main
        from_main = bthread_jump_fcontext(&self->fctx, g_main_fctx,
                                          self->id * 1000 + self->steps);
    }
}

} // namespace

int main()
{
    // 关掉 stdout 缓冲: 切换类程序一旦出错就是 SIGSEGV, 带缓冲会丢掉全部日志
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    std::printf("[main       ] 启动  主栈上探针=%p\n",
                reinterpret_cast<void*>(stack_probe()));

    Coro cors[kCoroNum];
    for (int i = 0; i < kCoroNum; ++i) {
        Coro& c = cors[i]; // 协程 cors[0] 和 cors[1] 分别叫 A 和 B
        c.id    = i + 1;
        c.name  = (i == 0) ? "A" : "B";
        void* low      = nullptr;
        c.stack_top    = alloc_stack(kStackSize, &low);
        c.stack_low    = low;
        // 造上下文: 传栈顶 (高地址), 汇编内部会再次对齐并留出存档区
        c.fctx = bthread_make_fcontext(c.stack_top, kStackSize, coro_entry);
        std::printf("[main       ] 创建协程 %s  栈区间=[%p,%p)  句柄(fctx)=%p\n",
                    c.name, c.stack_low, c.stack_top, c.fctx);
    }

    for (int round = 1; round <= kRounds; ++round) {
        Coro& c = cors[(round - 1) % kCoroNum];
        // 首次跳入必须把 &Coro 当 vp 传进去, 因为汇编恢复阶段用 movq %rdx,%rdi
        // 把 vp 变成入口函数的第一个实参; 之后每次传 round 给协程当输入
        intptr_t vp;
        if (!c.started) {
            c.started = true;
            vp = reinterpret_cast<intptr_t>(&c);
        } else {
            vp = round;
        }
        const intptr_t back = bthread_jump_fcontext(&g_main_fctx, c.fctx, vp);
        std::printf("[main       ] 第 %d 次切回 <- %s 交回 %-4ld 主栈上探针=%p\n",
                    round, c.name, static_cast<long>(back),
                    reinterpret_cast<void*>(stack_probe()));
    }

    const uintptr_t sp_main = stack_probe();
    bool main_off_coro_stack = true;
    for (int i = 0; i < kCoroNum; ++i) {
        main_off_coro_stack = main_off_coro_stack && !in_stack(cors[i], sp_main);
    }
    std::printf("[main       ] 校验：主上下文探针不在任何协程栈内 -> %s\n",
                main_off_coro_stack ? "是 OK" : "否!!");
    std::printf("[main       ] 演示结束，main 正常 return；"
                "两个协程仍挂在自己的栈上，随进程退出被回收\n");
    return 0;
}
