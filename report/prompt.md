> 记录说明（2026-12-14收尾）：下列三个模块保留原始Prompt原文及成员归属。模块三中“任意32位回绕”和“必须int32差值”等表述属于修复前规格；2026-12-13的S01/S02后续修复以活动窗口、入队对齐和有效权重饱和为当前约定，相关队列状态和验证结果见[实验报告](report.md)第4.1.3节和第5节。本次仅补这段版本说明，不改写原Prompt，也不编造事后生成过程。

<a name="module-1-framework"></a>

# 功能模块一：调度器框架准备、代码更新与理解

**负责人：** 2411326-张晨旭

## 调度框架、进程控制块与系统调用

### [PROMPT]

**任务：** 在 Lab5 已有代码的基础上，补全 Lab6 的公共调度框架：进程控制块字段、时钟中断节拍委派、`sched.c` 的调度类框架，以及两个与调度相关的新系统调用。

**操作要求：**

- 必须修改项目中的实际文件，而不是仅展示代码。
- 在 `//lab6 function1-1`、`//lab6 function1-2` 等标记位置完成实现，保留实验标记，并将 `YOUR CODE` 替换为 `2411326`。
- 修改范围限定为 `kern/process/proc.[ch]`、`kern/trap/trap.c`、`kern/schedule/sched.[ch]`、`kern/schedule/default_sched.h`、`kern/init/init.c`、`kern/syscall/syscall.c`、`libs/unistd.h`、`user/libs/syscall.[ch]`。
- 不修改 `default_sched.c`、`default_sched_stride.c` 这两个算法文件，不修改评测脚本与测试程序。
- 不执行 Git 写操作。

**输出要求：** 按下面的依赖信息、接口清单与行为规格完成实现，编译并启动内核，确认调度框架可以分别驱动 RR 与 Stride 两个调度类。

### [RELY]

依赖以下已有结构：

- `struct proc_struct`：`state`、`need_resched`、`rq`、`run_link`、`time_slice`、`lab6_run_pool`、`lab6_stride`、`lab6_priority`。
- `struct sched_class`：`name`、`init`、`enqueue`、`dequeue`、`pick_next`、`proc_tick`。
- `struct run_queue`：`run_list`、`proc_num`、`max_time_slice`、`lab6_run_pool`。
- `MAX_TIME_SLICE = 5`；`sched_init()` 由 `init.c` 在 `proc_init()` 之前调用。

现有代码的行为：

- `schedule()` 在 Lab5 中直接扫描全局进程链表，Lab6 需要改为通过调度类选择。
- 时钟中断入口为 `IRQ_S_TIMER`，每 100 tick 打印一次节拍数。
- 用户态系统调用通过 `syscall()` 分派，编号定义在 `libs/unistd.h`。

### [GUARANTEE]

必须实现：

```c
static struct proc_struct *alloc_proc(void);
void interrupt_handler(struct trapframe *tf);   /* IRQ_S_TIMER 分支 */
void sched_init(void);
void wakeup_proc(struct proc_struct *proc);
void schedule(void);
void sched_class_proc_tick(struct proc_struct *proc);
static int sys_gettime(uint64_t arg[]);
static int sys_lab6_set_priority(uint64_t arg[]);
void lab6_set_priority(uint32_t priority);
```

同时保证 `default_sched.h` 声明 `default_sched_class` 与 `stride_sched_class`，使框架可以在不改动调用点的情况下切换调度类。

### [SPECIFICATION]

#### alloc_proc

**Pre-Condition：** 物理内存与 `kmalloc` 已初始化。

**Post-Condition：** 新 PCB 的调度字段处于确定状态：`rq == NULL`、`run_link` 自环、`time_slice == 0`、斜堆节点三个指针为 `NULL`、`lab6_stride == 0`、`lab6_priority == 1`。

**Requirements：** 不能删除或改写前序实验对其他字段的初始化；不能提前把进程加入运行队列。

#### interrupt_handler（IRQ_S_TIMER）

**Pre-Condition：** 时钟中断已使能，`clock_set_next_event()` 可用。

**Post-Condition：** 设置下一次时钟事件、`ticks` 增一；`current != NULL` 时调用 `sched_class_proc_tick(current)`；每 100 tick 打印一次。

**Requirements：** 不在中断处理中直接实现某种调度算法；不能丢失其他中断原因的处理。

#### sched_init

**Pre-Condition：** `init.c` 在 `proc_init()` 之前调用。

**Post-Condition：** `sched_class` 绑定 `default_sched_class`，`rq->max_time_slice = MAX_TIME_SLICE`，调度类 `init` 被调用，串口打印调度类名称。

#### wakeup_proc / schedule

**Pre-Condition：** 进程状态合法；`schedule()` 在关中断后执行。

**Post-Condition：** `wakeup_proc()` 把进程置为 `PROC_RUNNABLE`，非 `current` 时入队；`schedule()` 先入队仍可运行的 `current`，再选择、出队下一个进程，队列为空时回退 `idleproc`，仅当 `next != current` 时切换。

**Requirements：** 入队、选择、摘除与切换在同一临界区完成；正在运行的进程不属于等待队列。

#### sys_gettime / sys_lab6_set_priority

**Pre-Condition：** 由用户态通过 `SYS_gettime = 17`、`SYS_lab6_set_priority = 255` 调用。

**Post-Condition：** `sys_gettime()` 返回 `ticks * 10`（毫秒）；`sys_lab6_set_priority()` 把 0 归一化为 1 后写入 `current->lab6_priority`，并打印 `set priority to N`。

#### 测试与验证

1. `make -j4` 编译通过，QEMU 启动到用户态。
2. `make grade` 中两个调度类的自测都能被调用，`priority` 程序正常打印优先级。
3. 串口输出 `sched class: RR_scheduler`；临时把绑定换成 `stride_sched_class` 后输出 `sched class: stride_scheduler`。
4. 保存实际命令与关键输出。

本次仅完成上述框架代码与验证工作。

---

<a name="module-2-round-robin"></a>

# 功能模块二：Round Robin（RR）时间片轮转调度算法的实现与验证

**负责人：** 2411566-罗晟皓

## Round Robin 时间片轮转调度算法实现

### [PROMPT]

**任务：** 修改 `code/kern/schedule/default_sched.c`，实现完整的 Round Robin（RR）时间片轮转调度模块，并将其接入现有的进程调度框架。

**操作要求：**

- 必须在项目中修改实际文件，而不是仅展示代码。
- 在 `//lab6 function2 YOUR CODE` 标记位置完成实现，保留实验标记，并将 `YOUR CODE` 替换为 `2411566`。
- 保留已有代码及接口定义，正式源码修改范围仅限于 `default_sched.c`。
- 不修改公共调度框架、进程控制块、时钟中断处理、Stride 调度器及原版评测逻辑。
- 不执行 Git 写操作。

**输出要求：** 根据下面提供的依赖信息、接口清单及行为规格完成代码实现，并进行编译、运行和边界测试，汇报实际修改内容和测试结果。

### [RELY]

依赖以下已有数据结构及其相关字段：

- `struct run_queue`：`run_list`、`proc_num`、`max_time_slice`。
- `struct proc_struct`：`state`、`run_link`、`rq`、`time_slice`、`need_resched`。
- `struct sched_class`：`name`、`init`、`enqueue`、`dequeue`、`pick_next`、`proc_tick`。

可使用的已有接口：

```c
list_init()
list_add_before()
list_del_init()
list_next()
list_empty()
le2proc()
assert()
```

相关定义及实现位于：

```text
code/kern/schedule/sched.h
code/kern/schedule/sched.c
code/kern/schedule/default_sched.h
code/kern/process/proc.h
code/kern/process/proc.c
code/libs/list.h
```

现有调度框架具有以下行为：

- `sched_init()` 默认选择 `default_sched_class`，并设置 `max_time_slice`，当前 `MAX_TIME_SLICE` 为 5。
- 新建进程的 `rq` 初始化为 NULL，`run_link` 初始化为独立链表节点，`time_slice` 初始化为 0。
- `schedule()` 将仍处于可运行状态的当前进程重新加入队列，选择下一进程并将其出队，随后执行必要的上下文切换。
- 正在运行的进程不属于等待运行队列。
- 公共调度框架负责空闲进程的特殊处理以及调度操作的临界区保护。
- 时钟中断通过 `sched_class_proc_tick()` 调用当前调度类的节拍处理接口。

以上下文应与工程中的实际代码保持一致。

### [GUARANTEE]

必须实现以下接口：

```c
static void RR_init(struct run_queue *rq);

static void RR_enqueue(struct run_queue *rq,
                       struct proc_struct *proc);

static void RR_dequeue(struct run_queue *rq,
                       struct proc_struct *proc);

static struct proc_struct *
RR_pick_next(struct run_queue *rq);

static void RR_proc_tick(struct run_queue *rq,
                         struct proc_struct *proc);
```

同时定义：

```c
struct sched_class default_sched_class;
```

调度类名称为 `RR_scheduler`，将五个函数分别绑定到对应的函数指针。

允许根据需要添加模块内部的 static 辅助函数，但不得改变现有公开接口和数据结构。

### [SPECIFICATION]

#### RR_init

**Pre-Condition：** rq 指向有效的待初始化运行队列，最大时间片已经由公共调度框架设置。

**Post-Condition：** 运行队列被初始化为空的循环双向链表，队列进程数量为零。

**Requirements：** 保留已有的最大时间片配置，不改变其他调度参数。

#### RR_enqueue

**Pre-Condition：** 待入队进程不属于任何运行队列，其链表节点已经初始化且未连接至其他链表。

**Post-Condition：** 进程被加入运行队列尾部，进程的队列归属指向当前运行队列，队列进程数量增加一。

**Case 1：** 当进程的剩余时间片小于或等于零，或者超过运行队列允许的最大时间片时，将其时间片恢复为最大时间片。

**Case 2：** 当进程具有合法且尚未耗尽的剩余时间片时，保留该剩余时间片。

**Case 3：** 当进程已经入队或其链表节点未脱离其他链表时，通过断言检测违反前置条件的情况，避免重复入队造成链表损坏。

**Requirements：**

- 保持先入先出的队列顺序。
- 保证 `run_link`、`rq` 与 `proc_num` 的状态一致。
- 不负责实际的进程上下文切换。

#### RR_dequeue

**Pre-Condition：** 目标进程已经位于指定运行队列中，队列进程数量大于零。

**Post-Condition：** 目标进程从运行队列中移除，其链表节点恢复为独立状态，队列归属置为 NULL，队列进程数量减少一。

**Case 1：** 移除普通节点时，保持剩余进程的相对顺序不变。

**Case 2：** 移除最后一个进程时，运行队列恢复为空链表，队列进程数量为零。

**Case 3：** 对未入队进程、错误的队列归属及非法计数等情况进行断言检查，防止链表损坏和计数下溢。

**Requirements：** 不改变被移除进程的剩余时间片。

#### RR_pick_next

**Pre-Condition：** 运行队列已经初始化，链表及进程计数处于一致状态。

**Post-Condition：** 返回下一待运行进程，不改变运行队列的任何状态。

**Case 1：** 运行队列为空时，返回 NULL。

**Case 2：** 运行队列非空时，返回位于队首的进程。

**Requirements：** 只负责选择进程，不负责将其出队或执行上下文切换。

#### RR_proc_tick

**Pre-Condition：** proc 指向当前正在运行的有效进程。

**Post-Condition：** 正确更新当前进程的剩余时间片，并在时间片耗尽时设置重新调度标记。

**Case 1：** 剩余时间片大于零时，每次调用消耗一个单位的时间片。

**Case 2：** 剩余时间片减少至零时，将 `need_resched` 设置为 1。

**Case 3：** 剩余时间片已经为零时，不再继续递减，并保持重新调度请求。

**Requirements：**

- 不清除已有的重新调度请求。
- 不直接调用 `schedule()`。
- 不在节拍处理过程中重新分配时间片。
- 不要求正在运行的进程处于等待运行队列中。

#### default_sched_class

正确注册调度类名称和五个调度接口，使现有公共调度框架能够通过统一的函数指针调用 RR 调度算法。

#### 测试与验证

完成代码实现后：

1. 使用本机已有的 RISC-V 工具链及 QEMU，完成内核编译、链接和启动验证。
2. 检查空队列、单进程、多进程 FIFO 顺序、重复入队与出队防护、时间片保留与恢复、连续时钟节拍等边界情况。
3. 使用已有的 `yield`、`spin`、`forktree`、`waitkill`、`matrix` 等用户程序，验证主动让出 CPU、时间片耗尽后的调度、进程退出与阻塞唤醒。
4. 执行原版 `make grade` 和 `make grade-lab5`。若评测因其他尚未实现的调度接口而无法执行，记录具体原因，并在独立测试副本中进行 RR 专项验证。
5. 不修改原版评测断言，不添加虚假的调度器实现。临时测试代码和调试代码不得进入正式源码。
6. 保存实际测试命令、关键输出和测试结论。
7. 检查最终 Git diff，确认正式源码修改范围符合要求。

本次仅完成上述代码开发和测试工作，暂不编写实验报告，不进行提交或推送。

---

<a name="module-3-stride"></a>

# 功能模块三：Stride Scheduling 调度算法的实现与验证

**负责人：** 2413042-郭桦

## Stride Scheduling 调度算法实现

### [PROMPT]

**任务：** 修改 `code/kern/schedule/default_sched_stride.c`，实现完整的 Stride Scheduling 调度模块，并接入现有的进程调度框架。

**操作要求：**

- 必须在项目中修改实际文件，而不是仅展示代码。
- 在 `//lab6 function3` 标记位置完成实现，保留实验标记，并将 `YOUR CODE` 替换为 `2413042`。
- 正式源码修改范围仅限于 `default_sched_stride.c`。
- 不修改公共调度框架、进程控制块、时钟中断处理、RR 调度器及原版评测逻辑。
- 不执行 Git 写操作。

**输出要求：** 根据下面的依赖信息、接口清单与行为规格完成代码实现，并进行编译、评测与运行验证，汇报实际修改内容和测试结果。

### [RELY]

依赖以下已有数据结构：

- `struct run_queue`：`proc_num`、`max_time_slice`、`lab6_run_pool`。
- `struct proc_struct`：`lab6_run_pool`、`lab6_stride`、`lab6_priority`、`time_slice`、`rq`、`need_resched`。
- `struct sched_class`：`name`、`init`、`enqueue`、`dequeue`、`pick_next`、`proc_tick`。

可使用的已有接口：

```c
skew_heap_init()
skew_heap_insert()
skew_heap_remove()
le2proc()
list_init()
assert()
```

比较函数约定：返回 -1 表示第一个参数应排在前面，0 表示相同，1 表示应排在后面。

现有调度框架的行为：

- `sched_init()` 绑定 `default_sched_class`，并把 `max_time_slice` 设为 `MAX_TIME_SLICE`（5）。
- `schedule()` 先入队仍可运行的 `current`，再 `pick_next()`、`dequeue(next)`，队列为空时回退 `idleproc`。
- `enqueue` 被调用时 `proc->rq == NULL`；`dequeue` 被调用时 `proc->rq == rq`。
- `pick_next()` 只负责选择，不负责出队。
- 时钟中断通过 `sched_class_proc_tick()` 调用调度类的 `proc_tick`。

### [GUARANTEE]

必须实现：

```c
static int proc_stride_comp_f(void *a, void *b);
static void stride_init(struct run_queue *rq);
static void stride_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void stride_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *stride_pick_next(struct run_queue *rq);
static void stride_proc_tick(struct run_queue *rq, struct proc_struct *proc);
```

同时定义 `struct sched_class stride_sched_class`，名称为 `stride_scheduler`，五个函数指针分别绑定上述实现。

允许添加模块内部的 static 辅助函数（如计算步长），但不得改变公开接口与数据结构。

### [SPECIFICATION]

#### proc_stride_comp_f

**Pre-Condition：** 两个参数分别指向进程内嵌的斜堆节点。

**Post-Condition：** 返回两个进程 stride 的大小关系，且对任意 32 位回绕情况都正确。

**Case 1：** 两个 stride 的差值在 `[-PASS_MAX, PASS_MAX]` 内时，用有符号差值判断方向。

**Case 2：** stride 已经回绕时，不能直接比较 `uint32_t` 大小，必须比较 `(int32_t)(a - b)`。

**Requirements：** 比较函数不能修改任何进程状态。

#### stride_init

**Pre-Condition：** rq 指向有效的运行队列。

**Post-Condition：** 斜堆根为 `NULL`，`proc_num == 0`，`max_time_slice == MAX_TIME_SLICE`。

**Requirements：** 不能依赖调用方预先设置时间片上限，因为自测会从全零队列直接调用 `init`。

#### stride_enqueue

**Pre-Condition：** `proc->rq == NULL`；进程尚未在堆中。

**Post-Condition：** 进程插入斜堆，`proc->rq = rq`，`proc_num` 加一。

**Case 1：** `time_slice <= 0` 或超过 `max_time_slice` 时重置为 `max_time_slice`。

**Case 2：** 进程已经入队（`proc->rq != NULL`）时触发断言，避免重复插入破坏堆结构。

**Requirements：** 不对 `run_link` 做断言（Stride 不使用该节点，自测的 mock 进程也未初始化它）。

#### stride_dequeue

**Pre-Condition：** `proc->rq == rq`，`proc_num > 0`。

**Post-Condition：** 节点从斜堆摘除，`proc->rq = NULL`，`proc_num` 减一；空堆时根为 `NULL`。

**Requirements：** 不改变进程的剩余时间片。

#### stride_pick_next

**Pre-Condition：** 运行队列已初始化。

**Post-Condition：** 返回 stride 最小的进程，并把它的 stride 增加 `BIG_STRIDE / priority`；空堆返回 `NULL`。

**Case 1：** 空堆返回 `NULL`，由框架回退到 `idleproc`。

**Case 2：** `priority == 0` 时按 1 计算，避免除零。

**Requirements：** 只选择、不出队；stride 更新必须在框架调用 `dequeue` 之前完成。

#### stride_proc_tick

**Pre-Condition：** proc 指向当前正在运行的进程。

**Post-Condition：** `time_slice` 大于零时减一；减到零时把 `need_resched` 置为 1。

**Requirements：** 不直接调用 `schedule()`；不清除已有的重新调度请求。

#### stride_sched_class

正确注册名称 `stride_scheduler` 与五个函数指针，使 `sched_init()` 只需更换一行绑定即可切换到 Stride。

#### 测试与验证

1. 使用本机 RISC-V 工具链与 QEMU 完成编译、链接与启动。
2. 执行原版 `make grade`，确认输出 `[Test Stride Scheduler] PASS`。
3. 在隔离副本中把默认调度类切换到 Stride，运行 `priority`，记录各子进程的 `acc` 与 `sched result`。
4. 检查边界情况：空堆、重复入队、时间片越界、零优先级、stride 回绕比较。
5. 不修改评测断言与测试程序；临时计数、调试输出不得进入正式源码。
6. 保存实际命令、关键输出与结论。

本次仅完成上述代码开发与验证工作。

---

<a name="module-4-challenge1"></a>

# 功能模块四：Challenge 1 多种调度算法的实现与定量分析

**负责人：** 2411566-罗晟皓

## 1. 五种基本进程调度算法的实现与验证

### [PROMPT]

**任务：**

在当前 NKU-OS-2026fall-lab6-challenge 工程中，基于已有的 uCore 调度框架，实现以下五种进程调度算法。

| LAB6_SCHED | 调度算法 | 新增文件 |
|---|---|---|
| 8 | FIFO 先来先服务 | default_sched_fifo.c |
| 9 | 非抢占式优先级调度 | default_sched_priority_np.c |
| 10 | 抢占式优先级调度 | default_sched_priority_p.c |
| 11 | 优先级时间片轮转调度 | default_sched_priority_rr.c |
| 12 | Lottery 彩票调度 | default_sched_lottery.c |

上述文件均位于 code/kern/schedule/。

同时完成以下接入工作：

- 在 challenge_sched.h 中声明新增调度类。
- 在 sched.c 的 sched_init() 中扩展 LAB6_SCHED 的选择逻辑。
- 在 user/chal1.c 的 sched_names[] 中补充对应的算法名称。

**操作要求：**

1. 必须在工程中修改实际文件。
2. 充分复用现有调度框架与公共队列操作，保持代码简洁，避免不必要的重复实现。
3. 保留已有编号 0～7 的调度算法及其行为，默认调度算法仍为 RR。
4. 不修改已有六种扩展调度算法、RR、Stride、原版评测脚本及评测断言。
5. 本轮暂不调整正式实验负载、数据采集方式和统计指标。
6. 不修改 report.md、prompt.md，不执行 Git 写操作。

**输出要求：**

根据以下依赖、接口和行为规格完成开发，进行编译、启动、算法专项测试及原版回归评测，汇报实际修改内容和验证结果。

### [RELY]

依赖已有工程中的以下文件：

```text
code/kern/schedule/sched.h
code/kern/schedule/sched.c
code/kern/schedule/default_sched.c
code/kern/schedule/challenge_sched.h
code/kern/schedule/challenge_sched_common.h
code/kern/process/proc.h
code/kern/process/proc.c
code/libs/list.h
code/user/chal1.c
```

已有数据结构及字段：

- struct run_queue：run_list、proc_num、max_time_slice。
- struct proc_struct：run_link、rq、state、time_slice、need_resched、lab6_priority。
- struct sched_class：name、init、enqueue、dequeue、pick_next、proc_tick。

可复用的公共接口：

- c1_list_init()
- c1_list_enqueue()
- c1_list_dequeue()
- list_next()
- list_empty()
- le2proc()
- assert()

已有调度框架满足以下条件：

1. 当前运行进程不属于就绪队列。
2. schedule() 负责当前可运行进程的重新入队、下一进程的选择与出队以及上下文切换。
3. 公共框架负责 idleproc 的特殊处理和调度临界区保护。
4. 时钟中断通过 sched_class_proc_tick() 调用调度类的 proc_tick()。
5. MAX_TIME_SLICE 当前为 5，每个时钟节拍为 10 ms。
6. lab6_priority 默认为 1，优先级数值越大表示优先级越高，零值按照 1 处理。
7. sched_init() 通过 LAB6_SCHED 在编译期选择调度算法。

以上依赖以工程中的实际定义为准。

### [GUARANTEE]

新增以下五个调度类：

```c
struct sched_class fifo_sched_class;
struct sched_class priority_np_sched_class;
struct sched_class priority_p_sched_class;
struct sched_class priority_rr_sched_class;
struct sched_class lottery_sched_class;
```

每个调度类必须提供以下五个回调接口，其中 prefix 代表对应的算法前缀。

```c
static void prefix_init(struct run_queue *rq);

static void prefix_enqueue(struct run_queue *rq,
                           struct proc_struct *proc);

static void prefix_dequeue(struct run_queue *rq,
                           struct proc_struct *proc);

static struct proc_struct *
prefix_pick_next(struct run_queue *rq);

static void prefix_proc_tick(struct run_queue *rq,
                             struct proc_struct *proc);
```

允许直接复用具有相同函数签名和行为的公共函数。

正确注册五个调度类，保证内核能够通过 LAB6_SCHED=8..12 分别选择对应算法，并使用户态测量程序能够正确识别算法名称。

### [SPECIFICATION]

#### 1. 公共队列操作

**init：**

- Pre-Condition：rq 指向有效运行队列。
- Post-Condition：就绪队列为空，proc_num 为零，保留已有最大时间片配置。

**enqueue：**

- Pre-Condition：进程尚未属于任何运行队列，其 run_link 已完成初始化。
- Post-Condition：进程加入队尾，正确维护 rq、run_link 和 proc_num。
- 对重复入队等非法操作进行断言检查。

**dequeue：**

- Pre-Condition：进程属于目标运行队列。
- Post-Condition：进程脱离队列，run_link 恢复独立状态，rq 置为 NULL，proc_num 减一。
- 保持其余进程的相对顺序。

**pick_next：**

- 空队列返回 NULL。
- 非空队列返回符合当前调度策略的进程。
- 不直接移除进程，不执行上下文切换。

**proc_tick：**

- 正确处理当前运行进程的调度行为。
- 不直接调用 schedule()。
- 不清除已有的 need_resched 请求。

#### 2. FIFO 先来先服务

- pick_next 始终选择就绪队列的队首进程。
- 按照进程进入就绪队列的先后顺序调度。
- proc_tick 不因时间片耗尽发起重新调度。
- 当前进程退出、阻塞或主动让出 CPU 后，才进行正常的后续调度。

#### 3. 非抢占式优先级调度

- pick_next 遍历就绪队列，选择 lab6_priority 最大的进程。
- 优先级相同时，选择最早入队的进程。
- 当前进程运行期间，即使出现更高优先级的就绪进程，也不通过时钟节拍主动抢占。
- 当前进程退出、阻塞或主动让出 CPU 后重新选择。

#### 4. 抢占式优先级调度

- pick_next 选择最高优先级进程，同优先级按照 FIFO 顺序选择。
- 每个时钟节拍检查就绪队列中是否存在优先级严格高于当前进程的进程。
- 若存在，则设置当前进程 need_resched = 1。
- 若只有相同或更低优先级进程，则不因优先级触发抢占。
- 不额外引入同优先级时间片轮转机制。

#### 5. 优先级时间片轮转调度

- 优先选择最高优先级的就绪进程。
- 同一优先级内部采用 RR 时间片轮转。
- 进程首次入队、时间片耗尽或时间片非法时，恢复最大时间片。
- 合法且尚未耗尽的剩余时间片应当保留。
- 每个时钟节拍消耗一个单位的剩余时间片。
- 时间片耗尽，或者出现更高优先级的就绪进程时，设置 need_resched = 1。
- 所有进程优先级相同时，其调度行为应与原有 RR 一致。

#### 6. Lottery 彩票调度

- 将每个就绪进程的 lab6_priority 作为其持有的彩票数量，有效票数至少为 1。
- 统计就绪队列中的总票数。
- 在总票数范围内进行随机抽取，根据累计票数确定获胜进程。
- 单次选择中，各进程获选概率应与其持有票数成正比。
- 使用适合当前内核环境的伪随机数生成方法，不依赖宿主机标准库。
- 正确处理总票数溢出、零权重、空队列和单进程等边界情况。
- 使用 64 位整数累计票数，避免票数范围超出随机数生成器的有效覆盖范围。
- 支持可复现的随机序列，并允许不同实验轮次使用不同种子。
- 采用与 RR 一致的时间片管理方式，时间片耗尽后重新抽取。
- 不需要保证每次抽取结果均匀，但应通过足够多次独立抽取验证长期比例。

#### 7. 测试与验证

完成实现后，使用本机已验证的 RISC-V 工具链和 QEMU 4.1.1 进行测试。

**（1）公共边界测试**

- 空队列与单进程。
- 多进程入队、出队及队列计数。
- 重复入队、错误出队的断言保护。
- 时间片保留、恢复及连续时钟节拍。

**（2）算法专项测试**

- FIFO：验证不同入队顺序对应的执行顺序。
- 非抢占优先级：验证最高优先级选择、同优先级 FIFO 及不主动抢占。
- 抢占优先级：验证低优先级进程运行过程中，高优先级进程到达后触发重新调度。
- 优先级 RR：验证优先级之间的抢占和同优先级内部的时间片轮转。
- Lottery：使用固定随机种子及足够大的抽样次数，验证等权重与 1:2:3:4:5 权重配置下的获选比例，报告实际抽样结果与理论比例。

专项测试应直接构造能够验证相应算法行为的进程和队列状态。注意现有 chal1.c 在子进程首次运行后才设置优先级，暂时不能仅依赖其输出证明优先级调度正确。

**（3）集成测试**

- 分别使用 LAB6_SCHED=8..12 进行干净编译和 QEMU 启动。
- 每次切换算法编号前执行 make clean，避免复用旧编译产物。
- 核对启动时的 sched class 输出及实际运行的调度算法。
- 检查普通用户进程的创建、运行、主动让出、阻塞唤醒和退出。
- 对非抢占调度算法选择能够正常结束的测试负载，避免无限忙等程序导致预期之外的测试阻塞。

**（4）回归测试**

- 恢复默认编译配置，执行原版 make grade，确认仍为 60/60。
- 不修改原版评测脚本、断言或评分逻辑。
- 临时测试代码放在独立测试副本中，避免进入正式源码。
- 执行 git diff --check，并结合 git status 检查全部修改及新增文件。

最终汇报各算法的实现方式、修改文件、专项测试结果、实际运行结果及仍然存在的问题。

本轮仅完成五种调度算法的实现与正确性验证，不开展正式性能数据采集，不编写实验报告及提示词记录，不提交或推送。

## 2. 调度算法统一测量、性能分析与集成验证

### [PROMPT]

继续在当前 NKU-OS-2026fall-lab6-challenge 工程中工作，保留上一轮已经实现并验证通过的五种调度算法。

本次授权你连续完成 Challenge 1 剩余的全部代码开发、测试框架完善、实验数据采集、统计分析、集成验证及 GitHub 提交推送工作。

无需在各阶段之间等待我的确认，遇到普通编译、运行、环境及测试问题自行定位并解决，直至全部任务完成。

主要涉及以下文件及模块：

- code/user/chal1.c
- code/user/chal_calib.c
- code/kern/process/proc.c、proc.h
- code/kern/syscall/syscall.c
- code/user/libs/ 下的相关系统调用及用户接口
- code/kern/schedule/ 下的相关调度模块
- code/tools/ 下新增必要的自动化实验及数据分析脚本
- report/challenge1/ 下存放正式实验数据、统计结果及必要的图表和复现说明

根据实际工程依赖合理调整修改范围，优先复用已有实现。

本轮暂不编写正式的 report.md 和 prompt.md，后续统一整理。

### [RELY]

当前工程已经具备以下调度算法：

| LAB6_SCHED | 算法 |
|---|---|
| 0 | RR |
| 1 | Stride |
| 2 | SJF |
| 3 | SRTF |
| 4 | HRRN |
| 5 | EDF |
| 6 | MLFQ |
| 7 | MLQ |
| 8 | FIFO |
| 9 | 非抢占式优先级 |
| 10 | 抢占式优先级 |
| 11 | 优先级时间片轮转 |
| 12 | Lottery |

已有公共接口包括：

- lab6_setjob()
- lab6_setpriority()
- lab6_schedid()
- lab6_printline()
- gettime_msec()
- do_fork()
- wakeup_proc()
- sched_class_proc_tick()

已有 PCB 字段包括：

- lab6_priority
- lab6_burst_units
- lab6_burst
- lab6_remaining
- lab6_arrival
- lab6_deadline
- lab6_level
- sleep_until

已有测试程序 chal1.c 提供 W1～W4 四种负载，chal_calib.c 提供工作量校准功能。

本机已经验证可用的实验环境：

- WSL2 Ubuntu 22.04.4
- RISC-V GCC 10.2.0
- QEMU 4.1.1
- RISC-V GDB 16.3.90
- Python 3.10
- GNU Make 4.3
- bc

沿用此前已经成功获得 make grade 60/60 的环境及工具路径。

### [GUARANTEE]

本次必须完成以下功能：

1. 完善作业参数申报及 fork 继承机制，使子进程首次进入就绪队列前具备正确的调度参数。
2. 完善统一工作负载生成和测量程序。
3. 完成工作量校准及测量误差检查。
4. 实现13种算法的自动化编译、运行和数据采集。
5. 实现原始数据合法性检查、统计指标计算及横向比较。
6. 生成完整、可复现的实验结果。
7. 完成原版评测及必要的专项回归验证。
8. 将全部有效开发成果提交并推送到远端 lab6-challenge 分支。

### [SPECIFICATION]

#### 1. 完善优先级初始化机制

现有 chal1.c 在子进程首次获得 CPU 后才调用 lab6_setpriority()，导致首次调度无法反映预设优先级。

请修正这一问题。

- 在 fork 前准备好子进程需要使用的优先级。
- 可以扩展现有作业申报接口，利用已有系统调用参数传递机制实现。
- 在 do_fork() 中完成子进程调度参数初始化，确保早于首次 wakeup_proc() 和入队操作。
- 避免子进程的申报参数长期影响父进程自身的调度属性。
- 保留原有 Lab6 用户程序和系统调用的兼容性。
- 验证首次调度时优先级已经生效。

#### 2. 完善实验负载的可比性

当前连续 fork 的过程中，父进程可能被抢占，导致不同算法下同一批进程的实际到达时间差异很大。

已有数据中，W1 的进程到达跨度在 SJF 下约为 20 ms，在 EDF 下约为 1430 ms。

请调查并解决这一问题。

保留原始 W1～W4 的工作量和分工规定的测量口径，同时增加统一释放时刻的受控对照实验，避免父进程创建速度干扰算法比较。

优先复用现有的定时释放机制，使需要同时到达的作业能够提前创建，并在统一时刻进入就绪状态。

原始负载和受控负载分别保存、明确标识，不混合统计，不擅自覆盖原始实验协议。

W2 继续采用每隔 100 ms 定时释放一个进程的方式，并记录实际释放时间与计划时间的偏差。

#### 3. 固定实验负载

**W1：长短作业混合**

- 7 个进程
- burst_ms = [100,100,200,200,400,400,800]
- 优先级全部为 1

**W2：分批到达**

- 5 个进程
- burst_ms = [200,300,400,500,600]
- 到达间隔 100 ms
- 优先级全部为 1

**W3：短作业密集**

- 8 个进程
- burst_ms = [100,100,100,100,100,100,100,1000]
- 优先级全部为 1

**W4：不同优先级作业混合**

- 8 个进程
- burst_ms = [100,150,200,250,300,400,500,600]
- priority = [1,2,3,4,5,1,2,3]

EDF 的 deadline 统一为 arrival_ms + 3 × burst_ms。

每种算法、每种负载至少完成 5 次有效重复实验。

#### 4. 工作量校准

在本机使用 chal_calib.c 进行多次独立校准，计算合理的 UNITS_PER_MS，并检查不同工作量下的换算误差。

所有算法使用同一套校准结果、编译配置、QEMU 版本和工作量生成方式。

重点排查以下问题：

- 大量负等待时间。
- 估算 CPU 利用率明显超过 100%。
- 计时粒度和工作量换算引入的系统性误差。
- 串口输出对时间测量的干扰。

保留真实测量结果，不通过截断、强制归零或人工修改数据消除误差。

#### 5. 自动化实验

编写可复用的自动化脚本，完成编号 0～12 的全部实验。

- 每次切换调度算法时进行干净编译，避免复用旧的编译产物。
- 检查实际启动的 sched class 与指定算法是否一致。
- 自动运行 chal1 测量程序并采集串口输出。
- 识别实验正常结束标记，合理控制 QEMU 的退出与超时。
- 保留原始日志、运行参数、工具版本和失败记录。
- 避免多个 QEMU 测量实例同时运行造成性能干扰。
- 支持失败配置单独重跑。
- Lottery 的不同轮次使用不同且可复现的随机种子，并记录种子。

基础实验规模：

13 种算法 × 4 种负载 × 5 次重复 = 260 轮实验。

原始进程记录应有：

13 × (7+5+8+8) × 5 = 1820 条。

受控对照实验额外单独统计。

#### 6. 原始数据与指标计算

统一原始 CSV 格式：

```csv
algo,workload,run,pid,burst_units,burst_ms,arrival_ms,start_ms,finish_ms
```

派生指标单独存储。

按每个算法、负载、轮次计算：

- 响应时间 R = start_ms − arrival_ms
- 周转时间 T = finish_ms − arrival_ms
- 等待时间 W = T − burst_ms
- 吞吐量 = 1000 × N / (max(finish_ms) − min(arrival_ms))
- 估算 CPU 利用率 = Σburst_ms / (max(finish_ms) − min(arrival_ms))
- 公平性 = 等待时间的极差及总体标准差
- 最大等待时间

每轮先对进程计算统计量，再对五轮结果计算中位数、最小值和最大值。

完整检查：

- 每轮进程数量及 PID 唯一性。
- 工作量及算法名称。
- arrival_ms ≤ start_ms ≤ finish_ms。
- 是否存在进程未完成、输出缺失或异常退出。
- 是否存在重复记录、异常测量值。
- 每种算法是否包含完整的四组负载和五次有效重复。

无效轮次记录原因并重新运行，保留失败记录，不选择性删除正常但表现不佳的数据。

#### 7. 补充专项实验

考虑现有固定负载多数按照 burst 递增顺序创建，部分算法之间的区别可能无法充分体现。

额外设计少量具有明确区分能力的专项实验：

- 长作业先到、短作业后到，比较 FIFO、SJF、SRTF。
- 低优先级进程先运行、高优先级进程后到，比较三种优先级调度。
- 相同优先级进程竞争，验证优先级 RR 与普通 RR 的行为。
- 固定时间窗口内持续 CPU 竞争，比较 Lottery、Stride 与 RR 的 CPU 份额及权重响应。
- 检查 MLFQ 的时间片耗尽降级行为。

专项实验独立保存，不混入规定的 W1～W4 数据。

#### 8. 实验结果与分析

在 report/challenge1/ 下合理组织以下内容：

- 完整原始 CSV。
- 各算法各负载的统计结果。
- 补充专项实验结果。
- 校准记录。
- 必要的横向比较图表。
- 简洁的实验分析及复现说明。

重点分析不同调度算法在响应时间、周转时间、等待时间、吞吐量、公平性和优先级响应方面的差异，并结合实验数据说明适用场景。

区分测量结果、理论预期和可能的误差来源。不得预设某种算法一定最优，不得编造实验结果。

图表保持简洁、清晰、便于后续写入实验报告。

#### 9. 最终验证

完成全部开发后：

- 检查全部13种调度算法均可正确编译、启动和运行。
- 复查五种新增调度算法的核心正确性。
- 恢复默认调度配置。
- 使用原版 make grade 完成回归测试，目标为 60/60。
- 检查原有 RR、Stride 及其他六种扩展算法的行为。
- 执行 git diff --check 和完整的工作区检查。

不得修改原版评测逻辑或降低测试标准。

#### 10. GitHub 提交与推送

本次明确授权完成 Git 提交及推送。

目标仓库：

https://github.com/Zhang-Chenxu01/NKU-OS-2026fall

目标分支：

lab6-challenge

使用我已有的 GitHub 账号 Sheng666939 及对应的 Git 提交身份。

提交范围包括：

- 上一轮已经完成但尚未提交的五种调度算法。
- 本轮完善的公共接口和测量程序。
- 自动化实验及分析脚本。
- 正式实验数据、统计结果、图表及复现说明。

提交前获取并检查远端最新状态，保留队友已有成果，妥善处理远端增量修改。

不要提交编译产物、临时测试副本、无关日志、个人环境配置及无关文件。

使用简洁的中文提交说明，例如：

完成五种扩展调度算法及十三种调度策略的统一测试与性能分析

正常推送至 origin/lab6-challenge，不使用强制推送，不修改 lab6 主实验分支。

推送后核实远端提交与本地提交一致。

#### 11. 最终汇报

全部工作结束后，一次性向我汇报：

1. 实际完成的功能与修改文件。
2. 解决的主要技术问题。
3. 实验规模、有效数据数量及完整性检查结果。
4. 十三种调度算法的主要指标和关键实验结论。
5. 原版 make grade 的实际结果。
6. 仍然存在的问题及其影响。
7. GitHub 提交哈希、提交链接及远端同步状态。

请直接连续执行上述全部工作，不要只提供方案，也不要在完成部分任务后等待我安排下一步。
