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
