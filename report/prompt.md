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
