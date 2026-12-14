# 操作系统实验报告

## 实验基本信息

| 项目 | 内容 |
| --- | --- |
| **实验名称** | Lab6：进程调度 |
| **小组成员** | 2411326-张晨旭、2411566-罗晟皓、2413042-郭桦 |
| **初稿日期** | 2026-12-10 |
| **最近功能联合验收** | 2026-12-13 |
| **注释与报告收尾** | 2026-12-14（本次未重跑算法测试） |

### 小组分工

| 成员 | 代码任务 | 报告任务 |
| --- | --- | --- |
| 2411326-张晨旭 | 模块一：公共调度框架与最终集成；后续负责 Stride 部分修复及文档收尾 | 第 4.1 节、4.3 修复补充及验证汇总 |
| 2411566-罗晟皓 | 模块二：Round Robin 调度器（`default_sched.c`） | 第 4.2 节 |
| 2413042-郭桦 | 模块三：Stride Scheduling 原始实现（`default_sched_stride.c`） | 第 4.3 节原始实现与历史记录 |

## 一、实验目的

本实验在 Lab5 已实现的用户进程基础上，把处理器调度从 `sched.c` 中拆分为“调度框架 + 调度类”，并在同一框架下实现两种调度算法。具体目标如下：

1. 理解操作系统的进程调度机制，明确调度点位于时钟中断、系统调用返回与进程主动让出 CPU 的路径上；
2. 熟悉 ucore 的调度类框架，实现缺省的 Round Robin 调度算法；
3. 基于同一框架实现 Stride Scheduling，用斜堆按虚拟时间选择进程，使 CPU 份额近似正比于优先级；
4. 通过官方评测与真实用户程序验证两种算法，并回归 Lab5 的进程管理功能。

## 二、实验环境

### AI 工具与模型

| 成员 | AI 编程工具 | 底层模型 |
| --- | --- | --- |
| 2411326-张晨旭 | Codex | ChatGPT 6.1sol |
| 2411566-罗晟皓 | OpenAI Codex	| gpt6-luna |
| 2413042-郭桦 | DeepSeek Harness（CLI，原稿自述） | deepseek-V4.1 flash |

### 编译与运行环境

| 项目 | 最近联合验收的版本 / 配置 |
|---|---|
| 运行环境 | WSL2，Ubuntu 24.04.5 LTS，Linux 6.6.87.2-microsoft-standard-WSL2 |
| 交叉编译器 | SiFive GCC-Metal 10.2.0-2020.12.8，`riscv64-unknown-elf-gcc` |
| 构建工具 | GNU Make 4.3、Python 3.12.3 |
| 模拟器 | QEMU 4.1.1，`/opt/qemu-4.1.1/bin/qemu-system-riscv64` |
| 调试工具 | SiFive GDB-Metal 10.1.0-2020.12.7、bc |
| 构建入口 | `code/Makefile`，默认 `-O2`、相对 `obj/` 和 `bin/` |

## 三、实验整体逻辑分析

### 3.1 本章节的逻辑主线

本章节的逻辑主线是“先把调度点抽象出来，再替换策略”。Lab5 的 `schedule()` 直接在全局进程链表中扫描可运行进程，策略与机制混在一起；Lab6 把 `sched.c` 收敛为框架，把五个回调交给 `default_sched.c`（RR）与 `default_sched_stride.c`（Stride）。于是“谁该运行”成为可替换的模块，而时钟中断、唤醒、上下文切换与临界区保持不变。

两种算法的差异体现了两类设计取舍。RR 用双向链表维护先来先服务顺序，所有进程平分 CPU，入队与出队都是 O(1)；Stride 用斜堆按虚拟时间 `stride` 选择最小者，进程份额正比于优先级，代价是均摊 O(log n) 的插入与删除，以及必须正确处理 32 位计数器的回绕。

### 3.2 功能的逐步实现

1. **框架准备**：PCB 增加调度字段并在 `alloc_proc()` 中初始化；时钟中断把节拍交给 `sched_class_proc_tick()`；`sched.c` 提供入队、出队、选择及 tick 四个转发接口、`wakeup_proc()`、`schedule()` 与 `sched_init()`；新增 `sys_gettime` 与 `sys_lab6_set_priority`，并接入 `priority` 等用户程序。
2. **Round Robin**：实现 `RR_init/enqueue/dequeue/pick_next/proc_tick` 与 `RR_scheduler`，验证轮转与时钟抢占。
3. **Stride Scheduling**：实现比较器、五个回调与 `stride_scheduler`，处理斜堆、优先级与整数回绕。
4. **评测与回归**：`make grade` 覆盖两个调度类的自测与 `priority` 输出，`make grade-lab5` 回归 Lab5 的 13 个用户程序。

## 四、实验内容与实现

### 4.1 调度器框架准备、代码更新与理解

**负责人：** 2411326-张晨旭

#### 4.1.1 进程控制块与 alloc_proc 初始化

进程控制块 `struct proc_struct` 在 Lab6 中新增了六个与调度相关的字段：

| 字段 | 含义 | 初值 |
|---|---|---|
| `rq` | 所属运行队列，未入队时为 `NULL` | `NULL` |
| `run_link` | 运行队列链表节点 | 自环（`list_init`） |
| `time_slice` | 本轮剩余节拍 | 0 |
| `lab6_run_pool` | 斜堆节点 | 左右子与父指针均为 `NULL`（`skew_heap_init`） |
| `lab6_stride` | Stride 虚拟时间 | 0 |
| `lab6_priority` | 优先级，决定 Stride 步长 | 1 |

`alloc_proc()` 先用 `memset` 把整块 PCB 清零，再逐项显式初始化。清零只能保证“看起来干净”，不能替代显式初始化：调度器依据 `rq` 判断进程是否已在队列中，依据 `run_link` 的链接状态执行 `list_add_before` 与 `list_del_init`，依据 `lab6_run_pool` 的父子指针执行斜堆合并与删除。若链表节点或斜堆节点残留未定义内容，第一次入队或出队就会破坏结构。因此这里显式调用 `list_init(&proc->run_link)` 与 `skew_heap_init(&proc->lab6_run_pool)`，并把 `rq` 置空、时间片与 stride 置 0、优先级置 1。

优先级默认取 1，公共接口 `lab6_set_priority()` 将输入 0 归一化为 1。修复后的 Stride 还会把调度有效权重限制在 `[1, BIG_STRIDE]`，再计算步长，避免除零及零步长；普通优先级 1～6 保持原计算规则。新进程的 `time_slice` 初值为 0，由调度类的 `enqueue()` 在首次入队时补足为 `max_time_slice`，使“时间片分配”只发生在入队一处，避免创建与入队两处各写一份而出现不一致。

#### 4.1.2 时钟中断与调度节拍

时钟中断是抢占式调度的驱动源。`kern/trap/trap.c` 的 `IRQ_S_TIMER` 分支完成三件事：调用 `clock_set_next_event()` 设置下一次时钟事件，`ticks++` 累计节拍，并在 `current != NULL` 时调用 `sched_class_proc_tick(current)` 把本拍交给当前调度类；每累计 `TICK_NUM`（100）个节拍打印一次 `100 ticks`。

这样改造的目的是把“节拍如何影响进程”从公共中断代码中移出去：RR 在 `proc_tick` 中递减时间片，Stride 同样递减时间片，将来引入其他调度类也可以有自己的解释；中断处理只负责把拍子送过去。Lab5 版本中用于演示的 300 tick 强制关机逻辑已随 Lab6 移除；普通负载完成后进入 idle，评分配置可触发 EOT 钩子进入 monitor，宿主脚本负责终止客户机。

评测构建（`-DDEBUG_GRADE`）继承了一个 `End of Test.` 加 `panic("EOT")` 的结束钩子。它在 Lab5 的短用例里正好能在第 100 tick 收尾，但 Lab6 的 `priority` 用户程序需要约 200 tick，会把判分所需的后半段输出截断。集成时把该钩子改为“仅当 `current == idleproc` 时才结束”，既保留短用例的收尾能力，也让长用户程序能够跑完，`make grade` 因此由 30/60 变为 60/60（见第 5.2 节）。

#### 4.1.3 调度类、运行队列与初始化流程

调度框架由 `kern/schedule/sched.h`、`sched.c` 与 `default_sched.h` 构成。`struct sched_class` 定义 `name` 与五个函数指针（`init`、`enqueue`、`dequeue`、`pick_next`、`proc_tick`）；`struct run_queue` 定义 `run_list`、`proc_num`、`max_time_slice` 以及供 Stride 使用的 `lab6_run_pool`；`MAX_TIME_SLICE` 取 5。S01/S02 修复后，队列还保存如下状态：

| 新增字段 | 初值 | 用途 |
|---|---|---|
| `lab6_stride_base` | 0 | 最近一次选中进程收费前的最小虚拟时间，为新建、唤醒提供基准 |
| `lab6_stride_started` | 0 | 标识是否已进行过非空选择，区分有界初始键与运行期加入 |
| `lab6_stride_running` | `NULL` | 标识最近选中且尚未正常重入的进程，保留其已支付步长 |

这三个字段由 `stride_init()` 独立初始化，在 RV64 下使每个 `run_queue` 增加 16 字节；PCB 和用户态 ABI 未变。Lab5 的本项目基线从全局 `proc_list` 选择进程；Lab6 的独立运行队列用链表支持 RR、用斜堆支持 Stride，框架按调度类调用对应结构。

| 调度类接口 | 作用及调用时机 |
|---|---|
| `init` | `sched_init()` 绑定类后、首次进程入队前初始化队列 |
| `enqueue` | `wakeup_proc()` 唤醒非 current 进程，或 `schedule()` 重新加入仍可运行的 current |
| `pick_next` | `schedule()` 完成必要入队后选候选；空队列返回 `NULL` |
| `dequeue` | `schedule()` 选中候选后立即将其移出等待队列 |
| `proc_tick` | 定时器经包装器对普通 current 更新片和调度标记，idle 由包装器特判 |

函数指针把策略放入调度类；公共代码可以复用中断保护、状态转换和上下文切换，不必为每种算法复制整个调度流程。

`sched.c` 维护一个静态的 `sched_class` 指针和一个全局 `run_queue`，并提供四个调度类包装接口：`sched_class_enqueue`（跳过 `idleproc`）、`sched_class_dequeue`、`sched_class_pick_next`、`sched_class_proc_tick`（对 `idleproc` 直接置 `need_resched`）。`sched_init()` 的流程是：绑定 `sched_class = &default_sched_class`，设置 `rq->max_time_slice = MAX_TIME_SLICE`，调用 `sched_class->init(rq)`，最后打印 `sched class: <name>`，便于从串口确认实际生效的调度类。

`kern/init/init.c` 的初始化顺序是 `pmm_init()` → `vmm_init()` → `sched_init()` → `proc_init()`。`sched_init()` 必须早于 `proc_init()`，因为 `proc_init()` 会创建 `idleproc` 与 `initproc`，并通过 `wakeup_proc()` 把 `initproc` 放入运行队列，此时运行队列与调度类必须已经就绪。

#### 4.1.4 唤醒、调度流程与算法切换

`wakeup_proc()` 负责把进程变为可运行：断言进程不是僵尸态，在关中断的临界区内把 `state` 置为 `PROC_RUNNABLE`、清 `wait_state`；若进程不是 `current`，立即通过 `sched_class_enqueue()` 入队。`current` 自己不入队，因为正在运行的进程不属于等待队列。

`schedule()` 是统一的调度执行入口：关中断后清 `current->need_resched`；若当前进程仍为 `PROC_RUNNABLE`，先把它重新入队；然后 `pick_next()` 选出下一个进程，`dequeue()` 把它移出队列；若队列为空则回退到 `idleproc`；`next->runs++` 之后，仅当 `next != current` 时调用 `proc_run(next)` 完成上下文切换。入队、选择、摘除与切换全部位于同一个临界区内，避免中途被时钟中断插入，导致同一进程被重复选中。

调度类的切换只发生在 `sched_init()`：默认绑定 `default_sched_class`（RR）；要改用 Stride，只需把这一处绑定换成 `stride_sched_class`，`schedule()`、`wakeup_proc()` 与时钟节拍路径都不需要改动。这是 Lab6 把算法与框架分离的主要收益。


**调度调用流程。** 时钟中断更新标记，用户态陷入在返回前检查标记；内核态陷入返回后，沿显式等待、退出或 idle 循环到达调度点。

```mermaid
flowchart TD
    T[IRQ_S_TIMER 进入 trap] --> H[interrupt_handler: 重装 timer、ticks 加一]
    H --> C{current 有效?}
    C -->|否| OUT[完成 trap 分派并返回]
    C -->|是| W[sched_class_proc_tick]
    W --> ID{current 为 idle?}
    ID -->|是| FLAG[need_resched 置 1]
    ID -->|否| PT[调度类 proc_tick: 正时间片减一]
    PT --> ZERO{时间片为 0?}
    ZERO -->|是| FLAG
    ZERO -->|否，保留原标记| RET[trap_dispatch 结束，恢复原 tf]
    FLAG --> RET
    Y[用户 yield 系统调用] --> YF[do_yield 设置 need_resched]
    YF --> RET
    RET --> USER{陷入前为用户态?}
    USER -->|是| EXIT{PF_EXITING 已设置?}
    EXIT -->|是| DX[do_exit 标记僵尸并显式调度]
    EXIT -->|否| NEED{need_resched 已设置?}
    NEED -->|否| OUT
    NEED -->|是| S[schedule: 关中断、清 need_resched]
    USER -->|否| K[返回内核；后续到达显式调度点]
    K --> KS[do_wait、do_exit 或 cpu_idle 检查标记]
    KS --> S
    DX --> S
    S --> RUN{current 可运行且非 idle?}
    RUN -->|是| ENQ[调度类 enqueue]
    RUN -->|否| PICK[调度类 pick_next]
    ENQ --> PICK
    PICK --> HAS{有候选?}
    HAS -->|是| DEQ[立即调用调度类 dequeue]
    HAS -->|否| FALL[回退 idleproc]
    DEQ --> COUNT[next.runs 加一]
    FALL --> COUNT
    COUNT --> DIFF{next 不同于 current?}
    DIFF -->|是| PR[proc_run: 更新 current、satp、TLB，switch_to]
    DIFF -->|否| BACK[返回该调度上下文时恢复中断状态]
    PR --> BACK
```

`wakeup_proc()` 在自己的临界区内完成状态转换及入队，等待后续调度选择；它不直接调用 `proc_run()`。RR 的 `enqueue/pick_next` 对应尾插/取头；Stride 对应虚拟时间对齐、斜堆插入及选中收费。选中进程先出队，再进入上下文切换。内核态 tick 不会在任意内核指令位置直接触发抢占。

#### 4.1.5 Spec 与 Prompt

模块一的提示词围绕“先补全公共框架，再为两个算法留出入口”组织，四段结构与模块二、模块三一致：

- `[PROMPT]` 指明要修改的文件（`proc.c`、`trap.c`、`sched.[ch]`、`syscall.c`、`unistd.h` 等）与禁止改动的边界（不改算法文件、不改评测脚本）；
- `[RELY]` 给出 `struct proc_struct`、`struct sched_class`、`struct run_queue` 的真实字段，以及 `sched_init()`、`schedule()` 与时钟中断的调用上下文；
- `[GUARANTEE]` 规定 `alloc_proc()` 必须初始化的字段、`sched_init()` 的绑定方式、`sched_class_proc_tick()` 的委派方式与两个新系统调用的编号；
- `[SPECIFICATION]` 用 Pre-Condition 与 Post-Condition 描述 `alloc_proc`、`wakeup_proc`、`schedule` 与时钟中断的行为，并把“不得提前入队”“选择与摘除在同一临界区完成”等要求写成可检查的约束。

完整提示词见[功能模块一：调度器框架准备](prompt.md#module-1-framework)。

#### 4.1.6 实现迭代与验证过程

| 步骤 | 检查点 | 结果 |
|---|---|---|
| PCB 与 `alloc_proc` | 进程创建、阻塞与退出路径正常，无链表断言失败 | 通过 |
| 时钟中断 | 每 100 tick 打印一次，用户进程可被时钟抢占 | 通过 |
| 调度框架 | 串口输出 `sched class: RR_scheduler`，两个调度类的自测都能被调用 | 通过 |
| 系统调用 | `priority` 打印 `set priority to 1..6`，`gettime_msec()` 返回毫秒 | 通过 |

框架层最关键的约束有三条：创建进程时必须显式初始化 `run_link` 与斜堆节点，否则首次入队或出队就会破坏结构；`schedule()` 必须在同一临界区内完成“入队—选择—摘除—切换”；时钟中断只能把节拍交给调度类，不能在中断里直接实现某一种算法。这三条在后续 RR 与 Stride 的接入中被反复验证。

### 4.2 Round Robin 调度算法

**负责人：** 2411566-罗晟皓

#### 4.2.1 模块功能与关键接口

Round Robin（RR，时间片轮转）让就绪进程按先来先服务（FIFO）的顺序轮流占用 CPU。一个进程用完本轮时间片时，若仍可运行，就排到队尾，让此前等待的进程先执行。在 uCore 中，当前进程和队列中的进程都可能处于 `PROC_RUNNABLE` 状态。两者的区别在于，当前进程已经出队并占用 CPU，运行队列只保存等待 CPU 的进程。

| 字段 | 在一次轮转中的作用 |
| --- | --- |
| `rq->run_list`、`proc->run_link` | 前者是循环双向链表的哨兵，后者是嵌入进程控制块的节点。哨兵的后继是队首，前驱是队尾。 |
| `rq->proc_num`、`proc->rq` | 前者记录等待运行的进程数，后者记录进程所属的运行队列。进程出队后，计数减一，归属变为 `NULL`。 |
| `rq->max_time_slice`、`proc->time_slice` | 前者规定每轮最多可用的节拍数，后者记录该进程本轮还可使用多少个节拍。 |
| `proc->need_resched` | 时间片耗尽或进程主动让出 CPU 时置位，供内核在调度点检查。 |

`sched_init()` 选择名为 `RR_scheduler` 的 `default_sched_class`。该对象将 `init`、`enqueue`、`dequeue`、`pick_next` 和 `proc_tick` 五个函数指针分别绑定到对应的 RR 实现。一次典型轮转经过以下步骤。

```text
进程被唤醒 → RR_enqueue 加入队尾 → 等待运行
轮到队首   → RR_pick_next 选中它 → RR_dequeue 摘下节点 → 获得 CPU
时间片耗尽 → RR_proc_tick 置位 need_resched
           → 到达调度点 → schedule 将仍可运行的当前进程重新加入队尾
```

#### 4.2.2 实现与边界情况

**初始化。** `RR_init()` 用 `list_init(&rq->run_list)` 让哨兵的前驱和后继都指向自身，并将 `proc_num` 清零。正常启动时，`sched_init()` 已经配置了时间片上限，初始化链表应保留这个值。原版 RR 自测则从全零队列开始，若沿用零上限，首次入队的进程就得不到可用时间片。因此，只有当 `max_time_slice == 0` 时，函数才采用默认的 `MAX_TIME_SLICE`。

**入队。** `RR_enqueue()` 首先断言 `proc->rq == NULL` 且 `list_empty(&proc->run_link)`。前一项检查进程的队列归属，后一项检查节点是否独立；即使归属字段为空，已连接到链表的节点也不能再次插入。通过检查后执行以下操作。

```c
if (proc->time_slice <= 0 || proc->time_slice > rq->max_time_slice) {
    proc->time_slice = rq->max_time_slice;
}
list_add_before(&rq->run_list, &proc->run_link);
proc->rq = rq;
rq->proc_num++;
```

在哨兵之前插入节点，位置恰好是原队尾之后。插入后，进程的归属和队列计数随之更新。新进程的初值为零，用完一轮的进程也以零入队，两者都领取完整时间片；负值及超过上限的值同样被修正。若进程还有合法余额，则保留到下次运行。例如，一个进程用了 2 个节拍就主动让出 CPU，在上限为 5 时还剩 3 个节拍。若每次入队都重置为 5，主动让出就会抹去本轮已经使用的 CPU 时间。

**出队。** `RR_dequeue()` 在摘链前检查 `proc->rq == rq`、节点已连接且 `rq->proc_num > 0`。这样，传入错误的队列、对同一进程连续出队，或在计数为零时出队，都会在修改链表前触发断言。`list_del_init()` 在接通前后相邻节点后，将被移除节点的两个指针重新指向自身，使它可以再次入队。随后清除 `proc->rq` 并将计数减一，剩余时间片保持原值。移除最后一个节点时，哨兵自然恢复自环。

**选择队首。** `RR_pick_next()` 遇到空链表就返回 `NULL`，由公共框架选择空闲进程。队列非空时，`list_next(&rq->run_list)` 取得队首节点，`le2proc(..., run_link)` 根据成员在结构体中的偏移定位所属进程。连续选择两次会得到同一个进程，直到框架显式调用 `dequeue`，队首和计数才发生变化。

**时钟节拍。** `RR_proc_tick()` 先检查余额是否大于零，再扣除一个节拍；随后独立检查余额是否为零，并据此将 `need_resched` 置为 1。因此，从 1 减到 0 的那一次就会发出请求。余额已经为零时再次收到节拍，也会保持请求且不会减成负数。余额仍为正时，函数保留其他原因已经设置的调度请求。

用户进程运行时，调用路径为 `IRQ_S_TIMER → sched_class_proc_tick() → RR_proc_tick() → need_resched → trap() 返回用户态前调用 schedule()`。节拍处理只记录时间片已耗尽，待中断分派结束、恢复当前进程原有的陷阱帧指针后，公共框架才在调度点统一处理入队、选择和必要的上下文切换。对 `idleproc`，公共框架跳过 RR 入队，并在节拍到来时直接置位 `need_resched`，由空闲循环检查该标志。

#### 4.2.3 Lab5 与 Lab6 接口变化分析

两个版本的 `schedule()` 都在本地中断保护下选择下一进程，无可运行进程时回退到 `idleproc`，且只在 `next != current` 时调用 `proc_run(next)`。变化集中在候选进程的来源和轮转顺序的维护方式。

| 对比项 | Lab5 | Lab6 的 RR |
| --- | --- | --- |
| 从哪里选 | 从 `current->list_link` 的下一节点开始遍历全局 `proc_list`。当前为 `idleproc` 时从表头开始。 | 被唤醒的普通进程进入独立运行队列。调度时，仍为 `PROC_RUNNABLE` 的普通当前进程也先加入队尾。 |
| 如何选 | 沿链表跳过哨兵及不可运行进程，选中遇到的第一个 `PROC_RUNNABLE` 进程。 | 调用调度类的 `pick_next` 取队首，再调用 `dequeue` 将选中的进程移出等待队列。 |
| 查找代价 | 若有大量睡眠进程，最坏要扫描一整圈。设全局链表有 *n* 个进程，查找为 O(*n*)。 | 队尾插入、队首选择和已知节点的摘除均只访问固定数量的指针，分别为 O(1)。 |

Lab5 已有轮转选择的思想，其顺序由全局链表的位置决定。Lab6 把“谁应当先运行”交给调度类，把中断保护、空闲回退与上下文切换留给公共框架。若沿用 Lab5 的扫描逻辑，选择便会绕过调度类，也不会在选中进程时维护 `run_link`、`rq` 和 `proc_num`。这样既可能让已经运行的进程仍挂在等待队列中，也无法通过更换调度类来改变选择顺序。

#### 4.2.4 Spec 与 Prompt

四段提示词分别描述了开发目标、可依赖的内核行为、交付接口和可检验的行为约定。

| 提示词组成 | 在 RR 实现中的作用 |
| --- | --- |
| `[PROMPT]` | 将目标定位到 `code/kern/schedule/default_sched.c`，要求实现可由现有框架调用的时间片轮转调度类。 |
| `[RELY]` | 给出 `run_queue`、`proc_struct` 的真实字段和已有链表接口，并指出新进程的时间片初值为零、运行中的进程已出队。这些条件决定了入队时何时分配时间片，以及节拍处理能否依赖队列归属。 |
| `[GUARANTEE]` | 规定五个回调的函数签名，以及 `default_sched_class` 的名称和函数指针绑定，使生成的代码能直接接入 `sched_init()`。 |
| `[SPECIFICATION]` | 用 Pre-Condition 描述调用前的合法状态，用 Post-Condition 给出操作后的可观察结果，用 Case 展开空队列、越界时间片等分支，再用 Requirements 规定 FIFO 顺序及各接口允许改变的状态。 |

例如，出队的前置条件要求进程归属正确、队列计数为正，后置条件要求节点独立、归属清空、计数减一。这使 AI 可以从同一条规格推导出入口断言和成功路径。对 `pick_next` 规定“空队列返回 `NULL`、重复选择不改变队列”，可避免它提前摘链，导致框架随后再次出队。时间片规格则把“保留合法余额”放在入队阶段，把“耗尽时发出调度请求”放在节拍阶段，使两个回调在同一轮时间片上保持一致。

完整提示词见[功能模块二：Round Robin（RR）时间片轮转调度算法的实现与验证](prompt.md#module-2-round-robin)。

#### 4.2.5 实现迭代与验证过程

RISC-V 内核经 `make -j8` 编译、链接成功。QEMU 启动时输出 `sched class: RR_scheduler`，确认框架实际选用了 RR。独立测试副本运行原版 RR 专项断言，输出 `[Test RR Scheduler] PASS`。随后分别检查队列的内部状态，以及调度策略在真实用户进程上的表现。

| 测试 | 观察与结论 |
| --- | --- |
| 队列与时间片边界 | 空队列返回 `NULL`，单节点出队后恢复空表。三个进程入队后移除中间节点，再将它插回队尾，选取顺序符合 FIFO。合法余额得以保留，零值、负值和超上限值均恢复到队列上限。连续节拍覆盖了从 1 到 0、零值再次收到节拍，以及保留已有调度请求。 |
| 非法队列操作 | 重复入队、插入已挂链节点、移除从未入队的进程、从错误队列移除、零计数出队、重复出队，以及移除归属已设置但节点独立的进程，七种情况均触发预期断言。 |
| `yield`、`spin` | `yield` 主动让出 CPU 五次，每次均恢复执行并输出对应的迭代编号。`spin` 的子进程进入不含系统调用的无限循环后，父进程仍重新获得 CPU，成功终止并回收子进程，验证了时钟驱动的抢占。 |
| `forktree`、`waitkill` | `forktree` 输出四层分叉形成的全部 31 个节点，多代子进程均有机会运行并退出。`waitkill` 中，父进程等待子进程时收到终止请求，另一子进程又终止了忙等的兄弟进程，最终内核完成回收，覆盖了等待、唤醒与退出的衔接。 |
| `matrix` | 21 个子进程执行不同工作量的矩阵计算，父进程完成 21 次 `wait()` 后输出 `matrix pass.`，检验了多进程计算负载下的调度与回收。 |

`spin` 的串口输出保留了区分主动让出和强制抢占所需的执行顺序。子进程打印第一行后一直忙等，之后的输出来自重新运行的父进程。

```text
I am the child. spinning ...
I am the parent.  Killing the child...
kill returns 0
wait returns 0
```

Lab5 历史功能回归使用 `make grade-lab5`。首次运行时，GDB 未正确识别 RV64 目标，评测没有取得内核串口输出。为宿主调试器显式指定 `riscv:rv64` 后，原版回归脚本输出 `Total Score: 130/130`。

#### 4.2.6 算法优缺点、时间片与拓展思考

**公平性与响应能力。** 在单 CPU 上，持续就绪的进程用完时间片后回到队尾，新到达的进程也排在队尾。因此，已有进程能够依次获得 CPU，长时间计算的任务不会一直占用处理器。循环链表即可实现这一策略，调度开销也易于分析。其局限在于所有进程采用同一时间片，队首选择不考虑优先级、交互需求或预计运行时间。一个只需少量计算便能完成的任务，仍可能排在多个长任务之后。

**时间片大小。** 本实验的 `MAX_TIME_SLICE` 为 5 个时钟节拍。设 A、B、C 同时就绪，按此顺序运行，三者均持续计算。忽略调度开销时，C 首次获得 CPU 前要等待 A 和 B 各用完一片，即 10 个节拍。这是按设定推算的等待时间。增大时间片会延长这种等待；当多数任务可在一片内结束时，执行次序接近先来先服务。较长的时间片也减少了单位计算量对应的上下文切换次数，有利于计算密集型负载的吞吐量。缩短时间片能让就绪进程更快轮到，但多个进程频繁切换会增加现场保存、恢复及缓存重新预热的代价，过短时反而降低有效吞吐量。

**支持优先级的 RR。** 扩展提示词时，可在 `[RELY]` 中增加优先级范围、每级 FIFO 队列和进程的有效优先级字段，在 `[SPECIFICATION]` 中规定“从最高非空优先级取队首，同级进程用完时间片后回到本级队尾”。还应约定高优先级进程唤醒时向当前进程发出重调度请求，以及优先级变更时如何迁移已入队节点并保持计数一致。若高优先级队列长期非空，低优先级进程可能饥饿。可按等待节拍逐级提升其有效优先级，并用持续高负载下低优先级进程最终获得 CPU 的用例检验这一规则。

**多核调度。** 当前实现使用单个运行队列，以关闭本地中断保护调度临界区，适用于单 CPU。另一颗 CPU 仍可同时读写同一组链表指针。若采用共享运行队列，规格应要求使用队列锁保护入队和“选择并摘除”全过程，并记录进程的运行 CPU，防止两个核心同时选中同一进程。若采用每 CPU 运行队列，还应规定唤醒时按亲和性选择目标 CPU、空闲核心取任务或定期均衡负载的条件，以及迁移时按固定顺序锁住源队列和目标队列。并发唤醒、迁移与本地选取交错时，每个进程至多位于一个等待队列、至多在一个 CPU 上执行，应作为扩展规格的验收条件。

### 4.3 Stride Scheduling 调度算法

**负责人：** 2413042-郭桦

#### 4.3.1 模块功能与关键接口

Stride Scheduling 作为独立调度类接入框架，只实现“如何组织可运行队列、如何选择下一个进程”，不改动通用调度流程。模块位于 `kern/schedule/default_sched_stride.c`，实现五个回调并定义 `stride_sched_class`。

| 回调 | 实现 | 职责 |
|---|---|---|
| `init` | `stride_init` | 初始化空斜堆、进程计数与时间片上限 |
| `enqueue` | `stride_enqueue` | 进程插入斜堆，维护时间片、`rq`、`proc_num` |
| `dequeue` | `stride_dequeue` | 从斜堆摘除，清 `rq`，计数减一 |
| `pick_next` | `stride_pick_next` | 返回 stride 最小的进程并累加其 stride |
| `proc_tick` | `stride_proc_tick` | 递减时间片，耗尽时置 `need_resched` |

调度类名称必须是 `stride_scheduler`，评测自测会按名字校验。框架对算法侧有三条硬约束：`enqueue` 被调用时 `proc->rq == NULL`；`dequeue` 被调用时 `proc->rq == rq`；`pick_next` 只负责选择，不负责出队，`schedule()` 会在其后调用 `dequeue(next)`。

#### 4.3.2 斜堆、优先级与 stride 更新

优先级到步长的映射为 `pass = BIG_STRIDE / lab6_priority`，进程每次被选中就把自己的 stride 加上 pass。`run_queue` 中与 Stride 相关的只有 `lab6_run_pool`（斜堆根）与 `proc_num`；每个进程的 `lab6_run_pool` 是嵌入 PCB 的堆节点。`libs/skew_heap.h` 提供可合并堆，比较函数返回 -1 表示第一个参数应更靠前，因此“stride 更小”返回 -1，堆根即 stride 最小的进程。

| 操作 | 关键步骤 |
|---|---|
| 入队 | `skew_heap_insert(rq->lab6_run_pool, &proc->lab6_run_pool, comp)`；时间片为 0 或越界时重置为 `max_time_slice`；`proc->rq = rq`；`proc_num++` |
| 出队 | `skew_heap_remove(...)`；`proc->rq = NULL`；`proc_num--` |
| 选择 | 空堆返回 `NULL`；否则取根进程，`lab6_stride += BIG_STRIDE / priority` 后返回 |
| 节拍 | `time_slice` 减一，减到 0 时置 `need_resched` |

stride 的更新放在 `pick_next()` 中、进程还在堆里时完成。`schedule()` 随后的 `dequeue()` 是“按节点指针摘除并合并左右子树”，不依赖堆序，因此先更新是安全的；若把更新挪到别处，容易漏记或重复记账。时间片与 RR 相同，每个被选中的进程最多连续运行 5 个节拍。

Stride 不使用 `run_link` 这个链表节点，因此 `enqueue` 不对它做断言：标准用例中的进程经由框架入队，节点一定独立；而评测自测直接用栈上的 mock 进程调用回调，这些进程没有初始化 `run_link`。

#### 4.3.3 整数溢出与边界情况

`lab6_stride` 是 `uint32_t`，会回绕。直接比较两个无符号数，会把刚回绕到小数值的进程误判为“最应该运行”。因此比较器使用有符号差值：

```c
int32_t delta = (int32_t)(p->lab6_stride - q->lab6_stride);
return delta > 0 ? 1 : (delta == 0 ? 0 : -1);
```

正确性依赖一个不变量：任意两个可运行进程的 stride 之差不超过当前最大步长 `PASS_MAX`。初始时所有 stride 相等；若某次选择前极差不超过 `PASS_MAX`，被选中者是最小值 `m`，加上 `pass ≤ PASS_MAX` 后不超过 `m + PASS_MAX`，其余进程的 stride 都不小于 `m`，所以新极差仍不超过 `PASS_MAX`。于是差值始终落在 `[-PASS_MAX, PASS_MAX]` 内，有符号解释不会溢出，回绕后的方向仍然正确。

`BIG_STRIDE` 取 `0x7FFFFFFF`：一方面它是 32 位有符号数的上限，保证差值不溢出；另一方面对任意合法优先级（≥1）都能保证 `pass ≥ 1`，stride 不会停滞。指导书中的 16 位示例同理：`98 - 65535` 按有符号 16 位解释为 99，方向与理论一致。

边界处理：空堆时 `pick_next` 返回 `NULL`；重复入队由 `proc->rq` 断言拦截；`time_slice` 为 0 或越界时在入队时归一化；`priority` 为 0 时兜底为 1，避免除零；`idleproc` 从不入队，由框架特判。评测自测覆盖了空堆、入队与出队计数、选择最小 stride 与时间片耗尽，输出 `[Test Stride Scheduler] PASS`。

#### 4.3.4 Spec 与 Prompt

模块三的提示词同样采用四段式：

| 组成 | 内容 |
|---|---|
| `[PROMPT]` | 指明只改 `default_sched_stride.c`，不改框架、PCB 与评测；保留 `//lab6 function3` 标记，并把 `YOUR CODE` 换成学号 |
| `[RELY]` | 给出 `sched_class`、`run_queue`、`proc_struct` 的真实字段，`skew_heap.h` 的比较语义，以及 `schedule()` 的调用顺序与断言 |
| `[GUARANTEE]` | 规定六个函数的签名、`stride_sched_class` 的名称，以及比较器必须处理 32 位回绕的约束 |
| `[SPECIFICATION]` | 用 Pre-Condition 与 Post-Condition 描述五个回调，并展开空堆、重复入队、零优先级、时间片越界与回绕比较等分支 |

其中“比较器必须用有符号差值”“`init` 需要自己设置 `max_time_slice`”“`pick_next` 不得出队”三条，是提示词里最容易被 AI 忽略、又直接决定自测能否通过的约束，因此在规格中单独列出。

完整提示词见[功能模块三：Stride Scheduling](prompt.md#module-3-stride)。

#### 4.3.5 实现迭代与验证过程

实现分两版：第一版让六个函数能编译、能让内核启动；第二版补齐断言、`priority == 0` 兜底与注释。验证分四步：

1. **编译**：`make -j4` 通过，生成 `bin/ucore.img`。
2. **评测**：`make grade` 输出 `[Test RR Scheduler] PASS` 与 `[Test Stride Scheduler] PASS`；修复 EOT 钩子后总分 60/60（见第 5.2 节）。
3. **运行**：在隔离副本中把 `sched_init()` 的绑定临时改为 `stride_sched_class`，运行 `priority`，得到 `sched class: stride_scheduler`、`sched result: 1 1 2 2 3`、`all user-mode processes have quit.`、`init check memory pass.`。
4. **比例**：在 `pick_next()` 中临时计数，8 s 窗口下优先级 1..5 的进程被选中次数为 13/23/33/43/53，即 `10 × priority + 3`（见第 5.3 节）。

过程中明确的取舍有三点：`stride_init()` 必须显式设置 `max_time_slice`，因为自测从全零队列开始；`enqueue()` 不对 `run_link` 做断言，因为自测的 mock 进程没有初始化该节点；`pick_next()` 的 stride 更新必须发生在出队之前，否则记账与后续选择会对不上。

#### 4.3.6 优先级比例与调度结果分析

**理论。** 设窗口内虚拟时间推进量为 `V`，进程 i 每次被选中时 stride 增加 `pass_i = BIG_STRIDE / p_i`。由于所有进程的 stride 始终彼此接近，进程 i 被选中的次数 `n_i ≈ V / pass_i ∝ p_i`；每次选中的时间片又相同（5 个节拍），所以 CPU 时间正比于优先级。

**实测。** 8 s 窗口下 `priority` 的 5 个子进程（优先级 1..5）被选中次数如下：

| 优先级 | 1 | 2 | 3 | 4 | 5 |
|---|---|---|---|---|---|
| 被选中次数 | 13 | 23 | 33 | 43 | 53 |

数据严格满足 `picks = 10 × priority + 3`。线性斜率 10 正比于优先级；常数 3 来自启动阶段——初始所有进程的 stride 都是 0，先各拿几个配额之后才进入稳态，这部分与优先级无关，窗口越长占比越小。

**acc 数据。** 同一轮 8 s 运行里 `acc` 的比例为 `1 : 2.22 : 2.68 : 3.50 : 4.34`；2 s 窗口为 `1 : 1.47 : 2.01 : 2.48 : 2.94`。窗口从 2 s 拉长到 8 s，比例明显向 `1 : 2 : 3 : 4 : 5` 收敛，与“常数项被摊薄”的解释一致。短窗口下比例被压向 1，也解释了指导书样例（2 s）中 316000/460000/620000/788000/944000 同样不是严格的 1:2:3:4:5。

**结论与局限。** Stride 调度器满足可控性（长时间运行时 CPU 份额正比于优先级）与确定性（给定初始 stride 与优先级，调度序列可复现）；有符号差值比较解决了 32 位回绕，`BIG_STRIDE = 0x7FFFFFFF` 同时满足“不溢出”与“pass ≥ 1”。局限在于：斜堆不保证相同 stride 的稳定顺序；启动阶段的常数项在高精度测量下需要更长窗口；若把时间片也按优先级缩放，需要重新推导极差上界，本实验未采用。

## 五、测试与验证

### 5.1 编译与内核启动

`make clean && make -j4` 退出码为 0，生成 `bin/ucore.img`（约 676 KB）。QEMU 启动后，串口依次输出内存管理自检（`check_alloc_page() succeeded!`、`check_pgdir() succeeded!`、`check_vmm() succeeded.`）、`sched class: RR_scheduler` 与 `++ setup timer interrupts`，随后 `kernel_execve: pid = 2` 进入用户程序，说明调度框架、页表与陷阱入口均正常。

### 5.2 Round Robin 与 Stride 自动评测

在独立评测副本执行 `timeout 120s make grade`，make 退出 0。新评分副本为 `/tmp/lab6_grade.tBJ9NL`，关键输出：

```text
Grading copy: /tmp/lab6_grade.tBJ9NL
lab6 injection complete
priority:                (4.1s)
  -check result:                               -RR Scheduler:                             OK
  -Stride Scheduler:                         OK
OK
  -check output:                             OK
Total Score: 60/60
```

原版脚本在 `sched_init()` 后注入两类 mock，仍默认用 RR 运行 `priority`。分值为 RR10、Stride10、用户输出30、启动10；它不校验 Stride 长期比例、动态窗口或大优先级，因此另做真正的 Stride 运行与 S01/S02 专项。

联合验收首次在沙箱内因 QEMU 无法创建 GDB socket 失败，客户机未启动；获准后以上述原逻辑重跑成功。程序完成后的 `EOT: kernel seems ok.` 为 DEBUG_GRADE 预期终止钩子。日志见验收证据目录的 `grade-lab6.log` 及评分副本 `.priority.log`。

S01/S02 独立专项在宿主和 RV64 均通过：原 A/B/C 序列不再形成环；跨 UINT32_MAX、半圈边界、1001 次选择后的唤醒、30000 次动态操作（161 次 base 回绕）、1～6 长期比例及极端参数的正步长均得到验证。原版工具与断言未修改。


### 5.3 用户程序与优先级测试

下表为联合验收记录，按子进程 pid3～7（普通比例用例权重1～5）排列：

| 算法/窗口 | pid3 | pid4 | pid5 | pid6 | pid7 | sched result |
|---|---|---|---|---|---|---|
| RR，原2秒 | 912000 | 924000 | 956000 | 956000 | 944000 | 1 1 1 1 1 |
| RR，诊断8秒 | 3820000 | 3856000 | 3836000 | 3856000 | 3828000 | 1 1 1 1 1 |
| Stride，原2秒 | 488000 | 716000 | 968000 | 1204000 | 1436000 | 1 1 2 2 3 |
| Stride，诊断8秒 | 1428000 | 2640000 | 3852000 | 5048000 | 6240000 | 1 2 3 4 4 |
| Stride，全部权重3，8秒 | 3808000 | 3812000 | 3788000 | 3784000 | 3828000 | 1 1 1 1 1 |

普通 Stride 8秒归一约 `1:1.85:2.70:3.53:4.37`；同权最大/最小约1.012。原程序按启动以来墙钟时间结束，初始默认优先级收费、50ms时间片及启动时序影响短窗，不能要求严格等比。

联合只读探针还验证父优先级3、两子进程分别设UINT32_MAX和0时状态独立；父之后依次提交0、1、BIG、BIG+1、UINT32_MAX，得到存储值`1/1/BIG/BIG+1/UINT32_MAX`，对应pass为`M/M/1/1/1`。逐次gettime单调，wait退出码正确，运行者不驻留等待队列。回收后记录`queue=0 schedule_checks=25 tick_checks=79`，验证idle回退及实际队列/tick协作。

### 5.4 Lab5 历史功能回归

```bash
timeout=6 timeout 180s make grade-lab5
```

`/tmp/lab5_grade.fkcgjb` 的13个原用例（badsegment、divzero、softint、faultread、faultreadkernel、hello、testbss、pgdir、yield、badarg、exit、spin、forktest）均为 `check result OK`、`check output OK`，总分 **130/130**，make退出0。记录位于最终验收目录`grade-lab5.log`。创建/退出、wait、用户异常、页表查看和原系统调用通过对应判据。

`timeout=6`是原脚本读取的环境参数，仅调整QEMU的`ulimit -t`，保留评分逻辑和断言；每项约6.9～7.0秒。本轮没有完整运行默认90秒×13配置。脚本先构建、后追加DEBUG_GRADE选项，trap对象可能不重编，因而等待资源时限；未为此改Makefile或脚本。

原稿4.2.5及旧5.4中的130/130属于成员先期记录，所述GDB适配与具体日期待原记录者核对。以上2026-12-13结果是修复后重新执行的独立证据。`init check memory pass`包含进程树/计数检查，但物理页差只打印，不能据此证明长期无泄漏；当前分支也不据历史另一阶段的COW文档申报COW验收。

## 六、实验总结与收获

### 6.1 实验知识点与操作系统原理的联系及差异

调度类把“调度策略”从“调度机制”中分离出来，这与操作系统原理中“策略与机制分离”的思想一致：`schedule()` 负责上下文切换与临界区，`sched_class` 负责选谁。原理课上讨论的 RR、优先级调度与多级反馈队列，在本实验中体现为同一框架下可替换的五个回调。

差异在于：课堂上的调度算法通常假设进程到达时间与运行时间已知，便于计算周转时间；真实内核只能看到当前可运行队列与时间片，必须在中断上下文中以 O(1) 或 O(log n) 完成选择。Stride 用虚拟时间把“优先级比例”转化为“最小 stride 优先”，与 CFS 的 vruntime 思路相通，但实现上使用斜堆而不是红黑树。

### 6.2 原理中重要但本实验未涉及的知识点

实验未涉及多核（SMP）下的每 CPU 运行队列与负载均衡、实时调度（截止时间与优先级继承）、优先级反转与优先级天花板、调度器的能耗感知，以及 CFS 的组调度与带宽控制。这些在原理中占有重要位置，但单核 ucore 实验无法覆盖。

### 6.3 AI 协作开发的经验

- 四段式提示词（目标、可依赖、交付接口、可检验规格）显著降低了 AI 生成代码的返工率。把“空队列返回 NULL”“只选不出队”“时间片在入队时分配”写成可检查的规格，比自然语言描述有效。
- AI 容易忽略框架的隐式契约，例如 `enqueue` 之前 `proc->rq` 必须为空、`init` 需要自己设置 `max_time_slice`、`pick_next` 不能提前出队。这些必须对着框架的断言逐条核对。
- 验证要以真实输出为准：先让两个调度类的自测通过，再跑真实用户程序观察行为，最后看整机评测；不能因为“编译通过”就认为实现正确。
- 报告与提示词需要同步维护，否则事后补写时容易丢失当时的取舍理由，例如 `BIG_STRIDE` 的取值依据与回绕比较的推导。
