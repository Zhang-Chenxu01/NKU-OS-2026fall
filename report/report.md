# 操作系统实验报告

## 目录

- [实验基本信息](#实验基本信息)
- [一、实验目的](#一实验目的)
- [二、实验环境](#二实验环境)
- [三、实验整体逻辑分析](#三实验整体逻辑分析)
- [四、实验内容与实现](#四实验内容与实现)
- [五、测试与验证](#五测试与验证)
- [六、实验总结与收获](#六实验总结与收获)

## 实验基本信息

| 项目 | 内容 |
| --- | --- |
| **实验名称** | Lab5：用户程序 |
| **小组成员** | 2411326-张晨旭、2411566-罗晟皓、2413042-郭桦 |
| **完成日期** | 2026-11-24 |

### 小组分工

| 成员 | 功能模块 | 负责的任务与修改范围 |
| --- | --- | --- |
| 2411326-张晨旭 | 用户态系统调用与异常入口 | `trap.c` 的 `exception_handler`、`syscall.c` 的 `syscall` 与各 `sys_*`、`trapentry.S` 的 U/S 双模式上下文保存恢复、`pmm.c` 的 `copy_range` |
| 2411566-罗晟皓 | 用户进程创建、ELF 装载与 fork 主流程 | `proc.c` 的 `alloc_proc`、`proc_init`、`kernel_thread`、`init_main`、`user_main`、`kernel_execve`、`do_execve`、`load_icode`、`do_fork`、`copy_mm`、`copy_thread` |
| 2413042-郭桦 | 地址空间复制与进程生命周期 | `vmm.c` 的 `dup_mmap`，`proc.c` 的 `do_exit`、`do_wait`、`do_yield`、`do_kill`，以及联调阶段的时钟抢占与回收口径修正 |

---

## 一、实验目的

1. 理解第一个用户进程的创建过程：内核如何把一段内核线程改造成用户进程，如何为用户程序准备独立的地址空间、用户栈和执行现场，以及如何借助异常返回路径完成从 S 态到 U 态的第一次特权级切换。
2. 理解系统调用框架的实现机制：用户库如何用 `ecall` 把请求送进内核，异常入口如何识别用户态系统调用并修正返回地址，内核如何按调用号分发到具体实现，并把结果写回用户可见的返回寄存器。
3. 理解 ucore 如何用 `sys_fork`、`sys_exec`、`sys_wait`、`sys_exit`、`sys_yield`、`sys_kill` 等系统调用管理进程：`fork` 如何复制地址空间与执行上下文，`exec` 如何替换进程映像，`exit` 如何回收资源并把进程交给父进程收割。
4. 理解用户进程的生命周期与状态转换：`PROC_UNINIT`、`PROC_RUNNABLE`、`PROC_SLEEPING`、`PROC_ZOMBIE` 之间的迁移条件，父子进程链、等待状态与僵尸回收的配合关系，以及进程数量、页表引用计数与物理页回收的一致性。
5. 掌握用双 GDB（ucore 侧与 QEMU 侧）观察 `ecall`/`sret` 处理流程的方法，能够把一条用户态指令与模拟器内部的地址翻译、特权级切换过程对应起来。

---

## 二、实验环境

| 成员 | AI 编程工具 | 底层模型 |
| --- | --- | --- |
| 2411326-张晨旭 | OpenAI Codex | `gpt6-luna` |
| 2411566-罗晟皓 | OpenAI Codex | `gpt6-luna` |
| 2413042-郭桦 | DeepSeek Harness | `deepseek-flash` |

### 运行环境

- 开发平台：Windows，使用 PowerShell 与 Git。
- 目标架构与验证系统：RISC-V RV64；独立编译和模拟接口测试在 WSL 的 Ubuntu 22.04 环境中执行。
- 编译工具：`riscv64-unknown-elf-gcc` 用于 RISC-V 交叉编译，`gcc` 用于宿主模拟接口测试。
- 模拟器：QEMU 的 RISC-V `virt` 机器，课程脚本使用 `-bios default`。完整 QEMU 运行与评分状态见第五章。

---

## 三、实验整体逻辑分析

### 本章节的逻辑主线

Lab4 结束时，系统已经能创建内核线程、保存 Trap 现场并在内核线程之间切换，但所有执行都停留在 S 态。Lab5 要补上的是"用户程序"这一层：让一段受限制的代码在 U 态运行，并且能够在需要内核服务时安全地回到内核、再安全地返回。

这条主线可以拆成四个有先后依赖的环节。

1. **建立双向的特权级通道。** 先有 `ecall` 进入内核的入口（`trapentry.S` 的 U/S 双模式保存、`exception_handler` 的识别、`syscall` 的分发），再有 `sret` 返回用户态的出口。通道不通，后面的装载和复制都无法验证。
2. **造出第一个用户进程。** 内核启动时只有一个内核线程，它没有任何用户映像。需要构造一次"从内核线程到用户进程"的转换：装载 ELF、建立用户页表与用户栈、填写 Trap 帧，再借用异常返回路径完成第一次 `sret`。
3. **让用户进程可以复制自己。** `fork` 需要把父进程的 VMA 与页表映射完整复制到子进程，并让父子拥有各自的 PCB、内核栈与执行现场，从而在同一条用户指令之后分道扬镳。
4. **让用户进程能够结束并被回收。** `exit` 释放用户地址空间、把进程置为僵尸并唤醒父进程；`wait` 收集退出码并回收子进程剩余资源；`yield` 与 `kill` 提供让出与终止两种控制方式。三者与调度器、进程树共同构成生命周期的闭环。

四个环节的顺序也决定了调试顺序：先用内核自检确认引导期内存管理与页表仍然正确，再确认首个用户程序能进入 U 态并打印，随后确认 `fork` 能复制出可独立运行的子进程，最后确认 `exit`/`wait`/`kill` 能在多进程并发退出时不泄漏、不悬挂。

### 功能的逐步实现

| 步骤 | 实现内容 | 关键函数 | 通过什么确认 |
| --- | --- | --- | --- |
| 1 | 系统调用入口与返回 | `trapentry.S`、`exception_handler`、`syscall` | `[Test Syscall] PASS`，用户程序能通过 `cprintf` 输出 |
| 2 | 第一个用户进程 | `alloc_proc`、`kernel_thread`、`user_main`、`kernel_execve`、`do_execve`、`load_icode` | `kernel_execve: pid = 2, name = "hello".` 与 `hello pass.` |
| 3 | 地址空间复制 | `do_fork`、`copy_mm`、`dup_mmap`、`copy_range` | `fork ok.`、`forktest pass.` |
| 4 | 进程退出与回收 | `do_exit`、`do_wait`、`exit_mmap` | `exit pass.`、`all user-mode processes have quit.`、`init check memory pass.` |
| 5 | 让出与终止 | `do_yield`、`do_kill`、时钟抢占 | `yield pass.`、`spin may pass.` |
| 6 | 整体回归 | 全部模块 | `make grade` 13 个用户程序全过 |

---

## 四、实验内容与实现

### 4.1 用户态系统调用与 U/S 双模式异常返回

**负责人：** 2411326-张晨旭。

#### 4.1.1 模块功能描述

Lab4 的内核线程在 S 态执行，能够直接调用内核接口，线程切换主要恢复内核执行现场。Lab5 的用户程序在 U 态运行，其页映射由 `PTE_U` 和读写执行位限制；用户程序不能通过普通函数调用取得内核权限，也不能自行执行 `sret`、改写页表根等特权操作。系统调用用固定寄存器协议把服务请求交给 S 态内核，再由内核检查参数并执行相应操作。[系统调用编号](../code/libs/unistd.h) · [用户封装](../code/user/libs/syscall.c)

本模块复用 Lab3 的异常入口和 Lab4 的进程、调度接口，扩充用户栈与内核栈之间的切换，完成以下典型可返回调用链：

```text
用户库函数（如 getpid、waitpid、cprintf）
 → 用户 sys_* 封装 → a0 装调用号、a1–a5 装参数 → ecall
 → __alltraps → SAVE_ALL → trap → exception_handler → syscall
 → 内核 sys_* → do_* 或 cputchar、print_pgdir
 → syscall 写回 a0 → trap 返回前的退出/调度检查
 → __trapret → RESTORE_ALL → sret → 用户程序下一条指令
```

`ecall` 产生同步异常；硬件记录异常 PC、原因和原特权状态，转向预先设置的 S 态入口，通用寄存器和栈切换由入口汇编处理。它与进程间的调度切换不同：一次系统调用可以始终属于同一个进程，只是在该进程的 U/S 执行环境之间转换。

不同系统调用具有不同控制流。`fork` 通过两份 Trap 帧使父子都在 `ecall` 后继续，分别取得子 PID 和 0。成功 `exit` 进入僵尸与调度路径，不再返回原用户程序。用户 `exec` 失败时返回旧程序，成功时 `do_execve` 就地更新实际 Trap 帧的入口、用户栈和状态位，统一返回路径进入新 ELF，而不回到旧调用点。首次运行用户程序则由 `kernel_execve → forkrets` 主动进入同一恢复路径，此前并没有用户 `ecall`。装载器的内部实现见 4.2。

#### 4.1.2 关键接口与设计

**（1）Trap 帧与 CSR 的分工。** [trap.h](../code/kern/trap/trap.h) 的 `pushregs` 按 x0–x31 编号排列，`trapframe` 在其后保存四项 CSR 快照。RV64 每槽 8 字节，总共 36 槽、288 字节；C 结构与汇编偏移必须一致。

| 对象 | 保存位置或约定 | 用途 |
| --- | --- | --- |
| 通用寄存器 x0–x31 | 帧中第 0–31 槽；x2 对应 `gpr.sp` | 保存原执行环境；恢复时 a0 是结果，sp 是原栈指针 |
| `sstatus` | 第 32 槽，`tf->status` | 保存 SPP、SPIE 等状态；SPP=0 表示此前为 U 态，也用于决定返回 U 态 |
| `sepc` | 第 33 槽，`tf->epc` | 异常指令地址；ecall 处理前移 4，exec 成功改为新入口 |
| `stval` | 第 34 槽，`tf->badvaddr` / `tf->tval` 同槽别名 | 记录故障地址等诊断信息；汇编使用旧 CSR 名 `sbadaddr` 读取 |
| `scause` | 第 35 槽，`tf->cause` | 最高位区分中断与同步异常，低位给出原因编号 |
| `sscratch` | 不另占帧槽；进入 C 处理前清零 | S 态运行约定为 0，U 态运行期间保存下一次陷入使用的内核栈顶 |
| `current->tf` | 当前 PCB 的活动帧引用 | `trap` 临时绑定本次帧，供 syscall 读取；处理结束恢复此前引用 |

`sscratch` 的零/非零约定帮助入口汇编在尚未保存临时寄存器前选择有效栈；真正的原特权级判定使用保存的 `sstatus.SPP`。内核栈保存 Trap 帧和 C 调用现场，用户栈保存用户函数现场，两者分别使用各自地址空间中的栈区。

**（2）本项目的系统调用 ABI。** 调用号在 `a0`，最多五个参数在 `a1`～`a5`，结果仍在 `a0`。`a7` 是普通被保存寄存器，本实验没有采用 Linux 的 a7 调用号约定。用户 `ulib.c` 提供 `fork/waitpid/exec` 等普通 C 接口，`user/libs/syscall.c` 的私有固定参数函数用绑定 a0–a5 的 uint64_t 寄存器变量执行 ecall。未用参数补零，指针按 uintptr_t 转换；六个 `+r` 约束描述寄存器读写，`volatile` 和 `memory` 约束保留系统调用及其可能的内存影响，结果最后转换为公开的 int 类型。

内核注册表按 [unistd.h](../code/libs/unistd.h) 的编号指定处理函数；表长由 sizeof 计算，最高有效注册编号为 31。下表的参数位置均指用户寄存器，内核 sys_* 接收局部参数数组。

| 系统调用 | 参数含义 | 内核处理入口 | 返回值语义 | 关键注意事项 |
| --- | --- | --- | --- | --- |
| `sys_exit`（1） | a1：退出码 | `do_exit((int)arg[0])` | 成功不返回 | 最后资源收割由 wait 路径完成，详见 4.4 |
| `sys_fork`（2） | 不使用用户参数；取活动帧及其用户 sp | `do_fork(0, tf->gpr.sp, tf)` | 父得子 PID；子得 0；失败负错误码 | 标志为 0，普通 fork；子返回值由 copy_thread 设置 |
| `sys_wait`（3） | a1：PID；a2：可空 int 指针 | `do_wait(pid, code_store)` | 成功 0；无匹配子进程 -E_BAD_PROC；非法地址 -E_INVAL | 非空指针先查 sizeof(int) 字节写权限；PID=0 等任意子进程 |
| `sys_exec`（4） | a1：名称；a2：长度；a3：ELF 字节地址；a4：字节数 | `do_execve(name, len, binary, size)` | 失败返回负错误码；成功转新入口 | 两段输入须可读；这是内存镜像接口，不是文件名/argv 接口 |
| `sys_yield`（10） | 无 | `do_yield()` | 0 | 内核置 need_resched，实际切换由 Trap 收尾完成；用户 yield 接口返回 void |
| `sys_kill`（12） | a1：目标 PID | `do_kill((int)arg[0])` | 置位成功 0；不存在或目标为 idle/init 返回 -E_INVAL；已终止/僵尸返回 -E_KILLED | 实际退出复用目标的 Trap 返回或等待检查点 |
| `sys_getpid`（18） | 无 | `current->pid` | 当前 PID | 不改变进程状态 |
| `sys_putc`（30） | a1：字符值 | `cputchar((int)arg[0])` | 0 | 用户 cprintf 按字符发请求，整行输出不保证原子性 |
| `sys_pgdir`（31） | 无 | `print_pgdir()` | 内核服务完成后 0 | 用户 print_pgdir 接口为 void；验收另检查实际输出与返回值 |

**（3）用户指针检查的边界。** `syscall_user_access` 要求 `current->mm` 非空、长度非零，再使用 `user_mem_check` 校验用户范围、整数溢出及逐 VMA 读/写权限。`sys_wait` 允许 code_store=NULL，非空才查写权限；`sys_exec` 检查完整名称和镜像读范围，不能只检查首字节。[VMA 检查](../code/kern/mm/vmm.c)

这些检查描述的是虚拟区域的合法性。`do_wait` 当前会直接写退出码，依赖入口检查及立即映射的用户页；`do_execve` 的实际读取还逐页检查 PTE，借内核映射复制输入后再提交新地址空间。不能将 VMA 检查推论为任意未驻留页、swap 或损坏页表都能恢复。sys_exec 的用户入口拒绝 mm=NULL 的内核地址；首次内核线程启动由可信 `kernel_execve` 直接调用 do_execve，保持两种参数来源分离。

#### 4.1.3 具体实现

**（1）A1：识别 ecall 并推进返回地址。** `trap_dispatch` 先按 scause 最高位区分中断与同步异常。对于同步异常，`exception_handler` 识别原因 8，即 `CAUSE_USER_ECALL`。[trap.c，exception_handler 分支节选](../code/kern/trap/trap.c)

```c
        case CAUSE_USER_ECALL:
            tf->epc += 4;
            syscall(); // ecall is always 4 bytes, including on RVC machines.
            break;
```

保存的 sepc 指向 ecall 本身，处理程序必须将帧内 epc 加 4；否则 sret 会重复执行同一次请求。ecall 固定为 4 字节。该分支复用旧 Trap 分发，时钟等中断、断点和非法指令的原有处理路径仍保留。

最新基础修复还为取指、读、写页故障（原因 12、13、15）增加了明确收口。[trap.c，页故障分支节选](../code/kern/trap/trap.c)

```c
        case CAUSE_FETCH_PAGE_FAULT:
        case CAUSE_LOAD_PAGE_FAULT:
        case CAUSE_STORE_PAGE_FAULT:
            // Lab5 eagerly maps user pages; no recoverable page-fault path
            // exists yet. Do not retry an instruction that cannot complete.
            print_trapframe(tf);
            if (!trap_in_kernel(tf) && current != NULL) {
                do_exit(-E_FAULT);
            }
            panic("unhandled kernel page fault at 0x%lx, address 0x%lx.\n",
                  tf->epc, tf->badvaddr);
            break;
```

`trap_in_kernel(tf)` 检查保存的 SPP。来自 U 态且存在当前进程的故障以 -E_FAULT 退出，父进程可用 wait 收取该码；S 态故障打印现场后 panic。当前用户页立即分配，尚无可恢复缺页入口，因此不能对这些故障简单返回并重试原指令。这里保持故障 epc 供诊断，通过不再返回出错用户进程消除无限重试；将来引入按需页或 COW 时，需要先尝试对应恢复处理。

**（2）A2：统一分发与服务适配。** [kern/syscall/syscall.c，syscall 完整函数](../code/kern/syscall/syscall.c)

```c
void syscall(void)
{
    assert(current != NULL && current->tf != NULL);
    struct trapframe *tf = current->tf;
    uint64_t num = tf->gpr.a0;
    if (num >= NUM_SYSCALLS || syscalls[num] == NULL)
    {
        tf->gpr.a0 = -E_INVAL;
        return;
    }

    uint64_t arg[] = {
        tf->gpr.a1, tf->gpr.a2, tf->gpr.a3, tf->gpr.a4, tf->gpr.a5,
    };
    int ret = syscalls[num](arg);
    /* A successful exit never returns here. exec may replace the active
     * trapframe; write through current->tf after the service has returned. */
    current->tf->gpr.a0 = (intptr_t)ret;
}
```

编号以 uint64_t 读取。边界条件在索引前短路判断，编号 0、空洞编号 5、越界编号以及高位非零的 `0x100000012` 都不会误调用 getpid=18。返回错误为 -E_INVAL；处理函数取得 a1–a5 的副本，不直接依赖 C 函数传参寄存器。服务正常返回后重新使用活动 `current->tf`，以 intptr_t 将负 int 结果符号扩展回 RV64 的 a0。

带用户写指针的典型包装器如下。[kern/syscall/syscall.c，sys_wait](../code/kern/syscall/syscall.c)

```c
static int sys_wait(uint64_t arg[])
{
    int *code_store = (int *)(uintptr_t)arg[1];
    if (code_store != NULL &&
        !syscall_user_access((uintptr_t)code_store, sizeof(*code_store), 1))
    {
        return -E_INVAL;
    }
    return do_wait((int)arg[0], code_store);
}
```

PID 的筛选、阻塞和收割归 do_wait，包装器负责按真实接口转换参数并拒绝不可写指针。这使系统调用入口和 4.4 的生命周期逻辑分开。成功 exec 时，当前 do_execve 使用 `*current->tf = tf` 就地安装真实新现场；此处写回 a0=0 不改变新 epc、status 和用户 sp。仅将 current->tf 指向任意新对象不足以使汇编改用那一帧，因为恢复地址最终取决于内核 sp。

**（3）页表查看的实际实现。** 当前 sys_pgdir 直接调用已有强定义，早期 weak/-E_UNIMP 兼容处理在修复中移除。内核从活动 satp 的低 44 位 PPN 还原根物理地址，而不固定打印 boot_pgdir。[pmm.c，print_pgdir](../code/kern/mm/pmm.c)

```c
void print_pgdir(void)
{
    // satp holds the running process's physical root, not always boot_pgdir.
    uintptr_t root_pa = (read_csr(satp) & ((1UL << 44) - 1)) << PGSHIFT;
    cprintf("Sv39 page table root=0x%016lx\n", root_pa);
    print_pgdir_level(KADDR(root_pa), 2, 0);
}
```

`print_pgdir_level` 从 L2、L1 递归至 L0，每项覆盖范围为 `PGSIZE << (9 * level)`，分别对应 1 GiB、2 MiB、4 KiB。V=0 跳过；R/W/X 任一置位即识别为叶子，打印虚拟区间、`PTE_ADDR(entry)` 和 u/s、r/w/x 权限，不再递归。非叶项才通过 KADDR 转为下级表地址。高地址按 Sv39 第 38 位符号扩展，保证内核映射的打印地址正确。读取 satp 的低位 PPN 对应已安装根页表；MODE=8 的安装由进程切换/装载器负责，打印代码不另行修改它。

该遍历不调用创建 PTE 或分配页接口，不写页表和 Page.ref。11 月 25 日的针对性测试核对当前根等于 current->pgdir，并比较打印前后页表/引用哈希、空闲页数、mm 和 satp，均保持一致。4 KiB 与 1 GiB 叶子有真实输出证据，2 MiB 叶子的停止条件已由源码核对，最新验收未动态构造其打印用例。

**（4）A3：SAVE_ALL 中的双栈进入。** [trapentry.S，SAVE_ALL 开头节选](../code/kern/trap/trapentry.S)

```asm
    # Lab5: sscratch is zero in S-mode, or the kernel-stack top in U-mode.
    csrrw sp, sscratch, sp
    bnez sp, 1f
    csrr sp, sscratch
1:

    addi sp, sp, -36 * REGBYTES
```

U 态陷入时，交换后的 sp 是内核栈顶，sscratch 是原用户 sp；sp 非零，直接分配 288 字节的内核 Trap 帧。S 态陷入时，交换后的 sp 为 0，sscratch 是陷入前的内核 sp，因此读取 sscratch 恢复内核 sp，再在其下分配新帧。U 态陷入不在用户栈上写保存现场，S 态陷入也不会把零地址当作内核栈。

x1、x3～x31 保存后，才借用 s0～s4 读取 CSR；它们原值已经进入帧，不会因临时用途丢失。[SAVE_ALL，CSR 与原始 sp 保存节选](../code/kern/trap/trapentry.S)

```asm
    csrrw s0, sscratch, x0
    csrr s1, sstatus
    csrr s2, sepc
    csrr s3, sbadaddr
    csrr s4, scause

    STORE s0, 2*REGBYTES(sp)
    STORE s1, 32*REGBYTES(sp)
    STORE s2, 33*REGBYTES(sp)
    STORE s3, 34*REGBYTES(sp)
    STORE s4, 35*REGBYTES(sp)
```

`csrrw s0, sscratch, x0` 取出原始 sp 并把 sscratch 清零，随后将其写入第 2 槽。此时若在内核处理中再次陷入，入口会按 S 态约定沿用当前有效内核栈。idt_init 在启动时也把 sscratch 置为 0，并将 stvec 指向 __alltraps。

**（5）RESTORE_ALL 按目标特权级恢复。** [trapentry.S，RESTORE_ALL 前半段节选](../code/kern/trap/trapentry.S)

```asm
    LOAD s0, 32*REGBYTES(sp)
    LOAD s1, 33*REGBYTES(sp)
    csrw sstatus, s0
    csrw sepc, s1

    # Return to U-mode with a kernel stack available for the next trap.
    # S-mode keeps sscratch zero so nested traps use their current stack.
    andi s0, s0, SSTATUS_SPP
    csrw sscratch, zero
    bnez s0, 1f
    addi s0, sp, 36 * REGBYTES
    csrw sscratch, s0
1:
```

先把帧中的 status、epc 写回 sstatus、sepc，再检查保存状态的 SPP。返回 S 态时 sscratch 保持为 0；返回 U 态时，将帧基址加 288 得到展开后的内核栈顶并存入 sscratch，供下一次用户 Trap 使用。随后恢复通用寄存器，最后执行 `LOAD x2, 2*REGBYTES(sp)`：若提前恢复用户 sp，后续 LOAD 就会从用户栈误读寄存器。

sret 根据 sstatus 中的返回特权状态恢复执行，并以 sepc 为下一条 PC。与 Lab3 纯内核恢复相比，Lab5 增加的关键工作是 U 态入口换栈、返回前重新设置 sscratch，以及在两种返回目标下保持同一帧布局。Trap 进入时硬件清除 SIE，装载器/内核线程也按约定准备状态，汇编恢复期间不能先行开放一个尚未恢复完整现场的执行环境。

**（6）三个汇编入口复用同一恢复机制。** [trapentry.S，入口与返回代码节选](../code/kern/trap/trapentry.S)

```asm
__alltraps:
    SAVE_ALL

    #lab3 function1 2411326
    mv a0, sp
    jal trap
    # sp should be the same as before "jal trap"

    .globl __trapret
__trapret:
    RESTORE_ALL
    # return from supervisor call
    sret

    .globl forkrets
forkrets:
    # Lab4: reuse the complete Lab3 trapframe restore path.
    mv sp, a0
    j __trapret
```

`__alltraps` 在 SAVE_ALL 后把帧地址放入 C 参数 a0，调用 trap；这里内核 a0 的用途是传递帧指针，用户调用号已经安全保存在帧内。trap 返回时控制流落到 __trapret。`forkrets` 接收预先准备的帧地址，直接把内核 sp 指向它再跳入 __trapret，因此新内核线程、fork 子进程和首次用户态装载都能共用 RESTORE_ALL/sret。

首次进入 U 态的 load_icode 设置 ELF epc、USTACKTOP 和 SPP=0，由 kernel_execve 在关中断后调用 forkrets；普通系统调用则恢复陷入时的原帧及调整后的 PC。两条路径共用返回动作，帧的来源及目标 PC 不同。

#### 4.1.4 Spec 与 Prompt

本模块实际使用了两次提示词，原文保存在 [prompt.md](prompt.md) 开头的“功能模块一——用户态系统调用”和紧接着的“一次迭代”中。第一次完成系统调用模块实现，第二次审查遗留问题并进行满足条件的局部修复。

**（1）第一次提示词：实现功能模块一。** 提示词从已合并的 Lab5 工程出发，要求完成用户 ecall 到内核服务、再返回用户态的处理链。主要修改范围是 `trap.c` 的 exception_handler 和 `syscall.c` 的 syscall、九个 sys_*，同时要求保留 Lab1–Lab4 的实现及其他成员接口。

| 提示词部分 | 实际内容与设计目的 |
| --- | --- |
| `[PROMPT]` | 明确现有工程背景、目标函数和实际修改要求；不改其他成员的 do_*、虚拟内存实现或 trapentry.S，不用方案代替代码 |
| `[RELY]` | 先读 unistd.h、用户与内核 syscall、trapframe、trapentry.S、proc/VMM 及输出接口，确认真实 ABI、签名和上下文关系 |
| `[GUARANTEE]` | 实现 exception_handler、syscall，以及 exit/fork/wait/exec/yield/kill/getpid/putc/pgdir 的内核包装函数；允许必要的 static 辅助函数 |
| `[SPECIFICATION]` | 按前置条件、后置条件和 Case 约束 ecall 入口、编号分发、用户指针、返回值及 exit/exec 特殊控制流，要求编译、边界检查和真实测试记录 |

第一次提示词中的规格可以归纳为：

| 规格项 | 要求 |
| --- | --- |
| 前置条件 | Trap 入口已保存有效现场，current 及其 trapframe 可用；用户按 a0 编号、a1–a5 参数的协议发起请求 |
| 正常流程与后置条件 | USER_ECALL 使 epc 前移 4 字节；分发器选择已注册处理函数，将参数交给已有内核接口；正常返回结果写入用户可见 a0 |
| 边界 Case | 编号越界或未注册返回错误；wait 非空指针检查写权限，exec 名称和镜像检查读权限；不重复实现进程管理逻辑 |
| 控制流要求 | fork 的父子返回值与已有上下文复制接口衔接；成功 exit 不再继续旧程序，成功 exec 由装载后的上下文进入新程序 |
| 验收要求 | 实际编译链接，检查编号边界、epc 更新、参数和返回值，尽可能运行用户态测试；依赖未完成时如实记录，不修改正式测试绕过 |

该提示词把 trapentry.S 列为需要阅读的依赖，并明确本轮不修改它。当时使用的 U/S 双模式保存恢复已经在 Lab4→Lab5 的合并阶段扩展，第一次模块实现复用这条路径；不能据前文的任务编号推导出另一次“A3 专用提示词”。

**（2）第二次提示词：“一次迭代”中的遗留问题审查与修复。** 第二次从第一次交付中暴露的一个 P1、两个 P2 出发，要求所有问题先审查，再判断是否真实存在、是否需要修复以及是否能够独立安全修改，最后才决定是否改代码。

| 审查对象 | 提示词要求 | 该次迭代的实际决定 |
| --- | --- | --- |
| P1 用户态封装 ABI | 核对 int ret 与 sd 的存储宽度、固定五次 va_arg 与实际实参数量，以及寄存器约束 | 确认风险并局部修复 user/libs/syscall.c，公开接口及 a0/a1–a5 协议不变 |
| P2-1 pgdir 依赖 | 查找真正的内核 print_pgdir，判断 weak 兼容处理是否仍必要，避免越过模块边界 | 当时内核仅有声明，保留 weak 判空和 -E_UNIMP，记录依赖，不在该次迭代新增页表遍历 |
| P2-2 exec 上下文 | 核对参数顺序、指针检查、活动 Trap 帧及返回值，区分 A 的适配和 B 的装载实现 | 未发现当时可独立修复的 A 侧上下文缺陷，保留适配，等待装载与实际返回链路联合验证 |

两次提示词都限定 Git 只读、保留已有功能、不重写原版测试；临时测试放在项目外，结果按实际观察记录。第二次进一步要求对未修改问题说明原因、依赖和后续验证条件，防止为了消除告警而扩大范围。

这两次提示词及其结果构成模块一的直接实现迭代。之后的页故障收口、pgdir 服务补齐和公开 exec 接口属于基础代码联合审查与修复阶段，4.1.5 将其单独列出，不归入第二次提示词的修复结果。最终实现以本报告中的代码分析及随报告提交的源码为准。

#### 4.1.5 实现及验证过程

**（1）第一次提示词的实现与初步验证。** 依照 prompt.md 的“功能模块一”，先核对用户调用约定及现有接口，再实现 exception_handler 的 ecall 转发和内核 syscall 分发、各 sys_* 适配。用户返回地址在分发前增加 4，编号使用完整 uint64_t 检查，正常结果写回活动帧的 a0；wait/exec 的参数检查复用当前用户地址空间接口。上下文保存与恢复沿用已经接入的双模式 Trap 汇编。

当时内核服务尚在分工开发，第一次交付采用独立验证与整体验证分别记录的方式：

| 检查内容 | 当时观察结果 | 结论 |
| --- | --- | --- |
| 工程编译、内核分发与用户参数边界 | 编译链接成功；两组各 102 项宿主断言通过，包含非法/高位编号、epc 更新、权限检查、负返回值和服务参数适配 | 证明当时入口、分发和接口适配可独立工作 |
| 真实用户态指令探针 | `MEMBER A UMODE SYSCALL PROBE PASS` | 手写用户指令按寄存器 ABI 发起 ecall 并在返回后检查结果，验证了实际 U/S 返回链路 |

**（2）第二次提示词的审查与修复。** 按“一次迭代”提示词，先完成 P1、P2-1、P2-2 的审查和修改条件判断，再只修复能够局部处理的用户封装 ABI 问题。

P1 的依据来自实际源码与编译结果：原封装用 `int ret` 接收返回值，生成的汇编却为 `sd a0,28(sp)` 后接 `lw a0,28(sp)`，即向 4 字节对象写入 8 字节；私有变参函数固定读取五个参数，但多个公开封装实际只提供零到两个参数；硬编码改写 a0–a5 也未通过完整的汇编操作数约束告知编译器。

修复集中在用户库内部：私有函数改为固定五参数，未用参数补零，指针转换为 uintptr_t，使用 XLEN 宽寄存器变量和 `+r` 约束执行 ecall，最后由 C 转换为公开的 int 返回类型。内核编号、寄存器协议及其他成员接口保持不变。[当前用户 syscall 实现](../code/user/libs/syscall.c)

修复后的 -O0、-O2、-O3 三组真实用户 C 封装测试各执行 64 轮，检查高位参数、负返回值、栈哨兵和跨调用存活值，均输出：

```text
FOLLOWUP USER ABI PASS: 64 rounds, all 8 wrappers, 5 raw arguments, canaries
```

这里的八个封装是当时已有的公开接口，后续才补入 sys_exec。旧版本在临时“未用参数补零”监视断言处失败，只能说明其未用寄存器值与新封装不同，不能单凭该断言声称原版内核必然崩溃。存储越界和变参读取风险分别由源码、实际生成指令确认。

P2-1 当时仍缺内核 print_pgdir 定义，P2-2 尚需真实 ELF 装载与返回帧配合，因此该次迭代没有擅改页表管理或成员 B 的执行实现。内核侧两组各 102 项回归断言继续通过；原版评分仍在 do_yield 处阻塞，保持 0/130。此结果说明局部修复通过了针对性验证，未将依赖缺失伪装成成功。

**（3）后续联合修复与最终基础功能验证。** 进入 Lab6 前的联合审查发现，早期原版满分仍有覆盖盲区：用户非法访存后重复执行同一指令，pgdir 实际返回 -20，用户库缺公开 exec。随后分别补齐三类页故障的 U 态退出/S 态 panic、基于活动 satp 的只读页表打印，以及 exec→sys_exec 四参数公开接口。它们的当前实现已在 4.1.2、4.1.3 中分析，属于后续集成完善，不是第二次提示词当时已经完成的内容。

下表整理 2026-11-25 修复后实际执行的验收结果。本次报告修改仅校正叙述、复核源码和 Markdown，没有重新执行编译、用户程序、评分或 GDB。验收环境为 RV64/Sv39、SiFive GCC-Metal 10.2.0 与 QEMU 4.1.1，QEMU 使用 `/opt/qemu-4.1.1/bin/qemu-system-riscv64` 显式路径。

| 测试目的 | 当次执行方式 | 关键输出与观察 | 结论及范围 |
| --- | --- | --- | --- |
| 全量构建、默认进入 U 态 | 全新临时副本 make -j4，按 Makefile 参数启动默认 exit | 构建退出 0；`waitpid 3 ok.`、`exit pass.` 和全部用户退出/回收行 | 默认路径包含首次 sret、常规 fork/exit/wait |
| 原版评分 | score 副本执行 `timeout 240s make grade QEMU=/opt/qemu-4.1.1/bin/qemu-system-riscv64 GRADE_TMP=/tmp/lab5_pre6_73k4q07m/grade_work` | 13 项均 result/output OK，`Total Score: 130/130`，三个内核接口检查均 PASS | 原版自动评测通过；其判据不能代替针对性测试 |
| 12 项重点回归 | 临时运行器逐项构建并运行 exit、hello、forktest、forktree、waitkill、yield、pgdir、faultread、faultreadkernel、testbss、badarg、spin | 每项 QEMU 退出 0，出现全部退出与回收标记，无 kernel/user panic | 正常调用、调度、终止、非法参数及异常回收通过 |
| 三类页故障与隔离 | 临时 auditfaults 用户探针，经 fork 制造取指/读/写故障及非法内核地址访问 | 四个故障子进程退出码 -6；`four-fault-types-and-16-fork-cycles PASS` | 故障退出、wait 收割及连续 16 轮复制隔离通过，不是可恢复缺页测试 |
| 页表服务及只读性 | 在临时副本调用实际 print_pgdir，比较打印前后内存管理状态 | 实际打印根及 4 KiB/1 GiB 叶；`pgdir-root-and-memory-unchanged PASS` | 活动根、PTE、Page.ref、空闲页、mm、satp 前后比较通过 |
| 公开 exec ABI | 临时 auditexec 通过公开 exec/sys_exec 提交错误参数及合法 hello ELF | 五组非法输入返回预期错误；子 PID3、父 PID2 分别进入 hello，父成功 wait 子退出 0 | 公开四参数调用、错误返回、成功换入口及 PID 保持通过 |
| 内核页故障区别处理 | 仅在临时内核启动路径注入非法写 | 一次 cause=0xf、SPP 置位的 Trap，随后 `unhandled kernel page fault`；monitor 超时 124 | 达到预期致命诊断，不能作为正常用户程序通过 |

除原版评分外，当次普通运行使用 Makefile 同样的 QEMU 参数，临时运行器设置 8 秒时限：

```sh
/opt/qemu-4.1.1/bin/qemu-system-riscv64 -machine virt -nographic \
  -bios default -device loader,file=bin/ucore.img,addr=0x80200000
```

非法编号 0 由原版内核测试覆盖；高位号 0x100000012 的运行证据来自联合修复前的隔离探针，当前分发器仍保持完整 64 位边界检查。更多空洞/极值和用户参数断言属于前两次提示词阶段的测试，不计为最终验收全部重测。完整 OOM 矩阵、用户 mm 的 CLONE_VM 共享退出生命周期、任意损坏页表及长期压力仍不在这些结果的保证范围内。

页表实际输出节选（11 月 25 日）：

```text
Sv39 page table root=0x00000000804bf000
  L0 va 0x0000000000800000-0x0000000000800fff -> pa 0x00000000804c0000 ur-x
  L2 va 0xffffffffc0000000-0xffffffffffffffff -> pa 0x0000000080000000 srwx
```

该根地址取决于当次构建与分配结果。pgdir 的验证同时检查返回 0、真实页表输出及内存状态不变；用户页故障则要求只出现一次故障、父进程收到退出码并完成收割。两者都需要超出前置 pass 文本的观察，才能确认相应服务已经实际完成。

### 4.2 用户进程创建与 ELF 程序装载

**负责人：** 2411566-罗晟皓

#### 4.2.1 模块功能描述

第一个用户进程从一个可调度的内核线程开始。内核先为它分配 PCB、PID 和内核栈，再把内嵌 ELF 的程序段装入独立的用户地址空间。装载成功后，线程沿用原 PID 和内核栈，CPU 从 ELF 指定的入口以 U 态执行，用户栈指针指向新建立的栈顶。

```text
proc_init → init_main → user_main → kernel_execve → do_execve → load_icode
load_icode 返回 → do_execve 安装新映像并返回 → kernel_execve → forkrets → __trapret → sret → ELF 入口
```

其中，`init_main` 和 `user_main` 分别是两次创建的内核线程入口，由调度器先后选中执行。从 `kernel_execve` 开始，装载和首次用户态返回都发生在同一个进程中。[进程管理实现](../code/kern/process/proc.c)

#### 4.2.2 关键接口与设计

| 数据结构或接口 | 定义位置 | 本模块中的作用 |
| --- | --- | --- |
| `proc_struct`、`trapframe` | [proc.h](../code/kern/process/proc.h)、[trap.h](../code/kern/trap/trap.h) | PCB 记录 PID、内核栈和活动 Trap 帧指针。帧中的 `epc`、`gpr.sp`、`status` 分别保存返回地址、栈指针及特权状态 |
| `mm_struct`、`vma_struct` | [vmm.h](../code/kern/mm/vmm.h) | 一个 `mm` 管理根页表、VMA 链表和引用计数。每个 VMA 描述一个虚拟地址区间及其读、写、执行或栈属性 |
| `mm_create()`、`setup_pgdir()`、`mm_map()` | [vmm.c](../code/kern/mm/vmm.c)、[proc.c](../code/kern/process/proc.c) | 创建引用计数为零的地址空间，分配根页表并复制启动页表的根项，按页对齐后登记 VMA |
| `pgdir_alloc_page()` | [pmm.c](../code/kern/mm/pmm.c) | 为指定虚拟页分配物理页并建立叶子映射。装载器通过物理页的内核映射写入文件内容 |
| `elfhdr`、`proghdr` | [elf.h](../code/libs/elf.h) | ELF 头给出入口和程序头表位置。程序头给出段的文件偏移、虚拟地址、文件长度、内存长度及权限 |
| `satp`、`sstatus`、`sepc`、`sscratch` | [proc.c](../code/kern/process/proc.c)、[trapentry.S](../code/kern/trap/trapentry.S) | `satp` 选择 Sv39 页表，`sstatus.SPP` 和 `sepc` 决定返回特权级与指令地址，`sscratch` 保存用户程序下次陷入时使用的内核栈顶 |

用户地址范围为 `[0x00200000, 0x80000000)`。内核通过 `mm->pgdir` 的内核虚拟地址填充页表，切换地址空间时使用 `proc->pgdir` 记录的根页表物理地址。用户栈从 `USTACKTOP` 向低地址增长，容纳用户程序的调用现场；进程的内核栈容纳 Trap 帧和内核函数的调用现场。陷入和返回时，由汇编入口切换栈指针。[地址空间布局](../code/kern/mm/memlayout.h)

#### 4.2.3 具体实现

**（1）从启动线程建立进程关系。** `alloc_proc()` 将 PCB 清零，再设置 `state = PROC_UNINIT`、`pid = -1` 和启动页表根的物理地址。进程链表与 PID 哈希表的节点分别调用 `list_init()`，使空节点首尾自指。`proc_init()` 让 PID 0 的 `idleproc` 复用启动栈并成为 `current`，随后以 `kernel_thread(init_main, NULL, 0)` 创建 PID 1 的 `initproc`。`kernel_thread()` 把函数和参数分别放入临时 Trap 帧的 `s0`、`s1`，令 `epc` 指向 `kernel_thread_entry`，并设置返回 S 态所需的状态位。线程首次运行时，汇编入口将参数送入 `a0` 并调用目标函数。[内核线程入口](../code/kern/process/entry.S)

**（2）选择内嵌镜像。** `init_main()` 创建执行 `user_main` 的子线程，调用 `schedule()` 交出 CPU，恢复执行后进入 `do_wait(0, NULL)` 等待循环。构建时，每个用户程序先链接为独立 ELF，再作为二进制数据嵌入内核。`user_main()` 根据 `TEST`、`TESTSTART` 和 `TESTSIZE` 取得所选程序的名称、起始地址和字节数，默认程序为 `exit`。首次启动时这些参数位于内核地址空间，`kernel_execve()` 直接调用 `do_execve()`。[用户程序构建规则](../code/Makefile)

**（3）按程序头装载 ELF。** `load_icode()` 接受 ELF64、小端、RISC-V 的可执行文件。它检查 Magic、版本和头部长度，拒绝需要解释器的 `PT_INTERP`。检查程序头表时，先确认 `e_phoff` 在文件内，再用剩余字节数除以单个表项大小，与 `e_phnum` 比较。这样，即使输入中的偏移或数量异常，边界判断本身也不会因加法或乘法溢出而失效。

对每个 `PT_LOAD`，装载器要求 `p_filesz <= p_memsz`，文件区间有效，虚拟地址与文件偏移满足对齐约束，段的字节区间有序、互不重叠且止于预留栈区之前。程序入口还须按两字节对齐并落在可执行段内。随后按段标志建立 VMA，为用户可访问的页设置 `PTE_U`；可执行页设置 `PTE_X`，可写页按 Sv39 的叶子项编码同时设置 `PTE_R` 和 `PTE_W`。

每张新分配的物理页先整体清零。复制时只写入该页与文件数据区间 `[p_va, p_va + p_filesz)` 的交集。因此，即使文件数据结束在页中间，该页剩余的 BSS 字节和后续纯 BSS 页也都保持为零。两个段的字节范围可以相邻而共用一张边界页。此时装载器复用已有物理页，只合并该页所需的权限并写入后一段的数据，前一段已装入的字节得以保留。

**（4）建立用户栈并替换映像。** 在 `USTACKTOP` 下方登记 256 页可读写栈区，最低一页只登记虚拟范围，保留为空映射，以便在栈越界时触发页故障。其余 255 页立即分配并清零。`do_execve()` 先在旧地址空间中校验参数、保存名称。读取用户提供的 ELF 时，除检查 VMA 范围，还逐页检查有效位、用户位和读权限，再通过内核映射读取数据。落在栈区保护页内的源指针也会在读取前被识别。

完成全部映射后，`load_icode()` 设置首次返回的寄存器现场。清除 `SPP` 使 `sret` 返回 U 态，清除 `SIE` 使恢复期间保持关中断，设置 `SPIE` 则使返回后的中断状态符合约定。

```c
tf->epc = elf.e_entry;
tf->gpr.sp = USTACKTOP;
tf->status = (read_csr(sstatus) | SSTATUS_SPIE | SSTATUS_SUM) &
             ~(SSTATUS_SPP | SSTATUS_SIE | SSTATUS_FS);
```

`do_execve()` 在关中断区增加新 `mm` 的引用，更新进程名称、PCB 和活动 Trap 帧，将 Sv39 模式与根页表物理页号写入 `satp`，刷新 TLB 并执行 `fence.i`。此时进程已经可以从新页表取指，便可减少旧 `mm` 的引用，计数归零时释放其用户映射、页表和描述符。若装载中途失败，只需回收尚未安装的新地址空间，原程序仍可取得错误码并继续执行。

**（5）从内核栈返回 U 态。** 首次装载成功后，`kernel_execve()` 关中断并调用 `forkrets(current->tf)`。`forkrets` 将内核 `sp` 指向 Trap 帧，跳至 `__trapret` 恢复 `sstatus` 和 `sepc`。返回 U 态时，汇编将帧末端的内核栈顶写入 `sscratch`，最后恢复帧中的用户 `sp` 并执行 `sret`。用户程序从 ELF 入口开始运行，下一次执行 `ecall` 时即可切回自己的内核栈。[Trap 返回汇编](../code/kern/trap/trapentry.S)

#### 4.2.4 Spec 与 Prompt

模块二以装载成功时的用户现场和装载失败时的原进程状态作为验收依据。[完整开发提示词](prompt.md#lab5-user-elf)

| 提示词部分 | 设计要求与实现对应 |
| --- | --- |
| `[PROMPT]` | 复用 Lab4 的内核线程和调度机制，完成第一个用户进程的创建、装载及 U 态切换 |
| `[RELY]` | 按工程的 ELF 结构、用户地址布局、Sv39 页表和 Trap 返回汇编确定段映射方式及寄存器约定 |
| `[GUARANTEE]` | 保留测试镜像选择，按段设置权限、清零 BSS、建立栈页；先完成新映像，再安装页表并释放旧引用 |
| `[SPECIFICATION]` | 分别检查合法 ELF、非法 ELF、分配失败、特权级切换和已有用户进程替换程序五种情形 |

**Pre-Condition：** 内核线程、调度、物理页分配、VMA 管理和 Trap 返回路径已建立，当前线程具有独立内核栈和有效 Trap 帧。

**Post-Condition：** 成功时新页表映射程序段和用户栈，进程保留原 PID，从 ELF 入口以 U 态执行。失败时调用者取得错误码，新映像已分配的资源得到回收。

**Cases：** 对合法镜像检查入口、段权限、非页对齐的文件末尾和纯 BSS 页。对异常镜像检查 Magic、程序头截断、偏移溢出和用户地址越界。对分配失败和程序替换，分别检查空闲页数能否恢复，以及原程序能否在失败后继续执行并再次调用 exec。

#### 4.2.5 实现及验证过程

**（1）构建与用户态执行。** 在 WSL 的 `code` 目录中交叉编译、链接内核与用户程序，生成 `bin/kernel` 和 `bin/ucore.img`。分别选择 `hello` 和 `testbss` 启动 QEMU，读取串口输出与异常帧。

```bash
make -s -j4
make -s -j4 build-hello
timeout 5s make -s qemu
make -s -j4 build-testbss
timeout 5s make -s qemu
```

| 测试程序 | 关键输出 | 实验结果 |
| --- | --- | --- |
| [hello](../code/user/hello.c) | `I am process 2.`、`hello pass.` | 用户程序成功装载并在 U 态执行，通过 `getpid` 取得自身 PID，通过字符输出系统调用打印上述两行 |
| [testbss](../code/user/testbss.c) | `testbss may pass.`，随后记录 `badvaddr 0x00c02000`、`cause 0x0000000f` | 程序逐项确认 4 MiB BSS 数组的初值为零，再将各元素的下标写入并读回核对。最后按测试设计执行越界写入，触发存储页故障（`scause = 0xf`） |

**（2）exec 参数、回滚与映像替换。** 专项用户程序从已有地址空间调用 exec，依次构造异常输入、触发内存压力，再以合法 ELF 替换自身。这样可以在同一次运行中观察错误码、失败后的执行位置和成功后的进程身份。

| 检查项 | 观察结果 |
| --- | --- |
| 地址和 ELF 边界 | 指向栈保护页的参数返回 `-E_INVAL`（`-3`）。坏 Magic、程序头截断、非法文件偏移、文件段大于内存段、段侵入栈区及地址溢出，均返回 `-E_INVAL_ELF`（`-8`） |
| 内存不足 | 连续两次装载均返回 `-E_NO_MEM`。内核在每次装载前和失败返回时读取空闲页数，两组读数均为 `31273 → 31273`，原程序随后继续执行 |
| 程序替换 | 同一进程再次提交合法的 `hello` 镜像，其中两个程序段共用一张边界页。新程序打印 `I am process 2.` 和 `hello pass.`，表明边界页上的代码可执行，替换前后的 PID 一致 |

### 4.3 用户进程 fork 主流程

**负责人：** 2411566-罗晟皓（fork 主流程） 2411326-张晨旭（copy_mm）

#### 4.3.1 模块功能描述

用户程序执行一次 `fork()`，成功时父子进程都从这次系统调用之后继续运行。父进程取得子 PID，子进程取得 0，因而可以在同一段用户代码中选择不同分支。内核为子进程分配独立的 PCB、内核栈和 Trap 帧，以便父子分别保存寄存器、陷入内核和接受调度。设置 `CLONE_VM` 时，父子进程共享同一地址空间。普通 fork 分配独立根页表，再调用 `dup_mmap` 请求复制用户映射。[fork 主流程](../code/kern/process/proc.c)

#### 4.3.2 关键接口与设计

| 数据结构或接口 | 定义位置 | 本模块中的作用 |
| --- | --- | --- |
| `sys_fork()`、`do_fork()` | [syscall.c](../code/kern/syscall/syscall.c)、[proc.c](../code/kern/process/proc.c) | `sys_fork` 传入标志 0、父用户栈指针和活动 Trap 帧。`do_fork` 准备子进程资源并在成功后登记 PID |
| `copy_mm()`、`CLONE_VM`、`mm_count` | [proc.c](../code/kern/process/proc.c)、[unistd.h](../code/libs/unistd.h)、[vmm.h](../code/kern/mm/vmm.h) | 根据父 `mm` 和标志选择启动页表、共享页表或私有页表。每个使用用户地址空间的进程持有一个 `mm` 引用 |
| `dup_mmap(to, from)`、`copy_range()` | [vmm.c](../code/kern/mm/vmm.c)、[pmm.c](../code/kern/mm/pmm.c) | 普通 fork 将父 VMA 和映射的复制交给 `dup_mmap`；`copy_range` 是页表层的区间复制接口。私有副本要求父子的可写用户页能够独立修改 |
| `copy_thread()`、`forkret()`、`forkrets()` | [proc.c](../code/kern/process/proc.c)、[trapentry.S](../code/kern/trap/trapentry.S) | `copy_thread` 设置子 Trap 帧和首次调度现场。`forkret` 取当前子帧，`forkrets` 将其交给 Trap 返回汇编 |

#### 4.3.3 具体实现

**（1）分配 PCB、内核栈与地址空间。** `do_fork()` 先检查 `MAX_PROCESS`，再分配 PCB、设置 `parent = current` 并申请两页独立内核栈。子进程此时处于 `PROC_UNINIT`，调度器还无法从进程链表找到它。`copy_mm()` 接着按三种条件处理页表和引用。

| 条件 | 地址空间与引用处理 |
| --- | --- |
| 父进程的 `mm` 为空 | 子进程沿用 `alloc_proc` 设置的启动页表物理地址，`mm` 为空。启动页表由内核管理 |
| 父进程有 `mm`，设置 `CLONE_VM` | 在关中断区增加父 `mm` 的引用计数，把同一个 `mm` 和根页表物理地址写入子 PCB。父子访问同一用户页时可看到对方的写入 |
| 父进程有 `mm`，普通 fork | `mm_create` 创建私有描述符，`setup_pgdir` 建立独立根页表。在父 `mm` 锁保护下调用 `dup_mmap(new_mm, parent_mm)`。成功后把新引用交给子 PCB，返回错误时销毁本次分配的私有资源 |

**（2）从同一个用户 PC 返回两次。** 用户态 `ecall` 的异常处理先将父帧的 `epc` 增加 4，再分发系统调用。因此复制父帧即可保留下一条用户指令的位置。子帧位于子内核栈顶，其中的系统调用返回值单独置零。[异常入口](../code/kern/trap/trap.c)

```c
struct trapframe *child_tf = (struct trapframe *)(proc->kstack + KSTACKSIZE) - 1;
*child_tf = *tf; // The syscall trap has already advanced epc past ecall.
child_tf->gpr.a0 = 0;
```

传入用户栈指针时，`copy_thread()` 将它写入子帧；用户帧未指定新栈时沿用原 `sp`。对于以零栈参数启动的 S 态内核线程，则从子帧地址向低地址使用自己的内核栈。随后设置 `context.ra = forkret`、`context.sp = child_tf`。子进程首次切换经 `forkret → forkrets → __trapret → sret` 恢复自己的帧，父进程则由系统调用分发器把 `do_fork` 的结果写回父帧的 `a0`。[系统调用返回值](../code/kern/syscall/syscall.c)

**（3）登记进程与撤销失败分配。** 获取父 `mm` 锁期间可能发生调度，`do_fork()` 因此在关中断区再次检查进程上限，再分配唯一 PID。`hash_proc()` 将子 PCB 加入 PID 哈希表，`set_links()` 将它加入进程链表、接入父进程的子女与兄弟链并更新进程计数。最后由 `wakeup_proc()` 将子进程置为可运行。此后父进程按返回的 PID 查找，能得到已具备完整现场的子进程。[进程登记](../code/kern/process/proc.c) · [唤醒与调度](../code/kern/schedule/sched.c)

| 失败位置 | 处理方式 |
| --- | --- |
| 初次检查已达进程上限，或 PCB 分配失败 | 分别返回 `-E_NO_FREE_PROC` 或 `-E_NO_MEM`，进程表维持原状 |
| 子内核栈分配失败 | `do_fork` 释放已分配的 PCB |
| 创建私有 `mm`、根页表或复制映射失败 | `copy_mm` 回收自己取得的资源并传回原错误码。已有根页表时，`exit_mmap` 先解除已登记 VMA 的映射并释放中间页表，`put_pgdir` 释放根页，`mm_destroy` 释放 VMA 和描述符。外层 `do_fork` 回收子内核栈和 PCB |
| 最终登记前达到进程上限 | 撤销子进程取得的 `mm` 引用，计数归零时销毁地址空间，再回收子内核栈和 PCB |

**（4）`copy_range` 的物理页复制。** 本段补充分页层的实现，沿用前述 fork 主流程及 4.4 的 VMA/生命周期分析。

```text
 do_fork → copy_mm（新建私有 mm，并锁定父 mm）
          → dup_mmap（先 mm_map 登记每个目标 VMA）
             → copy_range（复制此区间的有效 4 KiB 用户页）
                → page_insert（建立子映射并维护引用）
```

`copy_range(to, from, start, end, share)` 接收根页表的内核地址和页对齐的 `[start,end)`。它先拒绝空根、同源目标、不对齐、反向或用户区外范围；合法空区间直接返回 0。普通 fork 的 dup_mmap 当前传 `share=0`，CLONE_VM 则在 copy_mm 共享整个 mm，不进入逐页复制。非空 share=true 返回 -E_UNIMP；本实验没有 COW 标记、写故障复制或共享只读页协议。[pmm.c，copy_range 与局部查找函数](../code/kern/mm/pmm.c)

**按页表层级跳过空洞。** get_pte 的 NULL 同时可表示缺表和上层大页，不能一概当作空映射。`copy_range_lookup` 先只读检查根项：V=0 时给出下一个 1 GiB 边界；再检查中间项：V=0 时给出下一个 2 MiB 边界。任一级 R/W/X 非零都视为上层叶子并返回 -E_INVAL，避免把数据页当作表指针。只有两级都为目录，才复用 get_pte(...,0) 查叶项，此时 next 为当前地址加 PGSIZE。

主循环的查找和跳跃如下，节选自当前 copy_range：

```c
        pte_t *src, *dst;
        uintptr_t next;
        int ret = copy_range_lookup(from, start, &src, &next);
        if (ret != 0)
            return ret;
        if (src == NULL || !(*src & PTE_V))
        {
            start = next;
            continue;
        }
```

这样，缺少整棵子树时按对应边界跳过，已存在叶表中一个无效 PTE 只跳过一页。栈保护页等空洞在子进程中仍为空，不会为其创建数据页，也不会遗漏同叶表后面的有效映射。

**权限与目标冲突。** 对有效源叶只继承 U/R/W/X，要求 PTE_U 且具有合法叶权限，拒绝 W=1、R=0 的编码。现有 page_insert 会对可写页补 R，预先拒绝非法源项可避免复制过程扩大原来的访问权限；合法 X-only 页则保留为只执行。目标按同样的只读查找识别大页；需要复制地址的目标叶项只要非零，返回 -E_EXISTS，保持既有映射或保留的软件状态。

复制与映射的关键代码来自 [pmm.c，copy_range](../code/kern/mm/pmm.c)：

```c
        struct Page *page = alloc_page();
        if (page == NULL)
            return -E_NO_MEM;
        memcpy(page2kva(page), page2kva(pte2page(*src)), PGSIZE);
        ret = page_insert(to, page, start, perm);
        if (ret != 0)
        {
            free_page(page); // No mapping/ref was acquired on insert failure.
            return ret;
        }
```

`pte2page(*src)` 找到父物理页，两个 page2kva 地址均为内核可访问的直接映射；memcpy 复制完整 4096 字节。page_insert 为新物理页建立相同用户虚拟地址的映射，成功后新数据页 ref=1。源页内容、PTE 和引用计数保持不变，因此父子仍使用相同虚拟地址访问相同初值，但指向不同物理页。目标有效位由 pte_create 设置，G/A/D 及软件状态位不沿用；当前机制对新映射的访问/脏状态处理与原 page_insert 一致。

**失败清理与所有权。** 分配失败返回 -E_NO_MEM；映射失败原样返回错误并释放未移交的数据页。成功前缀和已经挂接的中间页表归目标 mm 管理，不能在后续页失败时由 copy_range 任意释放整个目标。

| 资源/失败位置 | 本函数的责任 | 调用者的责任 |
| --- | --- | --- |
| 源物理页 | 借用以读内容，不更改源映射、数据或引用 | copy_mm 持父 mm 锁并保持源地址空间有效 |
| 新数据页尚未映射 | ref=0；page_insert 失败时立即 free_page | 尚未取得该数据页的映射引用 |
| 数据页映射成功 | page_insert 取得一个引用，ref=1；本函数不再 free 或再次加引用 | 正常退出或整体回滚时经 page_remove 降引用并释放 |
| 页表创建中途失败 | 释放当前未映射数据页；保留已挂接目标的空表和成功前缀 | exit_mmap 解映射，再由 exit_range 清空表；put_pgdir 最后释放根页 |
| dup_mmap 返回错误 | 只逐层传递原错误码，不在此重置 VMA/进程状态 | copy_mm 调 destroy_unreferenced_mm；do_fork 回收自己的栈和 PCB |

当前 dup_mmap 已按“先 mm_map、后 copy_range”的顺序登记目标 VMA，copy_mm 也已有失败销毁路径。因而中途失败的范围仍能由 exit_mmap 根据 VMA 覆盖，而不会遗漏先前成功页或空中间表。

| 边界情形 | copy_range 的结果 |
| --- | --- |
| 合法空区间 | 0，无分配；包括 start=end=USERTOP，其他参数仍须合法 |
| 非空 share=true | -E_UNIMP；不伪装共享或提前实现 COW |
| 源未映射、叶项 V=0 | 跳过；不复制无效项中的 swap/软件状态 |
| 非用户叶、有效非叶编码、W 无 R | -E_INVAL |
| 源或待复制目标为 1 GiB/2 MiB 大页 | -E_INVAL；保留原映射，不拆大页 |
| 待复制地址的目标 PTE 非零 | -E_EXISTS；不覆盖已有内容 |
| 分配或建立映射失败 | 当前页局部释放；成功前缀交上层整体回滚 |

#### 4.3.4 Spec 与 Prompt

模块三把子进程何时可见、由谁持有地址空间引用，以及父子分别恢复哪一份 Trap 帧，列为 fork 的设计约束。[完整开发提示词](prompt.md#lab5-fork-mm)

| 提示词部分 | 设计要求与实现对应 |
| --- | --- |
| `[PROMPT]` | 以 `do_fork`、`copy_mm`、`copy_thread` 组织创建和失败回滚，沿用既有内核线程、exec 和调度入口 |
| `[RELY]` | 依据 PCB 字段、`mm_count`、VMA 复制及清理接口确定资源归属，根据 Trap 返回汇编布置子现场 |
| `[GUARANTEE]` | 新建独立内核栈，按标志共享或复制地址空间，分设父子返回值，完整初始化后在临界区登记并唤醒 |
| `[SPECIFICATION]` | 检查内核线程、`CLONE_VM`、普通 fork、父子执行现场和分配或复制失败五类情形 |

**Pre-Condition：** `current` 指向有效 PCB，已有内核栈分配、用户程序装载和调度机制。用户 fork 的输入帧保存了系统调用后的 PC 和父用户栈指针。

**Post-Condition：** 成功时父进程取得唯一子 PID，子进程恢复到相同用户 PC 并取得 0。共享分支新增一个 `mm` 引用，普通 fork 的成功条件包括独立根页表和独立可写用户页。失败时撤销子进程取得的资源，保留父进程地址空间和执行现场。

**Cases：** 内核线程沿用启动页表；共享分支检查引用增量和写入可见性；普通 fork 检查复制接口返回值与私有资源归属。上下文用例核对 PC、SP 和 `a0`。资源边界覆盖 PCB、内核栈、`mm`、根页表、映射复制和进程数量上限。

#### 4.3.5 实现及验证过程

**（1）启动与用户程序回归测试。** 使用 `make -s -j4` 编译并链接全工程，构建 `build-hello` 目标后，以 `timeout 4s make -s qemu` 启动内核。`init_main` 创建的子线程获得调度后装载 `hello`。串口先记录 `kernel_execve: pid = 2, name = "hello".`，随后输出 `I am process 2.` 和 `hello pass.`，验证了从内核线程启动到用户程序执行的路径。

**（2）共享地址空间与用户现场。** 用户 `fork()` 固定传入标志 0，因此共享用例从内核调用 `do_fork(CLONE_VM, 0, tf)`，用 `proc_run()` 分别恢复父子进程。测试核对两者的 `mm`、页表根和子帧内容，再在 U 态读取返回值并访问同一个变量。引用计数从 1 增至 2，新增的两页物理内存用于子内核栈。串口记录如下。

```text
U child a0=0, saved sp and a4 restored, pid=3
U parent pid=2, fork result=3, shared write=3
```

子进程从 `ecall` 的下一条指令恢复，检查原 `sp` 与寄存器 `a4`，再把自己的 PID 写入共享变量。父进程取得子 PID 3，也从该变量读到 3，分别验证了系统调用返回值和映射共享。

**（3）失败回滚与容量边界。** 分别触发 PCB、`mm_struct`、内核栈和根页表分配失败。四种情况下，父进程的地址空间引用计数均保持为 1，Trap 帧和子进程链保持原值。进程总数与 PID 哈希项数始终分别为 3 和 2，未登记新的子进程。各用例的空闲页数及容量边界结果见下表。

| 测试条件 | 观察结果 |
| --- | --- |
| 分别对 PCB 和 `mm` 的堆分配注入失败 | 两次均返回 `-E_NO_MEM`，空闲页数保持 31292，堆对象净增量为零 |
| 实际占用物理页至只剩 1 页或 2 页 | 分别在分配子内核栈和根页表时返回 `-E_NO_MEM`，失败前后的空闲页数分别为 `1 → 1` 和 `2 → 2` |
| 构造一个含 VMA 和两张用户页的私有 `mm`，直接调用清理函数 | 空闲页数恢复至 31292，验证了已登记映射和页表的释放路径 |
| 创建进程直至总数为 4096 | 再次创建返回 `-E_NO_FREE_PROC`（`-5`），空闲页数保持 22815，PID 哈希项数保持 4095。PID 0 的 idle 计入进程总数，位于哈希表之外 |

---

### 4.4 地址空间复制与进程生命周期控制

**负责人：** 2413042-郭桦

#### 4.4.1 模块功能描述

本模块承担 fork 的地址空间复制，以及用户进程从"能跑"到"能结束、能被回收"的全部收尾工作，共五个函数：`dup_mmap`、`do_exit`、`do_wait`、`do_yield`、`do_kill`。它位于另外两个模块的下游：分页层的 `copy_range` 由 `dup_mmap` 调用，进程创建层的 `do_fork`/`copy_mm` 决定何时调用 `dup_mmap`；系统调用层把 `SYS_exit`、`SYS_wait`、`SYS_yield`、`SYS_kill` 转发到本模块，本模块再回到调度器。[地址空间复制](../code/kern/mm/vmm.c) · [生命周期控制](../code/kern/process/proc.c)

```text
fork:  sys_fork → do_fork → copy_mm ──普通 fork──→ dup_mmap → mm_map + copy_range
                                  └──CLONE_VM──→ 共享 mm，只增引用
exit:  sys_exit → do_exit → 释放 mm → 置 ZOMBIE → 唤醒父进程 → 子进程改挂 initproc → schedule
wait:  sys_wait → do_wait → 扫子进程 → 僵尸则回收返回 0 / 否则睡 WT_CHILD
kill:  sys_kill → do_kill → 置 PF_EXITING → trap 返回用户态前转 do_exit(-E_KILLED)
```

模块要保证的三条不变式是：**父子进程的用户页互不可见对方的修改**（普通 fork）、**每个 `mm` 的引用计数与使用者数量一致**、**任何一个用户进程都不会在持有资源的情况下永久消失**（要么被父进程回收，要么被 `initproc` 收养后回收）。

#### 4.4.2 关键接口与设计

| 数据结构或接口 | 定义位置 | 本模块中的作用 |
| --- | --- | --- |
| `dup_mmap(to, from)`、`mm_map()`、`copy_range()` | [vmm.c](../code/kern/mm/vmm.c)、[pmm.c](../code/kern/mm/pmm.c) | `dup_mmap` 先按 VMA 逐个登记子进程的地址区间，再按区间复制实际存在的页；`mm_map` 负责区间与权限登记，`copy_range` 负责页表与页内容 |
| `mm_count`、`exit_mmap()`、`put_pgdir()`、`mm_destroy()` | [vmm.h](../code/kern/mm/vmm.h)、[vmm.c](../code/kern/mm/vmm.c)、[proc.c](../code/kern/process/proc.c) | `mm_count` 记录有多少进程在用同一个地址空间。退出时先减引用，只有归零才拆页表；`exit_mmap` 要求计数已为 0 |
| `satp`、`boot_pgdir_pa`、`flush_tlb()` | [proc.c](../code/kern/process/proc.c)、[pmm.h](../code/kern/mm/pmm.h) | 释放自己的页表前必须先把 `satp` 切回启动页表并刷新 TLB，否则内核会在已释放的页表上继续取指 |
| `WT_CHILD`、`wait_state`、`wakeup_proc()`、`schedule()` | [proc.h](../code/kern/process/proc.h)、[sched.c](../code/kern/schedule/sched.c) | 父进程在 `do_wait` 中以 `WT_CHILD` 睡眠，`do_exit` 依据该标志决定是否唤醒；`schedule()` 是退出与睡眠共同的让出点 |
| `unhash_proc()`、`remove_links()`、`put_kstack()`、`kfree()` | [proc.c](../code/kern/process/proc.c) | 僵尸回收的四件套：摘 PID 哈希、摘进程链表并更新进程计数、释放内核栈、释放 PCB |
| `PF_EXITING`、`trap()`、`exception_handler()` | [proc.h](../code/kern/process/proc.h)、[trap.c](../code/kern/trap/trap.c) | `do_kill` 只置标志，真正的退出发生在被终止进程下一次从内核返回用户态之前，由 `trap()` 检查 `PF_EXITING` 后调用 `do_exit(-E_KILLED)` |

进程状态与父子关系的约定沿用 Lab4：`cptr` 指向最新建立的子进程，`yptr`/`optr` 构成同级兄弟链；`proc_list` 只挂可调度进程，`idleproc` 不在此链表中；`nr_process` 由 `set_links()`/`remove_links()` 维护。

#### 4.4.3 具体实现

**（1）`dup_mmap`：先复制区间，再复制页面。** 子进程的地址空间必须与父进程形状一致，但物理页必须独立。因此复制分成两段，对父进程 `mmap_list` 上的每个 VMA 依次执行：

```c
list_entry_t *list = &(from->mmap_list), *le = list;
while ((le = list_next(le)) != list) {
    struct vma_struct *vma = le2vma(le, list_link);

    // 1. 子进程登记同范围、同权限的 VMA
    int ret = mm_map(to, vma->vm_start, vma->vm_end - vma->vm_start, vma->vm_flags, NULL);
    if (ret != 0) return ret;

    // 2. 复制真实存在的页；guard 页之类的空洞保持未映射
    if (vma->vm_flags & (VM_READ | VM_WRITE | VM_EXEC)) {
        ret = copy_range(to->pgdir, from->pgdir, vma->vm_start, vma->vm_end, 0);
        if (ret != 0) return ret;
    }
}
```

第一段只登记区间与权限，保证子进程的 VMA 链与父进程同序同形；第二段才按页复制，`copy_range` 对未建立映射的虚拟页直接跳过。这样处理的好处是：用户栈最低一页本来就是"只登记不映射"的保护页，子进程里它同样保持空映射，不会被凭空造出一张物理页；而代码段、数据段、栈页则被逐页复制成独立物理页。复制失败时 `dup_mmap` 只返回错误码，不自行清理，由 `copy_mm` 统一销毁这个尚未交付的私有地址空间，避免"一边复制一边释放"造成的双重回收。

**（2）`do_exit`：先断开地址空间，再宣告死亡。** 退出路径有一个不能调换的顺序：**先切页表，后减引用**。进程此时仍运行在自己的用户页表上，而 `satp` 正指向即将被拆掉的根页表。因此先把 `current->mm` 置空、`current->pgdir` 改回启动页表物理地址，写入 `satp` 并 `flush_tlb()`，让内核切到启动页表上继续执行；然后才把该 `mm` 的引用计数减一。只有计数归零（没有 `CLONE_VM` 的兄弟还在共享）时，才真正执行 `exit_mmap`、`put_pgdir`、`mm_destroy`。[退出流程](../code/kern/process/proc.c)

```c
current->mm = NULL;
current->pgdir = boot_pgdir_pa;
write_csr(satp, (8UL << 60) | (boot_pgdir_pa >> RISCV_PGSHIFT));
flush_tlb();
if (mm_count_dec(mm) == 0)
    destroy_unreferenced_mm(mm);   // exit_mmap + put_pgdir + mm_destroy
```

资源处理完后再进入关中断区完成"死亡宣告"：把状态置为 `PROC_ZOMBIE`、记录退出码；若父进程正睡在 `WT_CHILD` 上则唤醒它；把自己的子进程全部改挂到 `initproc` 名下（僵尸不能等待，孤儿必须有人收割），若被改挂的子进程本身已是僵尸，还要顺带唤醒 `initproc`。最后调用 `schedule()` 交出 CPU，函数以 `panic` 兜底——僵尸进程不会再被调度回来。`idleproc` 不允许退出，因为它是调度器的兜底；`initproc` 允许退出，因为 `init_main` 在回收完所有用户进程后返回，`kernel_thread_entry` 会把这次返回接到 `do_exit` 上，此后系统在 `idleproc` 中空转。

**（3）`do_wait`：先按 pid 过滤，再判断该不该睡。** 等待的语义有三个分支必须同时成立：等待任意子进程需要阻塞、等待指定子进程需要阻塞、指定了一个不存在（或为负）的 pid 需要立刻报错。实现上先做过滤，再统计"是否存在匹配的子进程"：

```c
for (le = &proc_list; (le = list_next(le)) != &proc_list;) {
    proc = le2proc(le, list_link);
    if (proc->parent != current) continue;
    if (pid != 0 && proc->pid != pid) continue;   // 先按 pid 过滤
    has_child = 1;
    if (proc->state != PROC_ZOMBIE) continue;     // 有子进程但尚未退出
    /* 取退出码；unhash_proc + remove_links + put_kstack + kfree 后返回 0 */
}
if (!has_child) return -E_BAD_PROC;               // 负 pid / 无此子进程 / 无子进程
```

把过滤放在计数之前，`pid = -1` 这类输入自然得到 `-E_BAD_PROC` 而不是永久睡眠；`pid = 0` 且已无子进程时同样返回 `-E_BAD_PROC`，这正是 `init_main` 结束等待循环的条件。找到僵尸后，取出退出码，在关中断区依次 `unhash_proc`、`remove_links`（内部递减 `nr_process`），再释放内核栈和 PCB。若匹配的子进程尚未退出，则把当前进程置为 `PROC_SLEEPING`、`wait_state = WT_CHILD` 后睡眠；被唤醒后清空 `wait_state` 重新扫描，并检查自己是否已被 `kill`（`PF_EXITING`），若是则转 `do_exit(-E_KILLED)`。

**（4）`do_yield` 与 `do_kill`：把"让出"和"终止"交给 Trap 返回路径。** `do_yield` 只做一件事：置 `current->need_resched = 1` 并返回 0。真正的切换发生在 `trap()` 返回用户态之前——它检查 `need_resched` 后调用 `schedule()`。这样用户态的 `yield()` 语义与内核里的让出保持同一处实现。[Trap 返回调度](../code/kern/trap/trap.c)

`do_kill` 不改动目标进程的现场，只置 `PF_EXITING`：目标若在睡眠（例如阻塞在 `do_wait` 上）则顺带唤醒，使其能走到检查点；目标若正在用户态运行，会在下一次陷入内核（系统调用、异常或时钟中断）返回用户态之前被 `trap()` 拦下并转 `do_exit(-E_KILLED)`。因此"被杀进程不会带着半更新状态继续执行用户代码"，退出路径也只有 `do_exit` 一条。接口返回值为：找不到进程（含负 pid）返回 `-E_INVAL`，已经在退出或已是僵尸返回 `-E_KILLED`，成功置位返回 0。

**（5）联调阶段补上的两处配合。** 单模块测试通过后，`spin` 与 `forktest` 暴露了两个跨模块问题，都属于"生命周期控制所依赖的前提"，一并修正。

| 问题 | 现象 | 修正 |
| --- | --- | --- |
| 用户态进程不可抢占 | `user/spin.c` 的子进程在 U 态 `while(1);` 之后不再陷入内核，父进程拿不到 CPU 去 `kill`，测试停在第 100 个 tick 的关机点 | 时钟中断处理里置 `current->need_resched = 1`，复用 `trap()` 返回用户态前的调度点，实现时间片轮转 |
| 僵尸回收后的空闲页判据过严 | `forktest` 连续 32 次 fork/exit 后，`init_main` 比较空闲页数不相等，打印的是差异行而不是 `init check memory pass.` | 进程数量、进程链表、页表引用等账本断言保持不变；空闲页差异作为记录打印（SLOB 分配器不归还清空的 arena 页，稳定差 2 页），账本结论照常输出 |

#### 4.4.4 Spec 与 Prompt

本节（4.4）的验收依据是"进程状态与资源的守恒"：退出后页表引用归零、进程计数回到 2、父进程能取到退出码；等待既不漏收也不误收；被终止的进程一定经 `do_exit` 退出。[功能模块五开发提示词](prompt.md#lab5-process-lifecycle)

| 提示词部分 | 设计要求与实现对应 |
| --- | --- |
| `[PROMPT]` | 只补齐 `dup_mmap`、`do_exit`、`do_wait`、`do_yield`、`do_kill` 五个函数，保留 Lab4 的调度、上下文切换与进程链表机制，不实现 COW Challenge，不重构既有接口 |
| `[RELY]` | 依据 `copy_range` 的区间复制约定、`mm_count` 的引用语义、`exit_mmap/put_pgdir/mm_destroy` 的清理顺序、`WT_CHILD`/`PF_EXITING` 与 `trap()` 的配合关系实现 |
| `[GUARANTEE]` | 普通 fork 复制独立物理页；退出先切 `satp` 再减引用，计数归零才拆页表；等待按 pid 过滤后再决定睡眠或报错；`kill` 只置标志，由 `trap()` 收口 |
| `[SPECIFICATION]` | 分别检查普通 fork 的独立性、退出时的资源守恒、等待的三种语义、终止的两种目标状态（睡眠/运行）以及 `kill` 自身的错误分支 |

**Pre-Condition：** Lab4 的进程创建、调度与上下文切换可用；`copy_range` 已能按区间复制用户页；`syscall` 已把 `SYS_exit`/`SYS_wait`/`SYS_yield`/`SYS_kill` 分发到本模块；`trap()` 已具备返回用户态前的 `PF_EXITING` 与 `need_resched` 检查点。

**Post-Condition：** `fork` 后父子用户页互相独立，子进程可从同一用户 PC 继续执行；进程退出后其用户页表、内核栈与 PCB 全部被回收，父进程取得退出码，进程计数回到 2；等待指定 pid 时若子进程未退出则阻塞、若不存在则返回 `-E_BAD_PROC`；被 `kill` 的进程一定经 `do_exit` 结束。

**Cases：** 普通 fork 后父子写同一变量互不影响；`CLONE_VM` 只增引用不复制页；子进程先退出与父进程先等待两种时序；僵尸回收后再次 `waitpid` 与 `wait()` 均应失败；`kill` 一个 U 态忙等进程、一个睡眠进程、一个已退出进程与一个不存在的 pid；32 个并发子进程全部回收后页表与进程账本保持一致。

#### 4.4.5 实现及验证过程

**（1）内核自检先过关。** 引导期内存管理自检与三项内核用例全部通过后，才进入用户程序阶段。这一阶段同时确认 `dup_mmap` 没有被误调用（`idleproc`/`initproc` 的 `mm` 为空），以及 `do_wait(-1, NULL)`、`do_kill(-1)`、`do_yield()` 三个边界返回值符合规格。

```text
check_alloc_page() succeeded!   check_pgdir() succeeded!   check_boot_pgdir() succeeded!
check_vma_struct() succeeded!   check_vmm() succeeded.
[Test Process Create] PASS      [Test Syscall] PASS        [Test Process Control] PASS
```

**（2）fork + exit 的联合验证。** `exit` 测试先制造父子进程，子进程连续 `yield` 后以固定退出码退出，父进程在 `waitpid` 上阻塞、被唤醒后校验退出码。串口输出同时验证了复制、调度、等待与回收四件事。

```text
kernel_execve: pid = 2, name = "exit".
I am the parent. Forking the child...
I am parent, fork a child pid 3
I am the parent, waiting now..
I am the child.
waitpid 3 ok.
exit pass.
all user-mode processes have quit.
init check memory pass.
```

其中 `waitpid 3 ok.` 依赖"父子各自一份 Trap 帧与用户页"（地址空间复制）与"僵尸唤醒 + 回收"（退出与等待）；`init check memory pass.` 说明 `exit_mmap`、`put_pgdir`、`mm_destroy` 与四次 `kfree` 的路径没有遗留页。

**（3）终止一个 U 态忙等进程。** `spin` 测试中，子进程进入 `while(1);` 后不再发起系统调用。父进程三次 `yield` 后调用 `kill`，子进程在下一次时钟中断返回用户态前被转交 `do_exit(-E_KILLED)`，父进程随后 `waitpid` 成功。

```text
I am the child. spinning ...
I am the parent.  Killing the child...
kill returns 0
wait returns 0
spin may pass.
```

**（4）并发退出的回收边界。** `forktest` 连续 fork 出 32 个子进程，每个子进程打印序号后 `exit(0)`，父进程再逐个 `wait()`。这一用例把"多个子进程在父进程尚未被调度时先后进入僵尸态"的时序压到一起：第一个子进程退出后父进程已被唤醒但仍未运行（`state == PROC_RUNNABLE`），第二个子进程退出时若再调用一次 `wakeup_proc`，就会命中"不能唤醒 RUNNABLE 进程"的断言；同样地，父进程被唤醒后若不重置 `wait_state`，下一次进入等待时会被误判为仍在等待。实测 32 个子进程全部回收，进程链表中只剩 `initproc`。

```text
I am child 31
...
I am child 0
forktest pass.
all user-mode processes have quit.
init: free pages before 31583, after 31581.
init check memory pass.
```

空闲页差 2 页来自 kmalloc 的 SLOB arena：它把清空的页留在堆内而不归还页分配器，因此进程账本正确但页数不会完全复原。做法见 4.4.3 第（5）节：页数差异作为记录输出，账本断言照旧。

**（5）边界与错误分支。**

| 用例 | 预期 | 实测 |
| --- | --- | --- |
| 回收后再次 `waitpid(pid, ...)` | 失败（`-E_BAD_PROC`） | `assert(waitpid(pid, &code) != 0 && wait() != 0)` 通过 |
| 无子进程时 `wait()` | 失败（`-E_BAD_PROC`） | `init_main` 的等待循环以 `-E_BAD_PROC` 退出，`nr_process == 2`、`proc_list` 只剩 `initproc` |
| `do_wait(-1, NULL)` | `-E_BAD_PROC` | 内核用例 `[Test Process Control] PASS` |
| `do_kill(-1)` | `-E_INVAL` | 同上 |
| `kill` 一个已退出的子进程 | `-E_KILLED` | 通过 `PF_EXITING`/`PROC_ZOMBIE` 分支返回，不触发二次 `wakeup_proc` |

### 4.5 Challenge：Copy on Write

#### 4.5.1 模块功能描述

本模块将普通 fork 的用户物理页复制延迟到首次写入。父子进程分别持有独立的 `mm_struct`、VMA 和用户页表，fork 时将可写私有页映射为只读并共享物理页；任一进程写入时触发 Store/AMO Page Fault，内核复制页面并恢复写权限，另一进程继续使用原页面。原始只读页可以共享，但不获得写入授权。前述基础模块中的立即复制流程在本节扩展为 COW，进程创建、PID、调度及系统调用 ABI 沿用原实现。

```text
普通 fork：do_fork → copy_mm → dup_mmap → copy_range(share=true)
                                         ├─ 可写页：父子清 W、设 COW，共享物理页
                                         ├─ 只读页：保持权限，共享物理页
                                         └─ 映射空洞：保持未映射
首次写入：用户 store/AMO → page fault → exception_handler → cow_resolve_write
                                                   → 复制并替换当前映射
                                                   → 原 PC 重试写指令
```

`CLONE_VM` 继续共享整个 `mm`，同一地址空间的使用者能够观察彼此写入；普通 fork 的 COW 则保证不同地址空间之间的私有写入隔离。本实现同时处理内核向用户空间写回数据的路径，确保 `waitpid` 的退出码写入遵守相同的隔离规则。[物理页克隆](../code/kern/mm/pmm.c) · [COW 恢复与用户内存写回](../code/kern/mm/vmm.c)

#### 4.5.2 关键接口与设计

| 数据结构或接口 | 定义位置 | 本模块中的作用 |
| --- | --- | --- |
| `PTE_COW`、`PTE_W`、`PTE_ADDR` | [riscv.h](../code/libs/riscv.h)、[mmu.h](../code/kern/mm/mmu.h) | 使用未占用的 RSW bit8 定义 `PTE_COW=0x100`，表示页面原有的私有写授权。`PTE_ADDR` 屏蔽低十位，软件标记不影响物理地址提取 |
| `vma_struct.vm_flags`、`user_mem_check()` | [vmm.h](../code/kern/mm/vmm.h)、[vmm.c](../code/kern/mm/vmm.c) | `VM_WRITE` 保存逻辑写权限，范围检查同时拒绝栈保护页。COW 清除硬件 W 位后，VMA 的合法写语义仍然保留 |
| `copy_range()`、`dup_mmap()`、`copy_mm()` | [pmm.c](../code/kern/mm/pmm.c)、[vmm.c](../code/kern/mm/vmm.c)、[proc.c](../code/kern/process/proc.c) | 普通 fork 建立独立管理结构，再共享已映射的用户数据页；`CLONE_VM` 直接复用原 `mm` |
| `cow_resolve_write()`、`exception_handler()` | [vmm.c](../code/kern/mm/vmm.c)、[trap.c](../code/kern/trap/trap.c) | 根据故障地址验证 COW 授权，分配并安装私有副本；成功后从原故障指令继续执行 |
| `struct Page.ref`、`page_insert()`、`page_remove()` | [memlayout.h](../code/kern/mm/memlayout.h)、[pmm.c](../code/kern/mm/pmm.c) | 管理数据页的叶映射引用；新增映射增加引用，替换或解除映射减少引用，归零释放 |
| `copy_to_user()`、`do_wait()` | [vmm.c](../code/kern/mm/vmm.c)、[proc.c](../code/kern/process/proc.c) | 内核写回用户数据前完成权限检查和 COW 分离；退出码写回成功后才收割僵尸进程 |
| `tlb_invalidate()`、`fence.i` | [pmm.c](../code/kern/mm/pmm.c)、[vmm.c](../code/kern/mm/vmm.c) | PTE 改变后通过 `sfence.vma` 同步地址翻译；涉及可执行页时同步指令可见性 |

合法 COW 映射要求 `PTE_V/PTE_U/PTE_R` 均为 1、`PTE_W=0`、`PTE_COW=1`，且所属 VMA 具有 `VM_WRITE`。原始只读页的 `PTE_W` 和 `PTE_COW` 均为 0，不能通过写故障获得写权限。COW 状态保存在每个 PTE 中，Page、VMA、mm、PCB 和 Trap 帧的已有布局保持不变。

`mm_count` 记录共享同一个地址空间的使用者数量；用户数据页的 `Page.ref` 记录受管理的叶映射引用。多个 `CLONE_VM` 进程共用一个 PTE，因此只增加 `mm_count`；两个虚拟地址分别映射同一物理页时，则持有两份叶引用。两种计数不能互相替代。

#### 4.5.3 具体实现

**（1）`copy_range`：建立共享映射与父页写保护。** 原接口的 `share=true` 分支尚未实现，因此将该分支用于独立页表之间的私有 COW 克隆，保留 `share=false` 的立即复制能力。`dup_mmap()` 仍先通过 `mm_map()` 登记子 VMA，再检查源 PTE 的写授权是否与 VMA 一致，最后以 `share=true` 处理有效用户页。

```c
if (perm & PTE_W)
    perm = (perm & ~PTE_W) | PTE_COW;
ret = page_insert(to, source, start, perm);
if (ret != 0)
    return ret;
if (*src & PTE_W) {
    *src = (*src & ~PTE_W) | PTE_COW;
    tlb_invalidate(from, start);
}
```

先建立子映射，成功取得引用后再降低父 PTE 权限。整个克隆操作位于单核关中断且不调度的执行段，子进程尚未发布，父进程也尚未返回用户态；父页降权后立即刷新 TLB，保证原先缓存的可写翻译失效。

已有 COW 页再次 fork 时保留 COW 标记并增加子映射引用。原始只读页保持 R/X/U 权限，不设置 COW；只执行页也不额外增加读权限。不存在的源映射直接跳过，栈保护页保持为空。`share=false` 复制已有 COW 源时，新页已经独立，可恢复其写权限并清除 COW 标记。

**（2）页故障：验证授权、复制页面并重试。** `exception_handler()` 在原不可恢复故障分支之前，只对来自 U 态的 Store/AMO Page Fault 尝试恢复。`tf->badvaddr` 提供故障地址；`user_write_pte()` 检查 VMA 写权限、栈保护边界、PTE 状态、物理页范围和页描述符的有效引用。原始只读、未映射或不一致的 `W+COW` 状态均被拒绝。

```c
pte_t old = *pte;
struct Page *page = alloc_page();
if (page == NULL)
    return -E_NO_MEM;
memcpy(page2kva(page), page2kva(pte2page(old)), PGSIZE);
uint32_t perm = (old & (PTE_U | PTE_R | PTE_X)) |
                PTE_W | PTE_A | PTE_D;
int ret = page_insert(mm->pgdir, page, ROUNDDOWN(addr, PGSIZE), perm);
if (ret != 0)
    free_page(page);
else if (perm & PTE_X)
    asm volatile("fence.i" ::: "memory");
```

新页复制完成后才替换旧映射，恢复 W、设置 A/D 并清除 COW。恢复成功时保持 `tf->epc` 不变，异常返回后重新执行原 store 或 AMO。该路径不使用系统调用的 `epc += 4`，也无需修改 Trap 保存恢复汇编。恢复失败的用户故障继续 `do_exit(-E_FAULT)`，S 态故障保留原有 panic 行为。

本实现对单引用 COW 页也执行完整复制。`Page.ref` 还用于页表等不同对象，仅凭数值为 1 推断独占会增加证明负担；统一复制使共享页与单引用页使用相同的提交和失败规则，代价是单引用写入仍可能因分配失败而退出。

**（3）`copy_to_user` 与 `do_wait`：处理内核写用户页。** 原 `do_wait()` 直接向 `code_store` 写退出码。用户页进入 COW 后，这次 S 态写入可能触发内核页故障；经物理直映写旧页又会绕过用户 PTE 的写保护。因此将结果写回统一交给 `copy_to_user()`。

写回过程先校验整个地址范围的 VMA 与每个实际 PTE，再完成所有必要的 COW 分离，最后重新取得当前 PTE 指向的物理页，逐页复制数据。这样不会沿分离前保存的旧物理页指针写入。若第二页分离时内存不足，已经分离的第一页可以保留，但用户内容尚未修改。`user_mem_check()` 继续检查逻辑权限，避免把合法 COW 参数误判为不可写。

```c
if (code_store != NULL) {
    int code = proc->exit_code;
    if (!copy_to_user(current->mm, code_store, &code, sizeof(code)))
        return -E_INVAL;
}
```

上述步骤成功后，`do_wait()` 才摘除进程链接并释放内核栈和 PCB；失败时保留僵尸，允许父进程重试。可信内核调用的 `mm=NULL` 分支继续按原内核地址检查规则工作。

**（4）引用计数、失败回滚与同步。** `page_insert()` 已负责新叶引用增加和被替换旧页的引用减少，COW 路径不重复手动计数。`page_remove()` 先清除 PTE、同步 TLB，再减少引用，引用归零时释放物理页。`exit_mmap()`、`do_exit()` 和 `do_execve()` 的既有机制能够处理共享数据页，保持原实现。

| 失败位置 | 资源处理与父进程状态 |
| --- | --- |
| COW 新数据页分配失败 | 原 PTE、内容和引用均保持有效；用户故障由原退出路径结束，copyout 返回失败 |
| 新页插入失败 | 仅释放尚未取得映射引用的新页，旧映射保留 |
| fork 部分子映射成功后失败 | `copy_mm` 销毁子 mm，逐项撤销子叶引用并回收页表和 VMA；父已降权页面保留合法 COW |
| copyout 部分页面分离后失败 | 保留内容不变的已分离页，尚未写用户数据；wait 不收割僵尸 |
| 一个共享进程退出或 exec | 解除其地址空间持有的映射，其他地址空间继续使用原页；最后一个叶引用解除后释放 |

父页表的失败恢复采用语义回滚：页面内容和逻辑写权限保持有效，已设置的 COW 标记允许后续写入恢复。不能把父进程所有 COW 页统一改回可写，因为部分页面在本次 fork 前就已与其他后代共享。

恢复和写回辅助函数在单核关中断、不调度的段内完成检查与提交。它们不新增可能调用 `schedule()` 的 `mm_lock` 等待，以免 `do_wait()` 持有的僵尸指针跨调度失效；普通 fork 保留原有父 mm 锁。该设计依赖当前分配器不阻塞，未来引入多核或内核抢占时需要重新检查同步约束。

**（5）COW 状态转换。** 下表中的引用数针对受管理的用户数据页叶映射，C 表示 `PTE_COW`。

| 页面状态 | PTE 与引用 | 触发事件 | 转换结果 |
| --- | --- | --- | --- |
| 独占可写 | W=1、C=0，通常 ref=1 | 普通 fork | 父子同 PA，双方 W=0、C=1，ref 增加 1 |
| 共享 COW | W=0、C=1、ref>1 | 合法首次写入 | 写者新 PA、W=1、C=0、新 ref=1；旧页 ref 减少 1 |
| 单引用 COW | W=0、C=1、ref=1 | 合法首次写入 | 完整复制为私有可写页，旧页 ref 降为 0 并释放 |
| 复制后私有可写 | W=1、C=0、ref=1 | 后续写入 | 直接写当前页，不重复复制 |
| 原始只读 | W=0、C=0 | fork / 写入 | fork 共享并增加引用；写入按非法访问退出 |
| 已有 COW | W=0、C=1 | 再次 fork | 共享原页并保持写保护，ref 增加 1 |
| 未映射 | 无有效用户叶 | fork | 保持映射空洞 |
| 解除映射 | 原有效叶 | exit / exec / unmap | 清除当前叶，ref 减少 1，归零后释放 |
| 错误状态 | W+C 同时置位、缺权限或非法地址 | 故障恢复 | 拒绝扩权；U 态退出，S 态 panic |
| 分离失败 | 原 COW 映射有效 | 分配失败 | 提交前 PTE、引用和内容不变 |

#### 4.5.4 Spec 与 Prompt

本模块以“共享时不可直接写、写入后快照隔离、引用随映射守恒”为验收依据。开发提示词沿用前述四区块结构，将普通私有复制、共享 mm、原始只读映射及失败路径分别约束。

| 提示词部分 | 设计要求与实现对应 |
| --- | --- |
| `[PROMPT]` | 在现有 Lab5 上局部实现可运行 COW，保留既有基础修复、ABI、调度语义和数据结构布局；不重构内存或进程框架 |
| `[RELY]` | 先核对 VMA 权限、PTE 软件位、`page_insert/page_remove` 的引用副作用、Trap 保存字段及 exit/exec 回收契约 |
| `[GUARANTEE]` | 普通 fork 建立独立管理结构和共享用户页；合法写故障恢复；CLONE_VM 保留共享 mm；内核写回遵守 COW；测试包含物理页与引用证据 |
| `[SPECIFICATION]` | 分别规定原可写、原只读、已有 COW、空洞、部分失败、单引用、内核写回、退出/exec 及资源不足的行为 |

**Pre-Condition：** 当前进程具有合法用户地址空间，子进程正建立独立页表；物理页分配、页表映射、VMA 检查、引用计数和 Trap 返回路径可用。页故障帧包含原因、地址、PC 和陷入前特权级。

**Post-Condition：** 普通 fork 的可写私有页以只读 COW 状态共享，原只读权限保持；合法首次写入后仅当前地址空间获得私有可写页，并从原故障指令继续。引用计数与映射关系一致，失败不产生悬空映射，exit/exec 可沿原路径释放共享页引用。

**Cases：** 核对父子先后写入、多代 fork、单引用 COW 的完整复制、只执行页共享及空洞保留；拒绝原只读页、内核地址和非法 PTE 的写授权；检查分配失败与部分克隆回滚、跨页结果写回、wait 失败后重试，以及 CLONE_VM 的引用和写入可见性。Dirty COW 部分区分受控页面身份模型与 Linux 漏洞真实复现。

#### 4.5.5 实现及验证过程

**提交材料与复现（2026-12-06补充）。** COW实现代码位于现有 `code/kern/mm`、`code/kern/process/proc.c`、`code/kern/trap/trap.c` 和 `code/libs/riscv.h`。配套的 [独立设计报告](cow_design.md) 汇总接口、权限模型、状态转换、引用计数及失败处理；[测试用例与说明](../code/tests/cow/README.md) 包含用户测试、内核物理页检查、失败注入和隔离运行器。以上材料随Lab5源码和报告一并提交，测试无需加入正常用户程序目录或修改原评分入口。

在项目根目录运行：

```sh
python3 code/tests/cow/run.py --regression
```

运行器在新建临时副本中接入测试并自动构建。本次从该提交路径实际执行，两项专项、一次预期S态panic检查及12项原用户程序回归，共15组均符合预期，结果与串口记录见 [本次测试记录](../code/tests/cow/results/revalidation-2026-12-06/results.json)。2026-12-02的原版130/130评分以 [历史日志](../code/tests/cow/results/historical-grade-2026-12-02.log) 单独保留，本次材料补充未重新执行原版评分。下文保留原实现阶段的设计与测试过程。

**（1）复核依赖与构建。** 实现前核对 `page_insert/page_remove` 已自动维护叶引用，确认 exit 和 exec 的清理流程能够减少共享引用；需要适配的是内核用户内存写回。完成修改后，在临时源码副本交叉编译内核和全部用户程序，原评分器、用户用例和构建规则保持原样。以下为实现阶段实际使用的构建与启动命令，测试记录日期为 2026-12-02。

```sh
make -j4 -C /tmp/lab5-cow-qqyr71a8/after
# 在专项测试临时副本中选择用户程序
make -j4 build-cowtest
make -j4 build-cowexec
# 每次构建对应程序后，以以下参数分别启动
/opt/qemu-4.1.1/bin/qemu-system-riscv64 -machine virt -nographic \
  -bios default -device loader,file=bin/ucore.img,addr=0x80200000
```

专项程序把目标数组按 4096 字节对齐，父进程先写入 7，fork 后子进程先检查共享映射，再写入 99；父进程等待后校验原值仍为 7。内核观测同时读取父子页表和 Page 描述符，以区分 COW 与立即复制。分配失败注入、物理页观测和测试版页表查询回调仅加入临时副本，生产内核没有这些测试分支。

**（2）物理共享、页面分离与状态转换。** 对专用目标页的实际串口记录如下。PTE 中 `0x100` 为 COW，`0x004` 为 W；物理地址随内核映像布局变化，测试判断共享、分离、权限和引用关系。

```text
COW physical phase=1 pid=3 pa=804ed000 pte=2013b5d3 ref=2
COW physical phase=2 pid=3 pa=805fa000 pte=2017e8d7 ref=1
COW physical phase=3 pid=2 pa=804ed000 pte=2013b5d3 ref=1
COW physical phase=4 pid=2 pa=804ef000 pte=2013bcd7 ref=1
COW physical phase=7 pid=6 pa=805f7000 pte=2017ddd3 ref=3
COW physical checks PASS
```

phase1 的内核断言确认父子 mm 与根页表不同、目标 PA 相同、双方 COW=1/W=0 且 ref=2；phase2 确认子页变为新 PA、W=1/COW=0、ref=1，父页仍保存 7。子退出后，phase3 的父页是单引用 COW；phase4 写入后 PA 改变，验证了统一完整复制策略。phase7 检查三代进程同时共享一个目标页，引用数为 3。

| 测试输入 | 检查方法与实际结果 |
| --- | --- |
| fork 后目标页暂不写入 | 内核检查同 PA、双方写保护和 ref=2，通过 |
| 子先写、父先写、父子均写 | 子写 99、父写 11、另一快照保留原值；对应 PTE/PA 分离，通过 |
| 父 fork 前预热可写 TLB，fork 后立即写 | 子仍保留原值，父建立私有页，验证父降权同步，通过 |
| 三代 fork 与单引用页写入 | 分别检查 ref=3 和单引用写后 PA 变化，通过 |
| 子执行 `amoadd.w` | 子取得原值 5 并写成 8，父仍为 5，通过 |
| 只执行页与已有 COW 源 | 前者共享且无 R/W/COW，后者立即复制得到独立可写页，通过 |

**（3）失败路径、内核写回与资源回收。** 临时分配器通过分配预算控制真实 `alloc_pages` 失败，不依靠伪造错误返回后的打印判断。

| 测试条件 | 实际观察结果 |
| --- | --- |
| 跨 2 MiB 边界建立子映射，第二张目标表分配失败 | 首叶共享后正确销毁子 mm，子引用撤销，父保留合法 COW，通过 |
| COW 新页分配失败 | 返回前原 PTE、引用、内容和空闲页保持；U 态故障由父 wait 收到 `-E_FAULT`，通过 |
| 真实 `do_fork` 使用 0/1/2/3 四档分配预算 | 均返回 `-E_NO_MEM`，无子发布，引用与空闲页恢复，通过 |
| 4 字节退出码从页尾跨两页写回 | 两张 COW 页分别分离，写回 `0x12345678`，通过 |
| copyout 第二页分离时 OOM | 用户内容尚未写入；恢复分配后重试成功，通过 |
| wait 写回时 OOM | 返回 `-E_INVAL`，同一僵尸仍可查找；重试写回 55 后正常收割，通过 |
| 同一物理页建立两个虚拟映射并依次解除 | 两个叶映射计两份引用，最后解除后释放，通过 |
| SLOB 预热后创建并销毁测试地址空间 | 空闲页恢复至 31517，核对该组映射和页表资源释放，通过 |

```text
COW partial fork rollback PASS
COW copyout cross-page OOM/hole PASS
COW references/final release PASS free=31517
COW wait OOM retains zombie/retry PASS
COW do_fork allocation failures PASS stages=4
COW user fault OOM preserves mapping PASS epc=800b9a
```

**（4）进程生命周期、异常拒绝与原版回归。** 专项程序完成 16 轮 `fork → write → yield → exit → wait`，并检查 kill、CLONE_VM 共享及父子分别 exec。CLONE_VM 用独立内核栈的工作线程验证：mm_count 增加而叶引用不增加，写入 88 可被同 mm 使用者观察，线程退出后原地址空间仍有效。exec 用内存中的 hello ELF 替换父、子映像，输出分别保持 PID 2 和 PID 3；坏 ELF 返回后原程序继续执行。

用户向文本页、地址 0、内核地址和栈保护页写入均以 `-E_FAULT` 退出。专项用户程序共记录 5 次不可恢复 Trap，包含上述 4 次非法写和 1 次注入 OOM；合法 COW 恢复不进入致命打印。独立的内核故障用例记录 `status=0x46100`、`cause=0xf`，一次 Trap 后进入 `unhandled kernel page fault`；8 秒超时用于停止 monitor，返回 124 符合该用例预期。

| 回归组 | 实际结果 |
| --- | --- |
| 12 项重点用户程序 | exit、hello、forktest、forktree、waitkill、yield、pgdir、faultread、faultreadkernel、testbss、badarg、spin 均构建成功、退出 0 并完成回收；三个非法访问程序各一次 Trap |
| 原版 Lab5 自动评分 | badsegment、divzero、softint、faultread、faultreadkernel、hello、testbss、pgdir、yield、badarg、exit、spin、forktest，13 项 result/output 均 OK，总分 130/130 |

原版评分在另一份临时源码副本中使用原注入器和评分脚本执行：

```sh
cd /tmp/lab5-cow-qqyr71a8/score-approved
python3 tools/inject.py /tmp/lab5-cow-qqyr71a8/score-approved
QEMU=/opt/qemu-4.1.1/bin/qemu-system-riscv64 timeout 240s sh tools/grade.sh
```

首次受限环境运行因 QEMU/GDB 无法创建 TCP 套接字产生 `no $qemu_out`，未取得有效功能评分；在允许监听本机端口的环境重跑后，脚本退出 0 并得到以下结果。评分判据保持原样。

```text
COW exec child before pid=3
I am process 3.
hello pass.
COW exec parent isolation PASS pid=2
I am process 2.
hello pass.
COW user lifecycle PASS
Total Score: 130/130
```

上述 exec、专项完成标记与评分行分别来自对应测试运行，并非同一次启动的连续输出。

**（5）Dirty COW 分析与受控模型。** [Dirty COW 项目说明](https://dirtycow.ninja/) 将 CVE-2016-5195 描述为 Linux 私有只读映射 COW 处理中的竞争。相关修复保留写入意图，并重新验证先前 COW 操作与当前 PTE 状态的对应关系，可参见包含上游提交原文的 [修复记录](https://lists.xenproject.org/archives/html/xen-devel/2016-10/msg01969.html)。

本内核具备匿名用户页、fork 和内核直映访问，但缺少文件页缓存、私有文件 mmap、madvise 丢弃重取、get_user_pages 固定/强制写重试及 `/proc/self/mem`，不具备等价复现 Linux 漏洞的条件。实验在隔离内核中构造两个真实 mm：共享目标页后保存旧页直映指针，执行 COW 分离，再故意通过旧指针写入，断言另一快照被污染；随后通过正确的 `copy_to_user()` 写当前映射，断言另一快照不变。实际输出为：

```text
COW controlled stale-identity model PASS (not Linux CVE reproduction)
```

该模型验证了页面身份与最终写入对象必须一致，属于受控状态变化实验。生产实现以不调度的临界段和写前重新取得 PTE 保证这一约束。实验未执行宿主提权程序。

本模块已完成当前单核、4 KiB 匿名私有页的 COW 与回归验证。单引用原地恢复优化未启用；多核、swap、文件映射、全部分配点的穷举失败和长期压力未验证。后续若引入内核抢占或阻塞式分配，需要重新检查页面身份、引用和 TLB 同步，不应直接沿用当前单核条件。

---

### 4.6 Challenge 2：用户程序预加载机制分析

#### 4.6.1 用户程序预加载时机

本实验中，用户程序经历“构建时内嵌、启动时进入物理内存、exec 时建立用户映像”三个环节。题目所说的预先加载，指用户 ELF 文件的字节已经随内核镜像进入客户机物理内存；用户程序实际使用的页表、代码页、数据页和用户栈随后由内核装载器建立。

**（1）生成独立用户 ELF。** [Makefile](../code/Makefile) 通过 `USRCDIR=user` 收集用户程序，`ULIBDIR=user/libs` 收集用户库；[function.mk](../code/tools/function.mk) 中的 `cc_template` 将 C 和汇编源文件交叉编译为目标文件。每个 `user/*.c` 分别与用户启动代码、用户库及选定的公共库链接，生成 `obj/__user_<程序名>.out`。例如 `user/exit.c` 对应 `obj/__user_exit.out`。`UOBJS` 显式排除 SBI 和内核 readline，用户程序通过系统调用使用内核服务。

用户 ELF 的关键链接规则为：

```make
$(LD) $(LDFLAGS) -T tools/user.ld -o $@ $(UOBJS) $(1)
```

该行位于 `uprog_ld` 模板，`$(1)` 在模板展开后是当前用户程序的目标文件。[user.ld](../code/tools/user.ld) 指定 RISC-V 架构、入口符号及用户虚拟链接位置：

```ld
OUTPUT_ARCH(riscv)
ENTRY(_start)
SECTIONS {
    . = 0x800020;
    /* 后续依次布置 .text、.rodata、按页对齐的 .data 和 .bss */
}
```

`0x00800020` 是本用户链接脚本的起始虚拟地址，不能解释为 QEMU 放置内核镜像的物理地址。实际装载位置与入口还由所生成 ELF 的程序头和 `e_entry` 给出。用户入口 `_start` 定义在 [initcode.S](../code/user/libs/initcode.S)，调用 `umain`，后者调用用户 `main` 并以其返回值执行 exit。

**（2）将完整 ELF 作为内核数据链接。** 用户 ELF 被加入 `USER_BINS`，参与下列内核构建规则：

```make
$(kernel): $(KOBJS) $(USER_BINS)
    $(LD) $(LDFLAGS) -T tools/kernel.ld -o $@ $(KOBJS) \
        --format=binary $(USER_BINS) --format=default

$(UCOREIMG): $(kernel)
    $(OBJCOPY) $(kernel) --strip-all -O binary $@
```

`--format=binary` 使链接器把每个用户 `.out` 的完整文件内容视作数据输入，保留其内部 ELF 头、程序头和段的文件数据，而非将用户目标代码直接作为内核函数链接。输入数据进入内核 `.data`，由 [kernel.ld](../code/tools/kernel.ld) 在内核高地址布局中安排位置。对 `obj/__user_exit.out`，链接器生成：

```text
_binary_obj___user_exit_out_start
_binary_obj___user_exit_out_end
_binary_obj___user_exit_out_size
```

`start/end` 标识内嵌数据块的边界，`size` 是表示字节数的绝对符号。文件名中的目录分隔符和点转换为下划线，形成当前宏使用的符号名。外层 `objcopy` 将 `bin/kernel` 转为原始镜像 `bin/ucore.img`；内嵌 ELF 此时已是普通数据，因此其文件字节也保留在镜像中。构建阶段完成的是主机磁盘上的镜像组织，尚未在客户机中创建进程。

**（3）QEMU 将内核及其内嵌 ELF 放入物理内存。** 当前 Makefile 的实际启动参数是：

```sh
qemu-system-riscv64 -machine virt -nographic -bios default \
  -device loader,file=bin/ucore.img,addr=0x80200000
```

这里的装入操作由 QEMU 通用 loader 设备完成：将原始 `ucore.img` 从客户机物理地址 `0x80200000` 开始放入内存。内嵌用户 ELF 随同这个镜像进入内存，没有额外的用户 ELF 启动参数。该行为可对应到 [QEMU 4.1.1 generic-loader.c](https://raw.githubusercontent.com/qemu/qemu/v4.1.1/hw/core/generic-loader.c) 的原始镜像加载路径。`-bios default` 在本实验的 RISC-V virt 启动路径中使用 OpenSBI 固件，承担固件初始化及后续控制转交；镜像文件向 RAM 的放置由 QEMU 完成。[QEMU 4.1.1 virt.c](https://raw.githubusercontent.com/qemu/qemu/v4.1.1/hw/riscv/virt.c)

该 loader 参数未指定 `cpu-num`，其作用是装入文件，不据此直接设置用户程序 PC。此时用户 ELF 是内核镜像内的一段数据，对应的用户进程尚未创建，用户段和用户栈也未映射。内核随后执行启动与初始化，才进入进程创建流程。

#### 4.6.2 用户程序装载流程

本节关注内存中 ELF 的来源与使用时机；ELF 合法性、段边界、权限和 BSS 的详细实现见 4.2.3。

**（1）由内核线程选择和定位 ELF。** [proc.c](../code/kern/process/proc.c) 中，`proc_init()` 建立 idle，并创建执行 `init_main` 的 init 内核线程；`init_main()` 再创建执行 `user_main` 的子内核线程。首次用户程序装载由 `user_main` 发起：

```c
static int user_main(void *arg)
{
#ifdef TEST
    return KERNEL_EXECVE2(TEST, TESTSTART, TESTSIZE);
#else
    return KERNEL_EXECVE(exit);
#endif
}
```

默认执行 `exit`。`make build-hello` 等目标通过 `-DTEST`、`-DTESTSTART`、`-DTESTSIZE` 在构建时选定其他程序，`TESTSTART/TESTSIZE` 指向相应的内嵌符号。因此，这里的程序选择依据是构建参数和链接符号。

```c
#define KERNEL_EXECVE(x) ({                                    \
    extern unsigned char _binary_obj___user_##x##_out_start[], \
        _binary_obj___user_##x##_out_size[];                   \
    __KERNEL_EXECVE(#x, _binary_obj___user_##x##_out_start,    \
                    _binary_obj___user_##x##_out_size);        \
})
```

`KERNEL_EXECVE2` 接受构建参数指定的起点和大小符号，最终同样进入 `__KERNEL_EXECVE`。该宏把大小符号转换成 `size_t` 数值，再调用 `kernel_execve(name, binary, size)`；没有把 `_size` 当成内存中的长度变量解引用。`name` 用于进程名称，`binary/size` 给出已经驻留内存的 ELF 缓冲区，不进行文件路径查找。

**（2）从内核中的源文件字节建立用户页。** 调用链为：

```text
proc_init → init_main → user_main
    → KERNEL_EXECVE / KERNEL_EXECVE2
    → kernel_execve → do_execve → load_icode
    → map_elf_segment → alloc_exec_page → pgdir_alloc_page
```

首次装载前 `current->mm` 为空，线程沿用启动页表；ELF 缓冲区通过内核地址访问。`do_execve()` 将源地址空间信息、ELF 地址和长度传给 `load_icode()`。后者读取 ELF64 文件头和程序头，创建新 `mm`，由 `setup_pgdir()` 分配独立根页表并继承内核映射，然后按 `PT_LOAD` 的 `p_va/p_memsz` 建立 VMA。

每个用户段需要的物理页在这一步由 `alloc_exec_page()` 分配并清零，再通过页表映射到目标用户虚拟地址。装载器只复制文件数据与该页的交集；核心调用为：

```c
read_exec_data(source_mm,
    (unsigned char *)page2kva(page) + PGOFF(copy_start),
    binary + ph->p_offset + (copy_start - ph->p_va),
    copy_end - copy_start);
```

因此，源 ELF 字节先保存在内核镜像的数据区，目标代码页和数据页则是运行时新分配的用户页；本装载器通过复制建立用户映像。`p_memsz` 超过 `p_filesz` 的区域依靠新页预先清零形成 BSS，用户 BSS 的全部零字节无需存放在内嵌 ELF 的文件数据中。

用户栈也在装载期间建立：登记 256 页栈 VMA，最低一页作为保护页保持未映射，其余 255 页立即分配。当前 exec 对程序段和非保护栈页采用立即分配方式。4.5 的 COW 优化作用于后续 fork 复制，并未把首次 exec 改成需求分页。

**（3）安装地址空间并进入用户态。** `load_icode()` 设置新 Trap 帧的 `epc=elf.e_entry`、`sp=USTACKTOP`，清除 `SSTATUS_SPP` 以返回 U 态。新映像完整建立后，`do_execve()` 更新当前进程的 `mm/pgdir` 与 Trap 帧，写入 Sv39 `satp`，执行 TLB 和指令同步。首次启动的 `kernel_execve()` 随后沿以下路径恢复现场：

```text
forkrets(current->tf) → __trapret → sret
    → ELF e_entry 对应的 _start → umain → main
```

真正开始执行用户程序的时刻是 `sret` 返回 U 态、从用户 ELF 入口取指时。执行新映像的是原 `user_main` 所在线程转换而来的进程，其 PID 与内核栈沿用原对象；exec 安装新程序映像本身不再创建一个额外进程。

#### 4.6.3 与常见操作系统的区别

以下以具备 MMU、文件系统和需求分页的常见 Linux 系统为主要对照。Linux 的 `execve` 通过路径定位可执行对象并替换当前进程映像；ELF 装载器可以为程序段建立文件支持的虚拟映射，并根据 `PT_INTERP` 处理动态解释器。依据 [execve(2)](https://man7.org/linux/man-pages/man2/execve.2.html) 与 [Linux v6.12 ELF 装载器](https://raw.githubusercontent.com/torvalds/linux/v6.12/fs/binfmt_elf.c)。

| 对比项目 | 当前 Lab5 ucore | 常见 Linux 等系统中的典型方式 |
| --- | --- | --- |
| 可执行文件来源 | 用户源码先生成 ELF，再作为数据参与内核镜像链接 | 独立编译、安装的可执行文件，通过文件系统等执行接口获取 |
| 用户程序存储位置 | 主机上存在独立 ELF；客户机启动后，源 ELF 数据驻留内核镜像区域 | 程序通常保存于文件系统，文件可位于块设备、网络或内存文件系统 |
| 程序何时进入内存 | 源 ELF 随内核启动镜像预先进入 RAM；exec 时再复制为用户页 | exec 读取必要元数据并建立映像；程序页可在访问时调入，也可能已在缓存中 |
| 可执行文件定位 | `_binary_*_start/_size` 链接符号及构建参数 | 路径、文件描述符等执行接口与文件对象 |
| 程序映像创建 | `kernel_execve/do_execve` 读取内存 ELF，由 `load_icode` 建立新 mm | exec 类接口替换当前进程映像，内核装载器和必要的动态链接器协作 |
| 虚拟地址空间建立 | 使用当前固定链接布局，按段登记 VMA 并建立用户页表映射 | 建立文件支持和匿名区域，可按可执行文件类型及系统策略使用地址随机化 |
| 代码段与数据段装入 | 分配目标页并复制 `PT_LOAD` 文件数据，剩余内存范围清零 | 文件支持映射结合按需缺页、页缓存及匿名零填充；私有修改可使用 COW |
| 按需装入 | 首次 exec 立即分配程序段和非保护栈页；fork COW 延迟复制 | 通常支持按需调页，也可按策略预读、预取或预先驻留 |
| 文件系统依赖 | 首次装载直接使用内核中的 ELF 缓冲区，加载链不依赖文件系统接口 | 常规可执行文件加载依赖文件系统及其文件访问机制 |
| 动态链接 | 当前装载器拒绝 `PT_INTERP`，用户库在构建时链接 | 可支持动态解释器、共享库及静态链接程序 |
| 主要设计目的 | 集中验证用户进程、ELF、地址空间、Trap 和系统调用 | 支持独立程序部署、资源利用、保护隔离及多程序运行 |

Linux 的虚拟内存允许只让当前需要的页面驻留物理内存；普通文件映射通常通过页缓存访问，合适的只读文件页可被多个映射复用。由此，建立进程虚拟映像与所有程序页已经驻留物理内存也有明确区别。[Linux 虚拟内存概念](https://docs.kernel.org/admin-guide/mm/concepts.html) · [Linux 页缓存](https://docs.kernel.org/mm/page_cache.html)

具体策略取决于系统、配置和文件类型。例如程序数据可能来自已命中的页缓存，系统可能进行预读，内存文件系统的文件也已位于内存中。不能把常见系统概括成每次 exec 都从磁盘读取整个 ELF，也不能要求所有段在第一条用户指令执行前全部装入物理内存。

#### 4.6.4 采用该方式的原因

**（1）使装载入口与当前实验功能相匹配。** 当前 Lab5 的实际 exec 接口接收 `name/len/binary/size`，装载器已经具备从内存 ELF 建立用户映像的能力。内嵌方式提供确定的起点和长度，让该流程可以在文件系统加载路径完善之前独立工作。

**（2）集中验证进程和特权级转换。** 已驻留的 ELF 缓冲区使实验可以依次验证 VMA 权限、物理页分配、BSS、栈、Trap 帧、页表切换和系统调用。对应模块的错误能够从这些已实现环节定位，无需同时处理文件打开、目录查找和存储设备访问。

**（3）支持固定、可重复的程序选择。** `KERNEL_EXECVE(exit)` 给出默认用户程序，`build-<程序名>` 在构建时选择专项用例。用户 ELF 与匹配的内核代码一起生成镜像，适合按用例重复启动和检查进程生命周期。

**（4）体现教学内核的取舍。** 当前方式需要把待用程序纳入内核构建，修改程序通常伴随重新生成镜像，并且启动时就为内嵌文件字节占用物理内存。完整系统通过独立文件、文件映射和需求分页提高部署灵活性与内存利用率。本实验选择较短的装载链，保留“解析 ELF—建立用户映像—返回用户态”的核心过程，后续再逐步扩展存储和虚拟内存能力。

#### 4.6.5 实验分析与结论

**（1）本轮实际检查。** 本轮执行源码分析和临时副本构建，未启动 QEMU、未执行 GDB，也未重新运行用户程序或评分。将当前 `code/` 复制到 `/tmp/lab5-challenge2-2ijx1e6f/code`，排除原 `obj/bin`，在副本中实际执行：

```sh
make -j4
riscv64-unknown-elf-readelf -h -l obj/__user_exit.out
riscv64-unknown-elf-nm -n bin/kernel
riscv64-unknown-elf-readelf -S bin/kernel
```

构建成功。`readelf` 确认 exit 为 ELF64、小端、RISC-V 的 EXEC 文件，入口为 `0x800020`；两个 `PT_LOAD` 分别从虚拟地址 `0x800020` 和 `0x801000` 开始。`nm` 中对应符号为：

```text
000000000000bfa8 A _binary_obj___user_exit_out_size
ffffffffc022e090 D _binary_obj___user_exit_out_start
ffffffffc023a038 D _binary_obj___user_exit_out_end
```

该 ELF 文件长度为 49064 字节，等于 `end-start` 和 `_size`。本轮还按内核链接基址 `0xffffffffc0200000` 计算内嵌数据在原始镜像中的偏移，对比 `ucore.img` 对应字节与各用户 ELF 文件：15 个用户 ELF 均逐字节相同。exit 的镜像偏移为 `0x2e090`，由当前 loader 参数可推得它在客户机中的源文件存放物理地址为 `0x8022e090`；这是构建产物和加载规则推导的地址，并非 GDB 运行时读数。符号地址随构建布局变化，结论依赖字节和边界关系，而非固定偏移。

这些检查说明，默认选择 exit 执行与镜像中保留哪些 ELF 是两个问题。本次默认构建保留了 15 份用户 ELF 数据，运行时 `user_main` 只选定其中一份建立用户映像。外层镜像转为 raw 后，其内嵌 ELF 字节仍完整存在。

**（2）各阶段的职责。**

| 时刻 | 已完成的工作 | 当前用户程序状态 |
| --- | --- | --- |
| 主机编译与链接 | 生成独立用户 ELF，将文件数据并入内核并生成 `ucore.img` | 程序作为镜像内容保存在主机文件中 |
| QEMU 初始化及装入镜像 | loader 将 `ucore.img` 放到客户机物理地址 `0x80200000` | 源 ELF 字节已在 RAM；尚无该程序的用户 mm 和用户映射 |
| 内核调度至 user_main 并执行 exec | 通过符号取得 ELF，分配用户页、复制段、建立栈并安装 Trap 帧与页表 | 新用户映像已建立，等待异常返回进入 U 态 |
| `sret` 返回用户态 | 恢复用户 PC、SP 和特权状态 | 从 `e_entry` 开始实际执行用户程序 |

因此，本实验的**源 ELF 在 QEMU 装入内核镜像时已预先进入物理内存，用户程序运行所需的映像则在 `load_icode` 执行期间建立，用户指令在 `sret` 返回 U 态后开始执行**。内嵌解决程序来源和定位，装载器完成映像创建与权限隔离，Trap 返回完成执行权转换。常见 Linux 将程序来源交给文件系统，并可通过文件支持映射与按需调页组织物理驻留；两者的差异来自当前实验功能范围与完整系统资源管理目标的不同。

---

### 4.7 分支任务：双重 GDB 调试系统调用及返回

本项为基础验收之后实际完成的调试，目标是原 `exit` 用户程序自然发起的第一次 `putc('I')`。前述阶段关于尚未执行 GDB 的记录保留其历史含义。本轮完成一次完整往返，再从新 QEMU 进程重复两次；内核、用户程序、系统调用 ABI、Trap 汇编和原评分器均保持原样。

#### 4.7.1 调试环境与三个终端

常规 `/opt/qemu-4.1.1/bin/qemu-system-riscv64` 为 stripped，无法直接满足宿主源码级调试。检查本机后，复用已有的 `/home/ice_cold_007/lab2-pagewalk-411/build-qemu-411/riscv64-softmmu/qemu-system-riscv64`，它同为 4.1.1，含完整调试信息，对应源码根为 `/home/ice_cold_007/lab2-pagewalk-411/src/qemu-4.1.1`。该构建保存了 `-O0 -g3 -fno-omit-frame-pointer` 配置，本轮未重新构建 QEMU。

| 终端 | 程序与作用 |
| --- | --- |
| A | 带符号 QEMU 4.1.1，显示串口并运行客户机 |
| B | `riscv64-unknown-elf-gdb` 10.1，查看 uCore、用户代码及 Guest 寄存器 |
| C | 宿主 `/usr/bin/gdb` 15.1，附加 QEMU，查看运行时函数、调用栈及 `CPURISCVState` |

环境按 `source ~/.bashrc`、`source ~/OS/project/env.sh` 顺序加载，运行于 WSL2。客户机在全新临时副本中用原目标 `make -j4 build-exit` 构建。Makefile 的 `debug` 目标已有 `-s -S`，`gdb` 目标只加载 `bin/kernel` 并连接 localhost:1234；本次沿用其参数，另行加载用户 ELF 符号并使用带宿主符号的 QEMU。实际启动参数为：

```sh
/home/ice_cold_007/lab2-pagewalk-411/build-qemu-411/riscv64-softmmu/qemu-system-riscv64 \
  -machine virt -nographic -bios default \
  -device loader,file=bin/ucore.img,addr=0x80200000 -s -S
```

当前 `ptrace_scope=1`，启动器仅对即将执行上述命令的 QEMU 进程设置 `PR_SET_PTRACER`，使另一个同用户 GDB 能够附加；未修改系统 sysctl。工具沙箱内 TCP 与 ptrace 分别报 `Operation not permitted`，获准在沙箱外运行后完成调试。

B 加载符号的实际命令为：

```gdb
file /tmp/lab5-gdb-demo-repeat/code/bin/kernel
add-symbol-file /tmp/lab5-gdb-demo-repeat/code/obj/__user_exit.out
set architecture riscv:rv64
target remote 127.0.0.1:1234
```

用户 ELF 自带链接地址，因此 `add-symbol-file` 无需指定历史地址。准备脚本通过本次 `objdump -d`，分别查找 `sys_putc` 中唯一的 ecall 和 `__trapret` 中唯一的 sret，生成断点命令。本轮得到 0x800136 与 0xffffffffc0200e32。

#### 4.7.2 ecall 前的用户现场

B 在 ecall 使用硬件断点，命中后删除该断点，避免下一次输出字符重复停住。

```text
=> 0x800136 <sys_putc+12>: ecall
pc  0x800136
a0  0x1e  30
a1  0x49  73
sp  0x7ffffee0
```

`a0=30` 对应 SYS_putc，`a1=73` 对应字符 `I`。其余参数寄存器按当前封装补零。此时 C 读取 QEMU 的模拟 CPU 状态为 `priv=0`、`pc=0x800136`、`mstatus=0x40002`，确认指令来自 U 态。B 的 `$pc` 是 Guest RISC-V 地址，C 的 `$pc` 是宿主 x86-64 地址；C 应通过 `env->pc` 与 `env->priv` 查看模拟处理器的现场。

在 C 设置一次性运行时断点，再让 B 执行一条 `si`：

```gdb
# 宿主 GDB
 tbreak riscv_cpu_do_interrupt if cs->exception_index == 8
 tbreak helper_raise_exception if exception == 8 && env->priv == 0
 continue
```

宿主首先命中 `helper_raise_exception(env, exception=8)`，实际调用栈节选如下：

```text
#0 helper_raise_exception (...) at target/riscv/op_helper.c:39
#1 code_gen_buffer ()
#2 cpu_tb_exec (...) at accel/tcg/cpu-exec.c:173
#3 cpu_loop_exec_tb (...) at accel/tcg/cpu-exec.c:621
#4 cpu_exec (...) at accel/tcg/cpu-exec.c:732
```

`helper_raise_exception` 调用 `riscv_raise_exception`，设置 `CPUState.exception_index` 并退出译后代码执行循环。继续后命中 `riscv_cpu_do_interrupt`，其调用者为 `cpu_handle_exception`。该函数根据当前特权级修正 ecall 原因，按 medeleg 决定委派到 S 态，保存 sepc、设置 scause、更新状态位并把 PC 指向 stvec。

C 用 `finish` 越过该函数后的实际输出为：

```text
Guest priv=1 pc=0xffffffffc0200d68 scause=0x8 sepc=0x800136 mstatus=0x40020
Guest SPP=0 SPIE=1 SIE=0
```

其中 sepc 保存发生 ecall 的地址，SPP=0 表示异常前处于 U 态，当前特权级则由 `priv=1` 确认。C 继续后，B 的单步停在 `__alltraps+4`，读到 `scause=8`、`sepc=0x800136`、`sstatus=0x40020`。此版本已执行入口第一条 `csrrw sp,sscratch,sp`，因此 SP 已变为内核栈顶 0xffffffffc04c0000，sscratch 保存用户 SP 0x7ffffee0。宿主异常分发结束处与客户机这一停点相差一条入口指令。

#### 4.7.3 对应 sret 的返回现场

内核沿 `SAVE_ALL → trap → exception_handler → syscall` 处理请求。ecall 分支将 Trap 帧 epc 加 4，sys_putc 输出字符并返回 0；`RESTORE_ALL` 将帧内返回地址写回 sepc，恢复用户寄存器和 SP。B 直接在实际 sret 设置条件临时断点：

```gdb
thbreak *0xffffffffc0200e32 if $sepc == 0x80013a && (($sstatus >> 8) & 1) == 0
continue
```

条件中的 PC 均来自本次反汇编和目标 ecall，演示脚本用自动生成的变量代替上述数值。断点在本次系统调用之后才启用，进一步通过 sepc 和 SPP 排除其他返回，避免命中首次用户程序启动时的 sret。实际现场如下：

```text
=> 0xffffffffc0200e32 <__trapret+90>: sret
a0       0
sp       0x7ffffee0
sepc     0x80013a
scause   8
sstatus  0x40020
sscratch 0xffffffffc04c0000
SPP=0 SPIE=1 SIE=0
```

C 在运行状态下先按 Ctrl+C，再设置 `tbreak helper_sret if env->priv == 1 && (env->mstatus & 0x100) == 0` 并继续；B 对 sret 执行一次 `si`。C 实际命中 `target/riscv/op_helper.c:76` 的 `helper_sret`，调用栈再次包含 `code_gen_buffer → cpu_tb_exec → cpu_loop_exec_tb → cpu_exec`。Helper 读取 sepc，按旧 SPP 恢复 priv，把 SPIE 的旧值写回 SIE，并返回下一条 Guest PC。

```text
# helper_sret 执行前
Guest priv=1 pc=0xffffffffc0200e32 sepc=0x80013a mstatus=0x40020
# finish 后
Value returned is $1 = 8388922
Guest priv=0 pc=0xffffffffc0200e32 sepc=0x80013a mstatus=0x40002
Guest SPP=0 SPIE=0 SIE=1
```

8388922 即 0x80013a。此刻 C Helper 已返回而 TCG 后续赋值尚未完成，所以 env->pc 暂时仍显示 sret 地址。C 继续后，B 完成单步并实际观察到：

```text
=> 0x80013a <sys_putc+16>: sext.w a0,a0
pc 0x80013a
a0 0
sp 0x7ffffee0
Expected user PC=0x80013a, actual=0x80013a, syscall result=0
```

本次确认了 U→S→U、异常原因 8、返回地址 ecall+4、系统调用返回值 0 和用户 SP 恢复。一个需要按版本说明的现象是：本机 QEMU 4.1.1 的 `helper_sret` 源码明确将 SPIE 清为 0，实测 mstatus 也从 0x40020 变为 0x40002。

#### 4.7.4 TCG Translation 与 Lab2 页表调试的联系

本机对应源码中的关键路径为：

| 阶段 | 源码位置与函数 | 本次分析 |
| --- | --- | --- |
| ecall 翻译 | `target/riscv/insn_trans/trans_privileged.inc.c:21`，`trans_ecall` | 调用 `generate_exception` 生成异常处理的 TCG 操作 |
| 异常代码生成 | `target/riscv/translate.c:87`，`generate_exception` | 生成保存 Guest PC 与调用异常 Helper 的代码 |
| ecall 运行时 | `target/riscv/op_helper.c:37`，`helper_raise_exception` | 译后代码实际运行时触发异常，本次已命中 |
| 异常交付 | `target/riscv/cpu_helper.c:503`，`riscv_cpu_do_interrupt` | 从执行循环接收异常，更新 CSR、PC 和 priv，本次已命中 |
| sret 翻译 | `target/riscv/insn_trans/trans_privileged.inc.c:43`，`trans_sret` | 生成 `gen_helper_sret(cpu_pc, cpu_env, cpu_pc)`，将返回值写入 Guest PC |
| sret 运行时 | `target/riscv/op_helper.c:74`，`helper_sret` | 恢复状态与权限并返回 sepc，本次已命中 |

TCG 将 RISC-V 指令翻译为中间操作，再生成宿主机器码，以 Translation Block 为单位缓存运行。已经翻译的 TB 可以重复使用，因此翻译函数不会在每次执行同一条指令时都必然命中。调用栈中的 `code_gen_buffer` 连接了 Guest 指令与实际运行的宿主代码；本轮选择运行时 Helper 和异常分发断点，仅需两次客户机单步与两次宿主 finish。

Lab2 页表查询调试同样通过宿主 GDB 查看 QEMU 模拟 CPU。译后访存和取指可以通过软件 TLB 快速完成，未命中时进入本机 `riscv_cpu_tlb_fill/get_physical_address` 路径。TB 缓存负责复用指令翻译，软件 TLB 负责缓存地址翻译，二者的缓存效果都会影响慢路径断点是否触发。本轮复用了 Lab2 调试构建，未重新执行其页表查询用例。

#### 4.7.5 实际问题、重复演示与 AI 辅助

| 实际问题 | 分析及解决方式 |
| --- | --- |
| 常规 QEMU 缺宿主符号 | 先搜索既有构建，找到同版本带符号程序和源码，避免重新构建 |
| U 态读取 sepc/sstatus 返回 E14 | 本机 GDB Stub 的 CSR 读取仍受权限检查；U 态通过宿主 env 观察，进入 S 态后客户机正常读 CSR |
| U 态提前设置内核入口断点提示无法访问内存 | 取消预设该断点，用一条 si 进入 Trap 后检查状态；不修改页权限 |
| 函数入口处 info locals 显示无意义值 | 局部变量尚未初始化，改以参数和直接 CPU 状态字段作为依据，结合 finish 后结果判断 |
| 客户机等待而宿主停在提示符 | 识别两套 GDB 的暂停关系，先让宿主继续，客户机命令才能完成 |
| Guest GDB 未编入 Python | 由准备脚本从反汇编生成普通 GDB 命令，现场无需增加插件 |

AI 在本轮实际辅助了环境检查、源码定位、断点脚本生成和错误诊断。遇到 E14、内核入口断点访问失败和 SPIE 读数差异后，依据实际错误与本机源码调整脚本，再重新运行；未将建议命令直接写成已完成记录。

现场流程组织为11步：A启动；B加载并停在ecall；C附加并布置ecall断点；B单步；C完成异常交付；B运行到sret；C中断并布置sret断点；B单步；C完成返回；C解除宿主调试；B解除客户机调试。首轮成功进程PID为678422，后续两次新进程为678978和679101，均观察到相同的Guest PC、返回值和特权级变化。解除调试后，原exit程序继续输出 `waitpid 3 ok.`、`exit pass.`、全部用户退出和内存检查标记，重复验证的QEMU均正常退出0。

---

## 五、测试与验证

**（1）构建与评分命令。**

```bash
cd code
make -j4          # 交叉编译内核与全部用户程序，生成 bin/ucore.img
make grade        # 全量评分：clean → 复制到临时目录 → 注入内核用例 → 跑 13 个用户程序
```

`make grade` 的每个用例分两部分计分：结果检查（7 分）核对用户程序的关键输出，输出检查（3 分）核对内核自检行。单独观察某个程序时可执行 `make run-hello`、`make run-exit`、`make run-spin`、`make run-forktest`、`make run-divzero` 等目标，串口直接输出到终端。

**（2）测试结果。** 13 个用例的 `-check result` 与 `-check output` 两项均为 OK，汇总如下：

```text
badsegment  OK   divzero  OK   softint  OK   faultread  OK   faultreadkernel  OK
hello       OK   testbss  OK   pgdir    OK   yield      OK   badarg           OK
exit        OK   spin     OK   forktest OK
Total Score: 130/130
```

| 用例 | 覆盖的模块 | 关键判据 |
| --- | --- | --- |
| badsegment / divzero / softint | 首个用户进程 + 异常入口 | 非法段、除零、非法指令下进程能进入并退出 |
| faultread / faultreadkernel | 用户地址检查 | 不得出现 `user panic at` |
| hello / testbss / pgdir | 装载器 + 系统调用 | 用户程序在 U 态执行并打印 |
| yield | 调度 + `do_yield` | 五次让出后原进程继续执行 |
| badarg | fork + 用户指针校验 | `fork ok.`、`badarg pass.` |
| exit | fork + wait + exit | `waitpid ... ok.`、退出码校验、内存全部回收 |
| spin | kill + 抢占 + wait | `kill returns 0`、`wait returns 0` |
| forktest | 32 次 fork/exit | 全部子进程回收，进程链表中只剩 `initproc` |

内核用例（`tools/test_lab5.c`）在任何用户程序运行之前执行，用于确认 PCB、系统调用与进程控制的接口约定：

```text
[Test Process Create] PASS
[Test Syscall] PASS
[Test Process Control] PASS
```

**（3）串口关键输出。**

```text
check_vma_struct() succeeded!
check_vmm() succeeded.
[Test Process Create] PASS
++ setup timer interrupts
[Test Syscall] PASS
[Test Process Control] PASS
kernel_execve: pid = 2, name = "hello".
Hello world!!
I am process 2.
hello pass.
all user-mode processes have quit.
init check memory pass.
```

`exit` 用例的父子进程与退出码校验（4.4 模块的完整链路）：

```text
I am the parent. Forking the child...
I am parent, fork a child pid 3
I am the parent, waiting now..
I am the child.
waitpid 3 ok.
exit pass.
```

`spin` 用例的终止路径：

```text
I am the child. spinning ...
I am the parent.  Killing the child...
kill returns 0
wait returns 0
spin may pass.
```

`forktest` 用例的并发回收（节选）：

```text
I am child 31
...
I am child 0
forktest pass.
all user-mode processes have quit.
init: free pages before 31583, after 31581.
init check memory pass.
```

**（4）GDB 验证。** 已完成的双重 GDB 调试过程、ecall/sret 寄存器与调用栈、QEMU 源码及 TCG 分析见 [4.7 节](#47-分支任务双重-gdb-调试系统调用及返回)。

**（5）回归与未覆盖项。**

- COW Challenge 未实现：本实验只要求普通 fork 的独立页复制，`copy_range` 的共享分支保持未启用，`do_exit`/`do_wait` 的资源回收按独占页设计。
- 空闲页回收存在固定差异：SLOB 分配器不归还清空的 arena 页，`forktest` 之后稳定差 2 页。进程账本（数量、链表、页表引用）全部正确，页数差异按记录输出。
- 未覆盖：多核（PMP/IPI 并发）、文件系统与 swap 相关路径；本实验的用户程序均从内核镜像内嵌加载，未涉及磁盘。
- 回归项：Lab1–Lab4 的物理内存管理、Sv39 启动映射、Trap 现场保存恢复在 `check_alloc_page()`、`check_pgdir()`、`check_boot_pgdir()`、`check_vma_struct()`、`check_vmm()` 中逐项确认未被破坏。

**测试截图：** 本轮以 `make grade` 输出与串口日志作为证据，未另附截图。

---

## 六、实验总结与收获

### 对操作系统的理解

**（1）进程是"地址空间 + 执行现场 + 内核资源"三件套。** 本实验中，`fork` 的本质是把这三件东西按不同策略处理：地址空间要么共享（只增 `mm_count`），要么逐 VMA 复制并用 `copy_range` 换页；执行现场靠复制一份 Trap 帧并把返回值改写成 0 来实现"一次调用返回两次"；内核资源（PCB、内核栈、PID、进程链表节点）则必须全新分配。把这三者分开看之后，"哪些必须复制、哪些可以共享、哪些必须重新申请"就不再需要靠记忆，而是由各自的语义推出来。

**（2）资源回收的难点不是"怎么释放"，而是"谁有权释放"。** 进程退出时最反直觉的一点是：它不能释放自己的内核栈和 PCB，因为退出逻辑本身还跑在这两样东西上。于是 `do_exit` 只做自己有权做的部分（解除用户映射、置僵尸、唤醒父进程），把最后的回收交给 `do_wait`；如果父进程已经不在，就由 `do_exit` 把子进程改挂 `initproc`，让 `initproc` 扮演收割者。这条"所有权链"一旦理顺，僵尸进程、孤儿进程、重复唤醒这些问题都会各自落到明确的检查点上。

**（3）一致性来自引用计数与"先切后用"的顺序。** `mm_count` 决定页表能不能拆，`nr_process` 决定进程链表和计数是否对得上，`satp` 决定"当前正在用哪张页表"。本模块最容易出错的两处都在顺序上：释放页表前必须先切 `satp`，减引用必须在确认没有兄弟共享之后。把这类约束写成不变量（"任一时刻 satp 指向的页表页码不小于 1 个引用"）比反复读代码更可靠。

**（4）用户态与内核态的边界应当是唯一的收口点。** `kill` 的实现刻意不在系统调用里直接销毁目标进程，而是只置 `PF_EXITING`，让目标在自己下一次从内核返回用户态之前被 `trap()` 拦下。这样"进程不会带着半更新状态继续执行用户代码"这条性质由 Trap 返回路径统一保证，而不是在每个可能被杀的位置各写一遍清理逻辑。同理，`yield` 也只是置 `need_resched`，让调度点在同一个地方。把状态改变集中到少数入口，是这类系统代码最容易获得正确性的方式。

**（5）并发时序要专门设计用例压。** 单个子进程退出时，"父进程是否已睡在 `WT_CHILD` 上"只有两种情况；32 个子进程连续退出时，父进程可能已经被前一个子进程唤醒但仍未运行，此时再调用 `wakeup_proc` 就会命中"不能唤醒 RUNNABLE 进程"的断言。`forktest` 这类数量型用例的价值就在这里：它把只有在特定交错下才会出现的状态组合稳定地压出来。

### AI 协作开发的经验

**（1）先定 Spec，再让 AI 写实现。** 本模块的每个函数都先写清 Pre-Condition / Post-Condition / Cases，再交给 AI 生成代码。Spec 里最有价值的是"不允许做什么"——例如"`dup_mmap` 失败不自行清理"、"`kill` 不在系统调用里直接销毁进程"。这些约束能挡住 AI 最典型的行为：看到能回收的资源就顺手回收，看到能立刻完成的事情就立刻完成，结果破坏了调用者的回滚路径。

**（2）让 AI 先读代码，再写代码。** 生成 `dup_mmap` 和 `do_wait` 之前，先让 AI 确认了 `copy_range` 的真实签名、`mm_map` 的重叠检查方式、`set_links`/`remove_links` 对 `nr_process` 的影响、`wakeup_proc` 的断言条件。这一步避免了几类常见的"看起来对"的错误：按旧版 ucore 的接口臆造函数名、假设 `mm_count` 从 0 开始、假设 `wait_state` 在唤醒后会被自动清除。

**（3）把"能编译"和"能跑通"分成两个里程碑。** 第一个里程碑是内核自检三项全过，第二个才是用户程序用例全过。中间那道分界线非常有用：自检过不了说明问题在内存管理或接口约定；自检过了而用例不过，问题就落在进程生命周期本身。这道分界线把调试空间从"整个系统"压缩到"一个模块的语义"。

**（4）先做对照实验，再动代码。** 联调时 `forktest` 在第二个子进程退出时崩溃，第一反应是"地址空间复制有问题"，真正的原因却在一条不起眼的断言上：`wakeup_proc()` 不允许唤醒已经处于 `PROC_RUNNABLE` 的进程。定位办法不是继续读代码，而是把崩溃前后的状态打出来（父进程当时是 `RUNNABLE` 还是 `SLEEPING`），再把这个状态与 `do_wait` 的唤醒路径对上。此后凡是遇到"只在特定数量或特定时序下才出现"的问题，都先构造更小的对照用例，把变量收敛到一个，再改代码；直接改实现往往会同时动到多条正确路径，反而看不出是哪一处起的作用。

**（5）用串口日志建立证据链。** 每通过一个用例就把关键串口输出留存下来，既是报告的证据，也是回归时的对照基线。后面修改 `do_exit` 的唤醒条件时，正是靠 `forktest` 前后的日志对比，才确认改动只影响了重复唤醒、没有影响回收顺序。

---
