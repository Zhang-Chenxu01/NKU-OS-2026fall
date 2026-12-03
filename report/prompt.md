# 功能模块一——用户态系统调用

`````
[PROMPT]

**任务**：基于当前已合并的 Lab5 工程，实现用户态系统调用功能模块，完成从用户程序执行 `ecall`、内核识别异常、系统调用分发、执行对应内核服务，到返回用户态的处理链路。

主要修改文件：

- `code/kern/trap/trap.c`：完善用户态系统调用异常处理。
- `code/kern/syscall/syscall.c`：实现系统调用分发及各 `sys_*` 处理函数。

**操作要求**：

1. 必须直接修改项目中的实际代码，完成函数实现，而非仅提供代码片段或实现建议。
2. 保留 Lab1–Lab4 已完成的代码及现有异常处理逻辑，尽量只修改本模块涉及的函数和必要依赖。
3. 只负责成员 A 的功能模块一，不修改其他成员负责的 `do_*` 进程管理函数、虚拟内存实现或 `trapentry.S`。对于尚未完成的依赖，应记录并留待集成验证。
4. 实现前检查已有代码、函数声明及系统调用 ABI，以工程中的实际接口为准，避免重复定义或修改公开接口。
5. **Git 仅允许只读操作**，例如 `git status`、`git diff`、`git log`、`git show`。禁止执行 `git add`、`git commit`、`git push`、`git checkout`、`git reset`、`git stash` 及其他 Git 写操作，不创建或切换分支。源码与文档可以正常修改，但不进行 Git 暂存、提交或其他状态操作。

**输出要求**：

完成代码实现后，进行编译及必要的功能检查，并在 `docs/lab5_member_a_module1.md` 中输出交付文档，说明：

- 各函数的完成状态及对应代码位置。
- 修改的文件、主要实现内容与关键逻辑。
- 系统调用的完整执行流程。
- 关键 Case 及其处理方式。
- 实际执行的编译、测试命令和结果。
- 当前尚未完成或需要其他成员配合验证的内容。

文档必须依据真实实现与测试结果，不编造测试通过情况。

[RELY]

实现前读取以下相关文件，确认实际接口：

**1. 系统调用相关**

- `libs/unistd.h`：系统调用编号。
- `user/libs/syscall.c`：用户态系统调用参数约定。
- `kern/syscall/syscall.h`：系统调用入口声明。

**2. 异常及上下文相关**

- `kern/trap/trap.h`：`trapframe`、`pushregs` 等结构。
- `kern/trap/trap.c`：现有异常处理逻辑。
- `kern/trap/trapentry.S`：寄存器保存与恢复逻辑。
- `libs/riscv.h`：RISC-V 相关 CSR 和状态位定义。

**3. 进程与内存管理相关**

- `kern/process/proc.h`：`current`、`proc_struct` 及 `do_*` 接口。
- `kern/mm/vmm.h`：`mm_struct`、`user_mem_check` 等接口。
- 控制台输出及页表打印相关已有函数声明。

可以依赖工程中已有的 `do_exit`、`do_fork`、`do_wait`、`do_execve`、`do_yield`、`do_kill`、`cputchar` 等函数。

上述依赖的具体签名、参数和返回值应通过实际代码确认，不自行假设不存在的接口。

[GUARANTEE]

必须实现或完善以下函数：

**文件：**`**kern/trap/trap.c**`

```
void exception_handler(struct trapframe *tf);
```

**文件：**`**kern/syscall/syscall.c**`

```
void syscall(void);

static int sys_exit(uint64_t arg[]);
static int sys_fork(uint64_t arg[]);
static int sys_wait(uint64_t arg[]);
static int sys_exec(uint64_t arg[]);
static int sys_yield(uint64_t arg[]);
static int sys_kill(uint64_t arg[]);
static int sys_getpid(uint64_t arg[]);
static int sys_putc(uint64_t arg[]);
static int sys_pgdir(uint64_t arg[]);
```

要求所有函数均具有实际实现，保持与工程已有声明一致。允许在模块内部增加必要的 `static` 辅助函数，但不引入无关功能。

[SPECIFICATION]

## 1. exception_handler

**Pre-Condition**：

- 已通过 Trap 入口保存异常上下文。
- `tf` 指向当前有效的异常上下文。

**Post-Condition**：

- 用户态系统调用异常被正确转发。
- 异常返回地址和上下文保持正确。
- 原有异常处理功能不受影响。

**Case 1：用户态系统调用**

当异常原因为 `CAUSE_USER_ECALL` 时，将 `epc` 前移 4 字节，并调用 `syscall()` 完成处理，避免返回后重复执行 `ecall`。

**Case 2：其他异常**

保留已有异常处理路径，不改变 Lab3、Lab4 的原有行为。

## 2. syscall

**Pre-Condition**：

- 当前进程具有有效的 `trapframe`。
- 用户程序已按照约定将系统调用号和参数放入对应寄存器。

**Post-Condition**：

- 合法系统调用被分发到对应的 `sys_*` 函数。
- 对于正常返回的系统调用，返回值写入用户可见的返回寄存器。
- 非法请求得到正确处理，不破坏当前进程上下文。

**Case 1：合法系统调用**

读取 `a0` 中的系统调用号，以及 `a1`–`a5` 中的参数，调用对应处理函数。

**Case 2：非法或未实现的系统调用**

包括编号越界、未注册处理函数等情况，应按照工程已有错误码约定返回错误，不发生数组越界或空函数指针调用。

**Requirements**：

- 保证分发表下标及有效范围正确。
- 返回值按照用户态 ABI 写回。
- 注意 `exit`、`exec` 等可能改变当前执行上下文的特殊路径。

## 3. sys_exit / sys_fork / sys_wait / sys_exec

**Pre-Condition**：

- 系统调用参数已由 `syscall()` 获取。
- 当前进程及相关进程管理接口处于有效状态。

**Post-Condition**：

- 对应操作正确转交内核进程管理层。
- 参数及返回值符合用户态接口语义。
- 进程上下文及资源状态保持一致。

**Case 1：sys_exit**

调用现有退出接口，传递退出码。成功退出后当前进程不应继续执行原用户程序。

**Case 2：sys_fork**

调用现有进程创建接口，正确传递当前执行上下文及所需参数。保证调用约定支持父进程获得子 PID、子进程获得 0 的语义。

**Case 3：sys_wait**

传递目标 PID 和退出码存储地址，处理合法等待请求。对非空用户指针进行必要的地址及写权限检查，遵循底层接口的内存访问约定。

**Case 4：sys_exec**

正确传递程序名称、长度、二进制地址及大小等实际接口要求的参数。检查用户地址、长度及访问权限，避免非法用户指针导致内核异常。

**Requirements**：

- 不重复实现其他成员负责的进程创建、复制、退出和程序装载逻辑。
- 用户指针验证必须与工程当前 `user_mem_check`、`do_wait`、`do_execve` 的真实实现相匹配。
- 考虑 `fork` 返回值、`exec` 成功后的上下文变化及 `exit` 不返回等特殊情况。

## 4. sys_yield / sys_kill / sys_getpid

**Pre-Condition**：

- 当前进程及所需进程管理接口有效。

**Post-Condition**：

- 系统调用请求正确转交对应内核接口。

**Case 1：sys_yield**

请求当前进程主动让出 CPU，正确处理对应接口的返回语义。

**Case 2：sys_kill**

传递目标 PID，正确处理合法进程、无效 PID、目标不存在等情况，具体错误码遵循已有进程管理接口。

**Case 3：sys_getpid**

返回当前进程 PID，不修改进程状态。

## 5. sys_putc / sys_pgdir

**Pre-Condition**：

- 系统调用参数有效。
- 控制台及相关页表接口已初始化。

**Post-Condition**：

- 请求通过内核已有接口完成。
- 不直接暴露不允许访问的内核资源。

**Case 1：sys_putc**

读取字符参数，调用现有控制台输出接口，按照已有约定返回结果。

**Case 2：sys_pgdir**

按照工程已有页表查看接口完成系统调用，保持其参数、输出及返回值语义，不自行创建新的页表管理机制。

## 6. 验证与验收

完成实现后，执行以下检查：

1. 所有规定函数均有完整实现，函数签名与现有声明一致。
2. 执行项目已有的编译流程，检查编译和链接结果。
3. 检查系统调用分发表的编号映射、数组边界和返回值写回。
4. 验证 `CAUSE_USER_ECALL` 的处理及 `epc` 更新。
5. 检查非法系统调用号、非法用户指针、空指针及异常参数等典型情况。
6. 在现有环境允许的情况下执行用户态系统调用测试，并记录实际结果。

若其他成员尚未完成依赖函数，允许先完成静态检查、编译及可独立执行的测试。需要联合验证的功能应在交付文档中明确标记。

不修改或重写 Lab5 现有测试脚本，必要的临时测试应放在项目外的临时目录。

**最终交付**：实际修改后的代码，以及 `docs/lab5_member_a_module1.md`。完成后简要汇报实现情况、测试结果及剩余集成问题。
`````

## 一次迭代

```
# 功能模块一遗留问题审查与修复

[PROMPT]

**任务**：针对 Lab5 功能模块一交付报告 `docs/lab5_member_a_module1.md` 中发现的 1 个 P1 和 2 个 P2 问题，对当前实际代码进行审查，并在符合条件时完成最小范围修复。

**操作要求**：

1. **所有问题必须先审查、再判断、最后决定是否修改**。不得直接根据历史报告中的结论修改代码。
2. 每个问题分别判断：
   - 问题是否真实存在。
   - 是否确实需要修改。
   - 当前阶段是否具备修改条件。
   - 修改是否涉及其他成员负责的代码。
   - 修改是否会影响已有接口、实验框架或已通过的测试。
3. **仅当问题真实存在、确实需要修复、当前能够独立安全修复，且不影响其他成员实现及框架完整性时，才允许修改。**
4. 修改必须尽可能小，优先局部修复，禁止无关重构、大范围格式化或重新设计现有功能。
5. 对不需要修改、暂时无法修改、应由其他成员处理的问题，不得强行修复。必须在报告中完整说明审查依据、原因、依赖关系及后续处理建议。
6. 保留 Lab1–Lab4 已有功能、Lab5 原始测试及其他成员代码。
7. **Git 只允许读取**：可以执行 `git status`、`git diff`、`git log`、`git show`、`git diff --check` 等只读命令。禁止 `git add`、`git commit`、`git push`、`git reset`、`git checkout`、`git stash` 以及其他 Git 写操作，不创建或切换分支。

**输出要求**：

直接进行代码审查，符合修复条件的直接修改实际文件，并执行必要测试。

最终生成 `docs/lab5_member_a_followup_audit.md`，记录每个问题的审查过程、处理决定、代码变化和验证结果。

[RELY]

参考以下内容，具体定义以当前工程源码为准：

- `docs/lab5_member_a_module1.md`
- `code/user/libs/syscall.c`
- `code/kern/syscall/syscall.c`
- `code/kern/syscall/syscall.h`
- `code/kern/trap/trap.c`
- `code/kern/trap/trapentry.S`
- `code/kern/process/proc.[ch]`
- `code/kern/mm/pmm.[ch]`
- `code/kern/mm/vmm.[ch]`
- `code/libs/unistd.h`
- Lab5 原有用户程序和测试文件

重点核对用户态 ABI、内核系统调用分发、进程管理接口、页表打印接口及异常返回上下文之间的关系。

[GUARANTEE]

本次必须审查以下三个问题，但不预先要求三个问题全部修改。

### P1：用户态系统调用封装的 ABI 风险

历史报告指出 `user/libs/syscall.c` 可能存在：

1. 使用 `sd a0` 将 64 位数据写入 `int ret`，造成存储宽度不匹配。
2. 固定使用 `va_arg` 读取五个参数，但部分调用者实际传入不足五个参数。
3. 内联汇编的寄存器使用、约束和 clobber 声明可能存在兼容性问题。

审查要求：

- 核对函数调用约定、汇编实际生成结果及用户态调用代码。
- 判断上述问题是否真实存在、是否可能导致未定义行为或运行异常。
- 若可以独立修复，在保持系统调用 ABI 和公开接口不变的前提下进行最小修改。
- 如果修复需要其他模块协同，明确说明依赖及暂不修改的原因。

### P2-1：sys_pgdir 依赖缺失

历史报告指出 `sys_pgdir` 使用 weak 引用处理 `print_pgdir()` 缺失的情况，目前可能返回 `-E_UNIMP`。

审查要求：

- 检查当前工程是否已经存在 `print_pgdir` 的实际定义及相关实现。
- 判断 weak 引用是否仍然必要，当前实现是否符合 Lab5 要求。
- 检查页表打印功能是否属于其他成员的工作范围。
- 只有在能够独立完成、不会影响其他成员代码和现有页表机制时，才允许进行最小修复。
- 若需要其他成员提供实现，应保留现有合理的兼容处理，并在报告中明确记录依赖，不能自行扩大修改范围。

### P2-2：sys_exec 与执行上下文的兼容性

历史报告指出 `sys_exec` 已完成用户参数检查和 `do_execve` 调用适配，但完整的 ELF 装载及异常返回仍未完成联合验证。

审查要求：

- 检查 `sys_exec` 的参数顺序、用户指针验证及返回值处理。
- 检查 `current->tf`、`epc`、`sstatus` 等执行上下文在 `exec` 前后的使用关系。
- 核对用户态 `exec` 封装是否存在，以及与内核 ABI 是否一致。
- 判断成功执行 `exec` 后是否可能覆盖或破坏新建立的用户态上下文。
- 明确区分本模块问题与成员 B 负责的 `kernel_execve`、`do_execve`、`load_icode` 问题。
- 只修复本模块内能够安全处理的问题，不修改成员 B 的 ELF 装载和进程执行实现。无法独立验证的部分记录为待联合测试。

[SPECIFICATION]

## 1. 审查与决策规格

**Pre-Condition**：

- 当前工程代码能够读取。
- 已获取成员 A 的原始交付报告及相关函数定义。

**Post-Condition**：

- 三个问题均有明确的审查结论。
- 所有实际修改均有代码证据、必要性说明和验证记录。
- 未满足修复条件的问题不改变现有实现。

**Case 1：问题不存在或已修复**

说明原有报告与当前代码的差异，提供代码位置和依据，不进行修改。

**Case 2：问题存在且可以安全修复**

采用最小改动解决问题，检查对应调用链，并完成必要的编译或测试。

**Case 3：问题存在，但依赖其他成员**

保留当前实现，记录依赖的函数、文件及所需配合，不越权修改。

**Case 4：问题存在，但修改可能破坏已有功能**

暂不修改，分析可能产生的影响，说明需要满足什么条件才能继续处理。

## 2. 测试规格

对实际发生修改的部分：

1. 执行项目已有编译流程。
2. 使用现有测试工具进行必要验证。
3. 对 ABI、系统调用分发及相关边界条件进行针对性检查。
4. 能执行的原有测试尽可能执行，并记录结果。
5. 区分本次修改引入的错误、原有问题以及其他成员功能未完成导致的失败。

允许使用 `/tmp/` 下的临时测试文件，不修改或重写 Lab5 原始评测脚本。

如果本次未修改代码，也应记录已完成的静态审查与验证，不得虚构动态测试结果。

## 3. 交付文档规格

在 `docs/lab5_member_a_followup_audit.md` 中完整记录：

### 3.1 问题审查总表

对每个问题列出：

- 问题编号及描述。
- 涉及文件、函数和代码位置。
- 当前实际情况及判断依据。
- 是否真实存在。
- 是否需要修改。
- 当前是否可以修改。
- 是否涉及其他成员或框架。
- 最终决定：已修复、无需修改、暂缓修改或待其他成员处理。

### 3.2 代码修改说明

对于实际修复的问题，说明：

- 修改的文件和函数。
- 修改前的问题。
- 具体修改内容。
- 为什么选择该方案。
- 对原有接口和其他模块的影响。

### 3.3 未修改问题说明

对每个未修改的问题，**完整说明不修改的原因**，特别是：

- 是否属于误报或已解决。
- 是否缺少必要依赖。
- 是否超出成员 A 的职责。
- 是否存在破坏已有功能的风险。
- 后续应由谁处理、需要什么接口或验证条件。

不能简单以“暂不处理”“等待联调”等一句话代替分析。

### 3.4 测试与最终结论

记录实际执行的命令、编译及测试结果、尚存问题，并评估：

- 功能模块一是否可以视为完成。
- 是否仍有成员 A 必须处理的问题。
- 哪些事项需要成员 B、C 联合验证。
- 当前是否可以继续开展成员 A 的后续 Lab5 任务。

## 4. 执行要求

现在直接审查当前工程的三个问题。

**先完成全部问题的审查和修改可行性判断，再实施符合条件的最小修复。**

不因追求消除全部告警而扩大修改范围，也不因其他成员尚未完成代码而擅自实现其功能。

完成后输出交付文档，并简要总结修复数量、未修改问题及其原因、测试结果和后续建议。

全程遵守 Git 只读限制。
```

# 功能模块二——用户进程创建与 ELF 程序装载

<a id="lab5-user-elf"></a>

`````
[PROMPT]

基于现有南开大学 2026 uCore Lab5 工程，完成用户进程创建、ELF 程序装载及首次进入用户态的完整实现。

工作目录：

`/mnt/e/Operating_System/ucore/NKU-OS-2026fall-lab5`

当前 Git 分支为 `lab5`。直接在现有代码上开发，保留此前 Lab1–Lab4 已完成的功能。

本次主要修改 `code/kern/process/proc.c`，必要时允许修改 `proc.h` 和直接相关的 ELF 头文件。

**操作限制：**

1. 只实现本提示词明确指定的函数及必要辅助代码，不进行无关重构。
2. 不修改 `do_exit`、`do_wait`、`do_yield`、`do_kill`、`dup_mmap`、`copy_range`。
3. 不修改 `syscall.c`、`trap.c`、`trapentry.S`、现有测试文件及评分规则。
4. Git 只允许 `status`、`diff`、`log` 等只读操作，禁止 commit、push、checkout、reset、stash、pull、fetch 等写操作。
5. 必须实际修改源码、编译并尽可能执行测试，不能只给出实现建议。

[RELY]

实现前阅读并确认以下文件的实际接口：

- `kern/process/proc.c`、`proc.h`、`entry.S`、`switch.S`
- `kern/mm/vmm.c`、`vmm.h`、`pmm.c`、`pmm.h`
- `kern/mm/memlayout.h`、`mmu.h`
- `libs/elf.h`
- `kern/trap/trap.h`、`trapentry.S`
- `kern/syscall/syscall.c`
- `user/hello.c`、`user/testbss.c`
- `tools/user.ld`、`Makefile`

以现有 RISC-V64 Sv39 实现为准，核对 ELF 格式、用户地址空间布局、页表权限、内存管理接口和 Trap 返回机制。

[GUARANTEE]

### 1. 实现 load_icode

完成 ELF 用户程序装载：

- 验证 ELF Magic、文件头、程序头及边界合法性。
- 遍历 `PT_LOAD` 程序段。
- 根据 ELF 段的虚拟地址、大小和权限建立 VMA。
- 创建用户地址空间和页表。
- 分配并映射代码段、数据段所需的物理页。
- 正确复制 ELF 文件内容。
- 清零 BSS，处理非页对齐的数据边界。
- 建立用户栈及对应的物理页面映射。
- 正确设置 `PTE_U`、读写执行权限。
- 初始化用户态 `trapframe`，设置程序入口地址、用户栈指针和 `sstatus`。
- 正确维护 `mm`、`pgdir` 和地址空间引用计数。
- 完善所有失败路径的内存资源回收。

### 2. 实现 do_execve

完成程序映像替换：

- 校验程序名称、二进制地址、大小等参数。
- 正确释放或替换原有用户地址空间。
- 调用 `load_icode` 装载新程序。
- 更新进程名称和执行上下文。
- 防止释放旧地址空间后继续访问失效的用户指针。
- 正确处理装载失败和资源回收。

### 3. 实现 kernel_execve

完成从内核线程启动内嵌用户 ELF 的过程：

- 保留现有函数签名。
- 正确调用程序装载接口。
- 与现有 `__trapret` 配合进入用户态。
- 正确处理内核栈、用户栈、`trapframe`、`sscratch` 和 `sstatus`。
- 确保最终通过 `sret` 切换到 U 态。
- 不得直接在 S 态执行用于 U 态系统调用的 `ecall` 来模拟用户态执行。

### 4. 完善用户进程启动

检查和完善以下函数：

- `alloc_proc`
- `kernel_thread`
- `proc_init`
- `init_main`
- `user_main`

实现完整调用链：

`proc_init → init_main → user_main → kernel_execve → do_execve → load_icode → __trapret → sret`

要求：

- 保持 idleproc、initproc 的正确初始化。
- `init_main` 能够创建执行 `user_main` 的内核线程，并按照现有接口进入等待与回收流程。
- `user_main` 能够启动内嵌 ELF 用户程序。
- 保留 `TEST` 宏选择测试程序的机制。
- 保证现有 PID 管理、进程链表、进程哈希表、内核线程和上下文切换机制不受破坏。

[SPECIFICATION]

### Pre-Condition

系统已经具备基本的内核线程管理、调度、物理页分配、Sv39 页表操作、VMA 管理和 Trap 处理机制。

### Post-Condition

能够创建第一个用户进程，正确装载 ELF，初始化用户地址空间，并从 S 态进入 U 态执行用户程序。

### Case 1：合法 ELF

正确装载代码段、数据段、BSS 和用户栈，保证入口地址及页表权限正确。

### Case 2：非法 ELF

处理 Magic 错误、程序头截断、非法偏移、段大小异常、用户地址越界及整数溢出，不允许非法内存访问。

### Case 3：内存不足

页表、物理页面或用户栈分配失败时，必须正确回收资源，不能发生内存泄漏。

### Case 4：用户态切换

保证 `trapframe`、`sstatus`、`sepc`、`sp` 和 `sscratch` 与现有 Trap 实现一致，确保 `sret` 正确进入 U 态。

### Case 5：程序替换

正确处理旧地址空间释放、新地址空间装载及页表切换，避免悬空指针和错误引用计数。

### 测试与验收

1. 编译整个 Lab5 工程，记录编译和链接结果。
2. 优先通过 `hello` 测试程序验证用户 ELF 装载、进入 U 态及系统调用输出。
3. 使用 `testbss` 验证 BSS 清零、页面映射及数据可写性。
4. 在条件允许时使用 QEMU 运行，并记录实际运行结果。
5. 检查是否影响 Lab4 原有功能。
6. 使用 `git diff` 检查最终改动范围。
7. 不修改评分脚本；如存在 CRLF 问题，可使用仓库外的临时 LF 副本进行检查。
8. 对尚未实现的依赖接口，记录其造成的测试阻塞，不擅自修改、不使用假实现绕过。
9. 不伪造任何测试输出或通过结果。

**最终输出：**

- 实际修改的文件与函数。
- ELF 装载、程序替换和用户进程启动的实现说明。
- 编译及测试命令与真实结果。
- 发现的错误及修复情况。
- 尚未解决的依赖问题。
- 当前代码是否已经具备进一步实现用户态 fork 的条件。

本次只完成上述功能，不提前实现用户态 fork、地址空间复制、进程退出和等待机制，也不增加无关功能。
`````

# 功能模块三——用户进程 fork 与地址空间复制

<a id="lab5-fork-mm"></a>

`````
[PROMPT]

**任务：完成南开大学 2026 uCore Lab5 的用户进程 fork 主流程，实现地址空间共享或复制、子进程上下文初始化及完整的失败回滚机制。**

工作目录：

`/mnt/e/Operating_System/ucore/NKU-OS-2026fall-lab5`

当前分支：`lab5`

本次直接在现有代码上开发，不重新搭建工程，不覆盖已有实现。

**主要修改文件：**

`code/kern/process/proc.c`

**需要实现或完善的函数：**

- `copy_mm`
- `do_fork`
- `copy_thread`

必要时可以调整上述函数直接使用的局部辅助代码，但尽量不修改其他函数。

**操作限制：**

1. 不修改 `do_exit`、`do_wait`、`do_yield`、`do_kill`、`dup_mmap`、`copy_range`。
2. 不修改 `syscall.c`、`trap.c`、`trapentry.S`。
3. 保留现有的 ELF 装载、exec、内核线程创建、PID 管理和调度机制。
4. 不修改现有测试文件、评分脚本及实验报告。
5. Git 只允许 `status`、`diff`、`log` 等只读操作，禁止执行 `add`、`commit`、`push`、`pull`、`fetch`、`checkout`、`reset`、`stash` 等写操作。
6. 不进行无关代码重构，不提前实现 COW。

[RELY]

实现前认真阅读并核对以下文件：

**进程管理：**

- `kern/process/proc.c`
- `kern/process/proc.h`
- `kern/process/entry.S`
- `kern/process/switch.S`
- `kern/schedule/sched.c`

**虚拟内存与物理内存：**

- `kern/mm/vmm.c`
- `kern/mm/vmm.h`
- `kern/mm/pmm.c`
- `kern/mm/pmm.h`
- `kern/mm/memlayout.h`

**Trap 与系统调用：**

- `kern/trap/trap.h`
- `kern/trap/trapentry.S`
- `kern/syscall/syscall.c`

**用户态测试：**

- `user/forktest.c`
- `user/forktree.c`
- `user/exit.c`

重点确认：

1. `proc_struct` 中 `mm`、`pgdir`、`kstack`、`tf`、`context`、`parent` 等字段的实际含义。
2. `mm_create`、`setup_pgdir`、`dup_mmap`、`exit_mmap`、`put_pgdir`、`mm_destroy` 的具体接口和资源管理约定。
3. `mm_count`、`mm_count_inc`、`mm_count_dec` 的使用方式。
4. `CLONE_VM` 对共享地址空间的影响。
5. `copy_range` 当前的接口及普通 fork 所需的物理页复制语义。
6. `forkret → forkrets → __trapret → sret` 的上下文恢复过程。
7. 当前已经实现的 `load_icode` 和 `do_execve` 对 `mm`、`pgdir` 的管理方式，保证 fork 与 exec 一致。

所有实现以本地实际代码为准，使用现有 RISC-V64 Sv39 页表与内存管理机制。

[GUARANTEE]

### 1. 完善 copy_mm

实现进程地址空间的共享与复制。

**情况一：当前进程没有用户地址空间**

- 保留已有内核线程创建语义。
- 不分配多余的用户地址空间。
- 正确使用现有内核页表。

**情况二：设置 CLONE_VM**

- 共享当前进程的 `mm_struct`。
- 正确增加地址空间引用计数。
- 为子进程设置正确的 `mm` 和 `pgdir`。
- 不重复复制物理页面。
- 确保之后的资源释放不会造成重复释放。

**情况三：普通用户进程 fork**

- 创建新的 `mm_struct`。
- 使用 `setup_pgdir` 建立独立页表。
- 调用现有 `dup_mmap` 复制虚拟内存区域和页面映射。
- 保持正确的地址空间引用计数。
- 为子进程设置正确的 `mm` 和 `pgdir`。
- 保证父子进程拥有独立的用户地址空间。
- 不使用 COW，不直接共享普通 fork 的可写物理页。

对于 `dup_mmap` 尚未实现的情况，应正确传递错误码并回收已经分配的资源，不允许通过假成功绕过。

### 2. 完善 copy_thread

正确复制并初始化子进程执行上下文：

- 在子进程内核栈上建立独立的 `trapframe`。
- 复制父进程的相关寄存器状态。
- 将子进程 `a0` 设置为 0。
- 设置正确的用户栈指针。
- 正确初始化 `context.ra` 和 `context.sp`。
- 保证首次调度后通过 `forkret` 恢复执行。
- 保持内核线程创建的原有语义。
- 确保普通用户进程 fork 后能够返回原用户程序的下一条指令。

不修改现有 Trap 恢复机制。

### 3. 完善 do_fork

在现有实现基础上完善 fork 主流程：

1. 检查进程数量限制。
2. 分配并初始化子进程控制块。
3. 设置父子进程关系。
4. 为子进程分配独立的内核栈。
5. 调用 `copy_mm` 处理地址空间。
6. 调用 `copy_thread` 初始化执行上下文。
7. 分配唯一 PID。
8. 将子进程正确加入进程链表和 PID 哈希表。
9. 将完全初始化的子进程设置为可运行状态。
10. 向父进程返回子进程 PID。

重点保证：

- 子进程获得的 fork 返回值为 0。
- 父进程获得的 fork 返回值为子进程 PID。
- 不允许尚未初始化完成的子进程提前参与调度。
- 进程链表、哈希表和父子关系保持一致。
- PID 分配及进程登记期间正确处理临界区。
- 不破坏 Lab4 原有的内核线程创建功能。

### 4. 完善失败回滚

检查所有可能失败的步骤，包括：

- 超过最大进程数量。
- 进程控制块分配失败。
- 内核栈分配失败。
- 地址空间创建失败。
- 页表分配失败。
- `dup_mmap` 返回错误。
- 地址空间复制过程中的物理内存不足。

要求：

- 正确释放已经分配的资源。
- 正确维护 `mm_count`。
- 不发生重复释放、悬空指针或内存泄漏。
- 不将失败的子进程登记为可运行进程。
- 不破坏父进程的地址空间及执行状态。
- 回滚责任应清晰，避免 `copy_mm` 与 `do_fork` 重复清理相同资源。

特别检查当前资源释放接口是否已经完整实现，不得假定调用一个尚未实现的清理函数就能正确回收页面。

[SPECIFICATION]

### Pre-Condition

- Lab4 的进程创建和调度机制已经存在。
- 用户进程创建、ELF 装载、exec 和首次进入 U 态已实现。
- `dup_mmap` 和 `copy_range` 接口已经声明，但具体实现可能尚未完成。
- 进程退出和等待相关功能可能仍是占位实现。

### Post-Condition

- `copy_mm` 能正确处理内核线程、共享地址空间和独立地址空间三种情况。
- `do_fork` 能完成子进程创建和执行上下文初始化。
- `copy_thread` 能保证正确的父子进程返回值和上下文恢复。
- 失败时资源正确回滚。
- 不影响已有 ELF 装载、exec 和内核线程功能。

### Case 1：内核线程创建

保持原有 `kernel_thread → do_fork` 执行路径，确保 Lab4 的进程初始化与调度功能不受影响。

### Case 2：CLONE_VM

验证共享 `mm_struct`、页表和引用计数的正确性。

### Case 3：普通 fork

验证独立地址空间的创建和 `dup_mmap` 调用流程。若依赖函数尚未实现，应正确返回错误，不制造虚假的成功结果。

### Case 4：父子执行上下文

检查父进程返回 PID、子进程返回 0，以及子进程恢复到用户态时的 PC、SP 和寄存器状态。

### Case 5：分配或复制失败

检查中途失败后的引用计数、内核栈、进程控制块、页表及进程链表状态。

### 测试要求

1. 完成源码修改后，执行编译和链接检查。
2. 检查现有内核线程创建功能是否仍正常。
3. 使用已有 `hello` 等程序检查是否破坏用户程序装载。
4. 尽可能测试 `CLONE_VM` 和普通 fork 的错误处理。
5. 检查 `forktest`、`forktree` 等现有测试所需条件，并在依赖具备时运行。
6. 对于尚未实现的 `dup_mmap`、`copy_range`、`do_exit`、`do_wait`，如实说明测试受阻情况，不擅自修改或使用临时假实现。
7. 使用 `git diff --check` 和 `git diff` 检查最终改动。
8. 如果原有脚本存在 CRLF 问题，允许使用仓库外的 LF 临时副本进行构建与测试，但不得修改原有评分脚本。
9. 所有测试结果必须来自真实执行，不得伪造成功日志。
10. 注意此前低内存测试中发现的物理页回收问题，避免为解决该问题而修改物理内存分配器；如果影响本轮验证，应单独说明。

### 最终交付

完成后请汇报：

1. 修改了哪些函数及主要实现内容。
2. `copy_mm` 的三种情况分别如何处理。
3. fork 的完整调用流程和父子返回值机制。
4. 失败回滚的具体实现。
5. 实际执行的编译和测试命令及结果。
6. 当前仍有哪些依赖问题。
7. 是否已经具备完整 fork 联合测试的条件。

**本轮必须实际完成上述三个函数的实现，不要只提供分析或开发建议。严格控制改动范围，不进行无关扩展。**
`````

# 功能模块四：其余系统调用功能

`````
[PROMPT]

**任务**：根据 `lab5用户程序.md` 的功能模块三要求，完成 `code/kern/mm/pmm.c` 中的 `copy_range()`，实现用户进程 fork 所需的物理页面复制和页表映射。

该函数由 `dup_mmap` 调用，负责将父进程指定虚拟地址范围内的有效页面复制到子进程地址空间，保证普通 fork 后父子进程的用户内存相互独立。

**操作要求**：

1. 必须直接修改实际源码，完成 `copy_range()` 的具体实现。
2. 优先保留现有代码结构，仅补齐 `lab5`、`YOUR CODE` 标记或必要的局部实现，禁止无关重构。
3. 只修改 `copy_range` 及其必需的局部辅助代码，不修改其他成员负责的 `do_fork`、`copy_mm`、`dup_mmap` 等函数。
4. 保留 Lab1–Lab4 的物理内存管理、Sv39 页表机制及现有测试功能。
5. 本次实现普通 fork 的独立页面复制，不提前实现 COW Challenge。
6. Git 仅允许读取，包括 `git status`、`git diff`、`git log`、`git show` 等。禁止执行 `git add`、`git commit`、`git push`、`git checkout`、`git reset`、`git stash` 及其他 Git 写操作。
7. 完成后执行必要的编译和测试，并输出真实的实现及验证记录。

[RELY]

实现前检查工程中以下实际定义：

**相关文件**：

- `code/kern/mm/pmm.c`
- `code/kern/mm/pmm.h`
- `code/kern/mm/mmu.h`
- `code/kern/mm/memlayout.h`
- `code/kern/mm/vmm.c`
- `code/kern/mm/vmm.h`
- `code/kern/process/proc.c`

**可依赖的接口**：

- `get_pte`：查找或创建指定地址的页表项。
- `pte2page`：根据有效叶子页表项获取物理页描述符。
- `alloc_page`、`free_page`：分配与释放物理页面。
- `page2kva`：获取物理页对应的内核虚拟地址。
- `page_insert`：建立页面映射并维护引用计数。
- `memcpy`：复制页面内容。

**相关数据结构及宏**：

- `struct Page`
- `pde_t`、`pte_t`
- `PGSIZE`
- `PTE_V`、`PTE_R`、`PTE_W`、`PTE_X`、`PTE_U`
- Sv39 页表索引和地址转换相关宏。

以上接口仅作为依赖线索，具体签名、权限掩码和引用计数约定以当前项目源码为准，避免引入重复或不存在的接口。

同时检查 Lab4 已实现的 `get_pte`、`page_insert`、`page_remove` 的行为及失败路径，明确 `copy_range` 应承担的资源管理责任。

[GUARANTEE]

必须完成以下函数：

```c
int copy_range(pde_t *to, pde_t *from,
               uintptr_t start, uintptr_t end, bool share);
```

**实现要求**：

1. 遍历 `[start, end)` 中的页面映射。
2. 对有效的普通用户页面，分配新的物理页并复制页面内容。
3. 在目标页表中建立对应虚拟地址映射，继承正确的用户访问权限。
4. 正确维护新页面的引用计数。
5. 对未映射的页面进行合理跳过。
6. 正确处理页面分配、页表创建和映射失败。
7. 检查 `share` 参数在当前工程中的实际约定。普通 fork 路径应完成独立页面复制；共享语义若由 `copy_mm` 的其他分支负责，不额外设计新的共享机制。

允许添加必要的模块内部 `static` 辅助函数，但应优先复用已有页表与内存分配接口。

[SPECIFICATION]

## copy_range

**Pre-Condition**：

- `to` 和 `from` 指向有效的目标及源页表。
- `[start, end)` 为待复制的合法虚拟地址区间，满足工程的页对齐和地址范围约定。
- 物理内存管理器和页表管理功能已初始化。

**Post-Condition**：

- 目标地址空间包含源地址空间在指定范围内需要复制的有效页面。
- 普通 fork 模式下，源页面与目标页面内容相同，但使用独立物理页。
- 页面权限、页表映射和引用计数正确。
- 复制过程不修改父进程原有页面内容。
- 失败时正确释放本函数仍负责的资源，并返回合理错误码。

**Case 1：源页面有效**

当源地址存在有效的普通叶子映射时：

- 查找对应源物理页。
- 分配目标物理页。
- 将源页面内容完整复制到目标页面。
- 按原有用户访问权限建立目标映射。
- 保证父子进程后续修改各自页面时互不影响。

**Case 2：源页面不存在**

当虚拟地址对应的源页表项不存在或尚未映射物理页时，跳过相应区域，不为无效映射额外分配数据页面。

应根据实际 Sv39 页表结构判断可安全跳过的范围，避免遗漏后续有效页面。

**Case 3：页面分配或映射失败**

当分配目标物理页、创建目标页表项或建立映射失败时：

- 返回工程约定的错误码。
- 释放尚未移交给目标页表管理的临时资源。
- 避免重复释放、引用计数错误和新增页面泄漏。
- 明确已成功建立的目标映射由哪一层负责回滚，保持与 `dup_mmap`、`copy_mm` 的资源管理契约一致。

**Case 4：异常参数或特殊页表映射**

检查空区间、地址未对齐、范围越界及目标已经存在映射等边界情况，按现有接口约定处理。

特别注意 Lab4 使用的 Sv39 大页映射。不能将上层叶子页表项误认为下一级页表指针；若当前函数不支持相关情形，应遵循现有页表接口约定安全处理。

**Requirements**：

1. 保证物理页分配、映射和释放的引用计数语义一致。
2. 正确保留用户页面的权限，避免错误赋予额外读写或执行权限。
3. 不覆盖父进程原有页表映射。
4. 不修改现有的页表层级和内存布局设计。
5. 若发现底层 `get_pte` 等接口已有独立缺陷，不擅自扩大修改范围；记录其对本函数的影响及必要的后续处理。

## 测试与验收

实现完成后，执行以下验证：

1. **编译检查**：使用现有 Makefile 完成编译与链接。
2. **页面复制**：验证目标页面内容与源页面一致。
3. **物理页独立性**：验证父子映射指向不同物理页，修改目标页面不影响源页面。
4. **权限检查**：验证只读、可写及其他合法用户页权限得到正确保留。
5. **边界检查**：覆盖空区间、未映射页面、跨页复制等情况。
6. **失败处理**：尽可能验证分配失败、映射失败后的资源和引用计数状态。
7. **回归检查**：确认现有 Lab4 页表功能和原有测试不受影响。

测试优先采用现有接口。新增的临时测试及日志放在 `/tmp/`，不要修改或重写正式 Lab5 评测脚本。

如完整 fork 测试需要成员 B、C 的接口，应明确记录依赖，不以其他成员尚未实现为由认定本函数失败，也不得通过修改其代码或测试来规避问题。

## 交付文档

在 `docs/lab5_member_a_copy_range.md` 中生成 Markdown 文档，包括：

1. **完成状态**：函数是否实现、是否编译通过、哪些行为已验证。
2. **实现分析**：遍历页表、复制物理页、权限继承与建立映射的具体流程。
3. **代码修改**：涉及的文件、函数、关键代码位置及修改原因。
4. **边界情况**：说明各个 Case 的实际处理方式。
5. **资源管理**：说明页面分配、映射引用计数及失败清理责任。
6. **测试结果**：实际执行的命令、输出、断言结果与失败原因。
7. **接口依赖**：说明与 `dup_mmap`、`copy_mm` 的协作关系及后续联合验证事项。
8. **遗留问题**：列出发现但未修改的底层问题，并说明原因。

所有报告内容必须以真实源码和实际测试为依据。

**最终要求**：直接完成 `copy_range()` 的代码实现、必要测试及交付文档。完成后简要汇报实现状态、修改范围、测试结果以及需要其他成员配合的事项。全程禁止 Git 写操作。
`````

# 功能模块五——地址空间复制与进程生命周期

<a id="lab5-process-lifecycle"></a>

`````
[PROMPT]

**任务：完成南开大学 2026 uCore Lab5 的地址空间复制与进程生命周期功能，实现普通 fork 所需的 VMA 与页面复制，以及进程退出、等待、让出与终止的完整处理链。**

当前分支：`lab5`。本次直接在已合并的 Lab5 代码上开发，不重新搭建工程，不覆盖已有实现。

**主要修改文件：**

- `code/kern/mm/vmm.c`：`dup_mmap`
- `code/kern/process/proc.c`：`do_exit`、`do_wait`、`do_yield`、`do_kill`

**需要实现或完善的函数：**

- `int dup_mmap(struct mm_struct *to, struct mm_struct *from)`
- `int do_exit(int error_code)`
- `int do_wait(int pid, int *code_store)`
- `int do_yield(void)`
- `int do_kill(int pid)`

**操作限制：**

1. 必须直接修改实际源码完成实现，不接受只给方案或代码片段。
2. 不修改 `copy_range`（成员 A）、`do_fork`/`copy_mm`/`copy_thread`/`load_icode`/`do_execve`（成员 B）、`syscall.c`/`trap.c`/`trapentry.S`（成员 A）。
3. 保留 Lab4 已完成的调度、上下文切换、PID 管理与进程链表机制。
4. 不实现 COW Challenge，普通 fork 使用独立物理页。
5. 不修改现有测试程序、评分脚本与实验报告。
6. **Git 仅允许只读操作**，例如 `git status`、`git diff`、`git log`、`git show`。禁止执行 `git add`、`git commit`、`git push`、`git pull`、`git fetch`、`git checkout`、`git reset`、`git stash` 及其他写操作。
7. 联调阶段若确实需要其他文件的极小配合（例如让用户态进程可被时钟中断抢占、调整僵尸回收的打印口径），必须先记录现象与理由，改动限于必要语句，并在汇报中单独列出，不擅自重构他人模块。
8. 失败路径必须如实返回错误码，不得用假成功、临时桩或吞掉错误的方式绕过未实现的依赖。

**输出要求：**

完成后汇报：各函数的完成状态与代码位置、关键设计选择、失败与边界情形的处理、实际执行的编译与测试命令及结果、仍需其他成员配合的事项。所有结论必须来自真实执行，不编造测试通过情况。

[RELY]

实现前认真阅读并核对以下文件：

**虚拟内存与物理内存：**

- `kern/mm/vmm.c`
- `kern/mm/vmm.h`
- `kern/mm/pmm.c`
- `kern/mm/pmm.h`
- `kern/mm/memlayout.h`

**进程与调度：**

- `kern/process/proc.c`
- `kern/process/proc.h`
- `kern/process/entry.S`
- `kern/schedule/sched.c`

**Trap 与系统调用：**

- `kern/trap/trap.c`
- `kern/trap/trapentry.S`
- `kern/syscall/syscall.c`

**用户态测试：**

- `user/exit.c`
- `user/forktest.c`
- `user/spin.c`
- `user/badarg.c`
- `user/yield.c`

重点确认以下约定，所有实现以工程中的实际代码为准：

1. `copy_range` 的真实签名、区间对齐要求、未映射页面的处理方式与失败返回约定。
2. `mm_map` 的重叠检查，以及 `vm_flags`（`VM_READ`/`VM_WRITE`/`VM_EXEC`/`VM_STACK`）与页权限的对应关系。
3. `mm_count`、`mm_count_inc`、`mm_count_dec` 的语义，以及 `exit_mmap` 对 `mm_count == 0` 的断言。
4. `destroy_unreferenced_mm`（`exit_mmap` + `put_pgdir` + `mm_destroy`）的调用前提与清理顺序。
5. `proc_struct` 中 `parent`、`cptr`/`yptr`/`optr`、`wait_state`、`exit_code`、`flags` 的含义，以及 `set_links`/`remove_links` 对 `nr_process` 的维护。
6. `wakeup_proc` 的断言条件：不能唤醒 `PROC_ZOMBIE` 或 `PROC_RUNNABLE` 的进程。
7. `trap()` 在返回用户态之前的 `PF_EXITING` 与 `need_resched` 检查点，以及 `kernel_thread_entry` 在函数返回后调用 `do_exit` 的行为。
8. `satp` 的编码方式，`boot_pgdir_pa` 的含义，以及切换地址空间时 `flush_tlb` 的必要性。

[GUARANTEE]

### 1. 完善 dup_mmap

复制父进程的整个用户地址空间，保证普通 fork 后父子进程的可写用户页互相独立：

- 遍历 `from->mmap_list` 中的每个 VMA，为子进程建立范围相同、权限相同的 VMA。
- 对带 `VM_READ`/`VM_WRITE`/`VM_EXEC` 的区间调用 `copy_range` 复制实际存在的页。
- 区间内未建立映射的空洞（例如用户栈最低一页的保护页）在子进程中保持未映射，不得凭空分配页面。
- 不改动父进程的 VMA 与页表。
- 失败时只返回错误码，不自行销毁 `to`；由调用方（`copy_mm`）统一回收本次分配的私有地址空间，避免双重释放。
- 不实现 COW，`copy_range` 的共享分支不在本函数中启用。

### 2. 完善 do_exit

释放进程资源并把自己交给父进程收割：

- `idleproc` 不得退出；`initproc` 允许退出（`init_main` 回收完所有用户进程后返回，`kernel_thread_entry` 会把这次返回接到 `do_exit` 上）。
- 进程持有 `mm` 时，必须先把 `satp` 切到启动页表并刷新 TLB，再减少该 `mm` 的引用计数；只有计数归零才执行 `exit_mmap`、`put_pgdir`、`mm_destroy`。
- 在关中断区内把状态置为 `PROC_ZOMBIE`、记录 `exit_code`。
- 仅当父进程确实睡在 `WT_CHILD` 上时才唤醒它，避免对 `RUNNABLE` 进程重复调用 `wakeup_proc`。
- 把自己的子进程改挂到 `initproc` 名下并维护 `cptr`/`yptr`/`optr` 链；其中已是僵尸的子进程需要唤醒同样处于睡眠的 `initproc`。
- 最后调用 `schedule()` 交出 CPU，函数不得返回；末尾以 `panic` 兜底。

### 3. 完善 do_wait

等待指定或任意子进程退出，并回收僵尸资源：

- `pid == 0` 等待任意子进程，`pid > 0` 等待指定子进程；先按 `pid` 过滤，再统计是否存在匹配的子进程。
- 不存在匹配的子进程（含 `pid < 0`、指定 pid 不存在、已无任何子进程）时返回 `-E_BAD_PROC`，不得睡眠。
- 匹配的子进程处于 `PROC_ZOMBIE` 时：取出退出码、`unhash_proc`、`remove_links`、`put_kstack`、`kfree`，返回 0。
- 匹配的子进程尚未退出时：置 `PROC_SLEEPING` 与 `WT_CHILD` 后调用 `schedule()`；被唤醒后清空 `wait_state` 重新扫描，并检查自身是否已被终止（`PF_EXITING`），若是则转 `do_exit(-E_KILLED)`。
- 不重复回收同一进程，不误唤醒未被等待的进程。

### 4. 完善 do_yield 与 do_kill

- `do_yield`：置 `current->need_resched = 1` 并返回 0，真正的切换交给 `trap()` 返回用户态前的调度点。
- `do_kill`：找不到进程返回 `-E_INVAL`；目标已在退出或已是僵尸返回 `-E_KILLED`；否则置 `PF_EXITING`（若目标在睡眠则唤醒），返回 0。
- `do_kill` 不在系统调用路径上直接销毁目标进程，被终止的进程必须经 `trap()` 转到 `do_exit(-E_KILLED)` 退出，保证"不会带着半更新状态继续执行用户代码"。

### 5. 跨模块配合

本模块依赖两处调度/回收前提，若基线缺失需要一并确认，并在汇报中单独说明：

- 用户态进程必须可被时钟中断抢占（`need_resched`），否则 U 态忙等进程永远不会被换下，`kill` 与 `wait` 无法验证。
- 僵尸回收后的空闲页判据：SLOB 分配器不归还清空的 arena 页，进程数量/链表/页表引用等账本断言优先，页数差异应作为记录输出而不是判定失败。

[SPECIFICATION]

### Pre-Condition

- Lab4 的进程创建、调度与上下文切换可用；`copy_range`、`do_fork`、`copy_mm`、`copy_thread` 已实现。
- `syscall` 已把 `SYS_exit`、`SYS_wait`、`SYS_yield`、`SYS_kill` 分发到本模块。
- `trap()` 已具备返回用户态前的 `PF_EXITING` 与 `need_resched` 检查点；`kernel_thread_entry` 在目标函数返回后调用 `do_exit`。

### Post-Condition

- 普通 fork 后父子进程的可写用户页互相独立，子进程可从同一条用户指令之后继续执行。
- 进程退出后其用户页表、内核栈与 PCB 全部被回收，父进程取得退出码，`nr_process` 回到 2，`proc_list` 只剩 `initproc`。
- 等待指定 pid 时，子进程未退出则阻塞、不存在则返回 `-E_BAD_PROC`；回收后再次等待必然失败。
- 被 `kill` 的进程一定经 `do_exit` 结束。

### Case 1：普通 fork 的地址空间独立性

父子进程分别写入同一全局变量，父进程侧的修改不得被子进程看到，反之亦然；栈保护页在子进程中保持未映射。

### Case 2：等待语义

分别验证 `pid == 0`、`pid > 0` 且子进程未退出、`pid > 0` 且子进程已退出并回收、`pid < 0`、指定 pid 不存在五种情形。

### Case 3：终止

分别终止一个 U 态忙等进程、一个阻塞在 `do_wait` 上的进程、一个已退出进程与一个不存在的 pid，检查返回值与最终状态。

### Case 4：僵尸回收与计数

回收后检查 `unhash_proc`/`remove_links` 的效果：`nr_process` 回到 2、`proc_list` 只剩 `initproc`、内核栈与 PCB 均被释放。

### Case 5：孤儿收养

父进程先退出时，其子进程被改挂到 `initproc`，随后由 `initproc` 回收，不得出现无人管理的进程树分支。

### Case 6：失败与边界

`dup_mmap` 失败时由 `copy_mm` 回收半成品；`do_exit` 对 `idleproc` 拒绝退出；`do_wait` 的非法参数立即返回错误而不是永久睡眠。

### 测试要求

1. 完成源码修改后执行编译与链接检查。
2. 内核用例 `[Test Process Create]`、`[Test Syscall]`、`[Test Process Control]` 必须通过。
3. 覆盖 `exit`、`spin`、`forktest`、`badarg`、`yield` 等用户程序。
4. 执行 `make grade` 全量评分，并如实记录各项结果。
5. 使用 `git diff --check` 与 `git diff` 检查最终改动。
6. 所有测试结论必须来自真实执行，不得伪造串口日志或评分输出。

### 最终交付

完成后请汇报：

1. 修改了哪些函数及主要实现内容。
2. `dup_mmap` 的两段式复制如何处理 VMA 与空洞页面。
3. `do_exit` 的资源释放顺序及其原因。
4. `do_wait` 的过滤、睡眠与回收逻辑。
5. `do_yield`/`do_kill` 与 `trap()` 的配合方式。
6. 实际执行的编译和测试命令及结果，以及需要其他成员配合的事项。
`````

# Challenge

`````
[PROMPT]

**任务**：审查当前 Lab5 代码，分析实现 Copy on Write（COW）机制所需的接口、数据结构和控制流，确定能够在现有代码基础上实施的最小修改方案。

本次审查涉及以下文件：

- `code/kern/mm/pmm.c`：物理页面复制、页表映射和页面引用计数。
- `code/kern/mm/pmm.h`：物理页、页表项及相关接口定义。
- `code/kern/mm/vmm.c`：虚拟地址空间复制、VMA 管理和用户地址合法性检查。
- `code/kern/mm/vmm.h`：`mm_struct`、`vma_struct` 及相关接口。
- `code/kern/process/proc.c`：fork、地址空间复制、进程退出、exec。
- `code/kern/trap/trap.c`：页故障异常处理。
- `code/libs/riscv.h`：RISC-V 页表和异常相关定义。

可以阅读其他关联文件，但不得扩大修改范围。

**操作要求**：

1. 本阶段仅进行代码审查和方案设计，不修改任何实验源码。
2. 首先阅读 `lab5用户程序.md`、`docs/lab5_pre_lab6_code_audit.md` 和当前源码。
3. 不直接假设历史审查结论仍然适用，必须重新检查当前实现。
4. 禁止执行任何 Git 写操作，只允许使用 `git status`、`git diff`、`git log` 等只读命令。
5. 以当前 Lab5 已通过验收的代码为基础，不引入其他版本 ucore 的整体实现。
6. 检查 COW 是否能够通过局部修改现有代码完成。
7. 如果需要大规模重构 PMM、VMM、Trap 或进程管理框架，应判定为暂缓实施，并说明原因。
8. 本阶段不得提前修改或重新接入现有测试脚本。
9. 如果当前项目已经接入 Lab6，必须检查继承关系以及是否存在新的接口冲突。

**输出要求**：

在 `docs/lab5_cow_feasibility.md` 中输出完整的技术审查报告，包括：

- 当前代码的 COW 实现条件。
- 关键接口与数据结构。
- 现有 fork 的页面复制路径。
- 可采用的 COW 状态标记方案。
- 物理页面引用计数设计。
- COW 页故障恢复方案。
- 失败回滚与资源释放方案。
- 状态转换表。
- 测试计划。
- Dirty COW 可复现性评估。
- 预计修改文件及风险。
- 最终实施结论。

最终明确判断：

A. 可以实施，所需修改范围可控。

B. 可以实施，但需先完成明确的局部依赖修复。

C. 当前条件不足，实施需要大规模框架改造。

---

[RELY]

**一、已有代码基础**

根据此前 Lab5 审查记录，当前系统具备以下机制，实际情况必须重新检查：

1. 普通 fork 通过 `do_fork → copy_mm → dup_mmap → copy_range` 完成用户地址空间复制。
2. `copy_range` 为子进程分配物理页并复制页面内容。
3. `Page` 描述符包含物理页引用计数。
4. 页表管理已有查找、映射、解除映射及页面释放接口。
5. `exception_handler` 能识别用户页故障。
6. 不可恢复的用户态页故障进入 `do_exit(-E_FAULT)`。
7. 系统使用 RV64、Sv39 页表机制。
8. 当前 Lab5 已通过正常用户程序、系统调用和进程生命周期测试。

以上内容用于定位审查对象，不代表可以跳过源码确认。

**二、相关数据结构**

需要检查实际定义和字段语义：

- `struct Page`
- `struct mm_struct`
- `struct vma_struct`
- `struct proc_struct`
- `struct trapframe`
- `pde_t`
- `pte_t`

重点确定：

- `Page.ref` 的实际含义。
- 页面描述符与物理地址的转换关系。
- `mm_struct` 中的页表及 VMA 管理方式。
- `vma_struct` 保存的访问权限。
- `proc_struct` 与当前活动页表之间的关系。
- `trapframe` 保存的异常原因、故障地址、异常 PC 和特权级状态。

**三、相关宏与硬件定义**

从当前工程读取并确认：

- `PGSIZE`
- `PGSHIFT`
- `PTE_V`
- `PTE_R`
- `PTE_W`
- `PTE_X`
- `PTE_U`
- `PTE_A`
- `PTE_D`
- `PTE_ADDR`
- `SSTATUS_SPP`
- Store/AMO Page Fault 对应的异常原因
- RISC-V Sv39 PTE 中的软件可用位

如果计划使用 `RSW` 软件位标记 COW，需要先检查现有代码是否已经使用该位。

不得直接引入未经确认的宏名称或位定义。

**四、可依赖的现有函数**

重点检查：

- `copy_range`
- `dup_mmap`
- `copy_mm`
- `do_fork`
- `get_pte`
- `page_insert`
- `page_remove`
- `pte2page`
- `page2kva`
- `alloc_page`
- `free_page`
- `page_ref`
- `page_ref_inc`
- `page_ref_dec`
- `find_vma`
- `user_mem_check`
- `exit_mmap`
- `do_exit`
- `do_execve`
- `exception_handler`

以上只列出审查目标的名称。实际可用性、函数签名和副作用必须以工程源码为准。

特别核对 `page_insert` 和 `page_remove` 是否自动维护页面引用计数，避免后续 COW 实现重复计数。

---

[GUARANTEE]

本阶段不修改函数，必须完成以下接口审查。

**1. 物理页复制接口**

```c
int copy_range(pde_t *to, pde_t *from,
               uintptr_t start, uintptr_t end, bool share);
```

明确：

- 当前 `share` 参数的实际行为。
- 普通 fork 传入的参数。
- 页面复制和物理页映射流程。
- 引用计数更新规则。
- 分配失败后的资源处理。

**2. 虚拟地址空间复制接口**

```c
int dup_mmap(struct mm_struct *to, struct mm_struct *from);
```

明确：

- 如何复制 VMA。
- 如何处理共享地址空间与私有地址空间。
- 如何与 `copy_range` 协作。
- 如何处理部分复制失败。

**3. fork 地址空间处理接口**

```c
static int copy_mm(uint32_t clone_flags, struct proc_struct *proc);
```

明确普通 fork 和 `CLONE_VM` 的不同语义，以及引入 COW 后所需的修改范围。

**4. 页故障入口**

```c
void exception_handler(struct trapframe *tf);
```

明确如何在当前异常分发中识别并处理 COW 写故障，并保留不可恢复页故障的现有退出路径。

**5. 关联接口**

检查 `page_insert`、`page_remove`、`get_pte`、`do_exit` 和 `do_execve`。

如这些函数已有正确的引用计数与资源回收行为，应保持原实现，不为 COW 重复增加功能。

最终列出建议修改和无需修改的接口清单。

---

[SPECIFICATION]

## 1. copy_range：页面共享可行性审查

**Pre-Condition**：

- 父进程已有合法用户地址空间。
- 子进程正在建立独立页表。
- 当前实现具有页面查找、映射和引用计数接口。

**Post-Condition**：

- 明确 `copy_range` 如何支持 COW。
- 确定共享物理页与独立页表之间的关系。
- 确定页面写保护、COW 标记和引用计数的修改位置。
- 确定失败时父子页表的恢复方案。

**Case 1：普通可写私有页面**

分析如何使父子 PTE 共享同一物理页，并将双方映射转为只读 COW 状态。

**Case 2：原本只读的页面**

分析是否可以直接共享物理页，同时保留原始只读权限。

**Case 3：已经处于 COW 状态的页面**

分析再次 fork 时的引用计数、PTE 标记与权限处理。

**Case 4：页面尚未映射**

分析如何保持原有虚拟内存语义，避免为不存在的页面创建错误映射。

**Case 5：部分映射成功后失败**

分析已建立子映射、父页表权限及物理页引用计数如何保持一致。

**Requirements**：

- 不改变原有 first-fit 分配算法。
- 不破坏现有 `page_insert`、`page_remove` 的资源所有权规则。
- 明确父进程 PTE 修改后的 TLB 同步要求。
- 不改变原本只读页面的访问权限。

## 2. dup_mmap / copy_mm：地址空间复制审查

**Pre-Condition**：

- 已有合法父进程和待建立的子进程。
- VMA 与页表复制逻辑正常工作。

**Post-Condition**：

- 明确普通 fork 的 COW 映射建立流程。
- 明确 `CLONE_VM` 是否继续直接共享 mm。
- 明确失败时子进程 mm 与父进程映射的处理责任。

**Case 1：普通 fork**

分析父子 VMA 分离、页表结构分离和用户物理页面共享的关系。

**Case 2：CLONE_VM**

保留现有共享地址空间语义，不能将其错误转换成普通 COW fork。

**Case 3：复制失败**

明确已创建 VMA、子页表及共享页面引用如何释放，并检查父进程是否能够正常继续执行。

**Requirements**：

- 不修改 `proc_struct` 和 `mm_struct` 的整体架构。
- 保持进程 PID、父子关系和调度状态的已有行为。
- 避免扩大到进程调度器重构。

## 3. exception_handler：COW 写故障审查

**Pre-Condition**：

- Trap 已保存必要的寄存器与 CSR 状态。
- 当前进程具有可检查的用户页表和 VMA。
- 故障原因可通过当前 TrapFrame 判断。

**Post-Condition**：

- 明确可恢复 COW 故障的处理条件。
- 明确处理成功后重新执行故障指令的方式。
- 明确不可恢复故障的原有处理路径。
- 明确是否需要新建模块内部辅助函数。

**Case 1：合法 COW 写故障**

检查 VMA 写权限、PTE 状态和 COW 标记，确定页面复制与恢复写权限的条件。

**Case 2：当前页面只有一个引用**

分析能否安全原地恢复写权限，或是否应继续使用完整复制路径。

**Case 3：普通非法写入**

保留现有非法访问处理，不得为普通只读页直接增加写权限。

**Case 4：内存分配失败**

分析错误处理与原页面引用保留要求。

**Case 5：内核态页故障**

保留原有内核致命故障行为，检查是否存在需要特殊处理的内核写用户内存路径。

**Requirements**：

- COW 处理成功后不得随意推进 `sepc`。
- PTE 更新后应满足当前架构要求的 TLB 同步。
- 不重写 `SAVE_ALL`、`RESTORE_ALL`。
- 不改变普通系统调用和时钟中断行为。

## 4. 页面生命周期与资源回收审查

**Pre-Condition**：

- 页面可能同时被多个进程映射。
- 当前进程可能执行 exit、exec 或解除映射。

**Post-Condition**：

- 明确共享页面引用减少和最终释放的条件。
- 明确各函数之间的资源所有权。
- 明确失败后是否可能出现重复释放或内存泄漏。

**Case 1：一个共享进程退出**

只解除该进程的映射，其他进程继续使用原页面。

**Case 2：最后一个共享映射解除**

引用计数归零后释放对应物理页。

**Case 3：exec 替换地址空间**

旧用户映像的共享页面引用正确减少，新用户映像独立建立。

**Case 4：页面复制失败**

共享页面和原映射保持有效，不留下失效引用。

**Requirements**：

- 不以未经核实的引用计数数值推断物理页是否独占。
- 检查内核写用户空间是否存在绕过用户 PTE 权限的情况。
- 不修改无关的进程退出和等待逻辑。

## 5. Dirty COW 与测试方案审查

**Pre-Condition**：

- 已明确当前实验内核的 COW 状态模型。
- 已检查单核、调度、共享内存和用户内存访问能力。

**Post-Condition**：

- 给出能够真实执行的 COW 测试矩阵。
- 明确哪些竞争条件可以在当前实验系统中模拟。
- 区分真实机制复现、简化状态交错模型与理论分析。

**Case 1：正常 COW 状态转换**

检查 fork 共享、首次写入、页面分离、退出与释放。

**Case 2：并发状态变化**

分析权限、页面身份与引用计数之间可能出现的不一致。

**Case 3：不具备 Linux Dirty COW 对应机制**

记录缺失的内核机制，并提出可在实验环境中验证的不变量。

**Requirements**：

- 不运行真实宿主系统提权程序。
- 不把简化模拟写成成功复现 Linux 漏洞。
- 为后续实验准备可复现的测试输入、预期结果和检查方法。

完成上述审查后，输出 `docs/lab5_cow_feasibility.md`，给出明确的实施结论和修改清单。

---

## 提示词二：COW 功能实现、测试与报告

这份是实际开发提示词，四个区块分别承担任务约束、工程上下文、接口交付和函数行为规格。其中 `[SPECIFICATION]` 明确区分了正常路径、失败路径、共享映射与原生只读映射的不同语义。

<WritingBlock id="82542" variant="standard">[PROMPT]

**任务**：在现有 Lab5 内核上实现 Copy on Write（COW）机制，使普通 fork 能够通过共享只读物理页面完成进程地址空间复制，并在父进程或子进程首次写入时通过页故障处理建立独立可写页面。

涉及以下主要模块：

1. `code/kern/mm/pmm.c`：物理页映射、引用计数与 COW 页面复制。
2. `code/kern/mm/pmm.h`：必要的 PTE 软件标记与接口声明。
3. `code/kern/mm/vmm.c`：VMA 复制及 COW 映射建立。
4. `code/kern/process/proc.c`：普通 fork 的地址空间复制路径和必要的资源生命周期适配。
5. `code/kern/trap/trap.c`：Store/AMO Page Fault 的 COW 恢复处理。
6. `code/libs/riscv.h`：必要的 RISC-V 页表宏定义。

具体修改文件以 `docs/lab5_cow_feasibility.md` 的实际审查结论为准。

**操作要求**：

1. 必须直接修改项目中的实际源文件，完成真正可运行的 COW 功能。
2. 开始修改之前，必须读取并复核 `docs/lab5_cow_feasibility.md`。
3. 对每一项计划修改，先判断问题是否存在、是否需要修改、是否具备实现和验证条件。
4. 只有确认必要且可通过局部修改完成时，才允许实施。
5. 如果当前实现需要大幅度重构 PMM、VMM、Trap、进程结构或调度器，则停止相关修改，在输出文档中说明阻碍，不得强行重构。
6. 保留 Lab5 I01–I05 的既有修复。
7. 禁止所有 Git 写操作，包括 add、commit、push、reset、checkout、restore、clean、stash、merge、rebase 等。
8. 允许 Git 只读命令。
9. 不得修改 Lab1–Lab5 原有评分框架、测试判据、Makefile 的无关逻辑及旧实验报告。
10. 允许新增必要的内部辅助函数、PTE 宏与 COW 测试程序，但不得添加与 COW 无关的功能。
11. 辅助函数优先使用 `static`，避免不必要地增加公开接口。
12. 保留当前系统调用 ABI、进程调度语义和已有数据结构布局。
13. 若当前工作区已包含 Lab6 代码，应分析已有改动与 COW 的冲突，避免覆盖 Lab6 的实现。
14. 所有实验测试必须真实执行；对无法执行的测试说明原因，不得宣称通过。

**输出要求**：

完成以下交付：

1. 可运行的 COW 实现代码。
2. COW 专项测试用例和复现步骤。
3. 现有 Lab5 自动评分与回归测试结果。
4. 正式实验报告中的 COW Challenge 部分。
5. 独立技术审查文档 `docs/lab5_cow_implementation_audit.md`。

正式实验报告应沿用 `report/report.md` 当前框架，只补充 Challenge 对应部分。

测试用例及辅助测试材料可以放在 `docs/lab5_cow_tests/` 中，运行时复制到临时构建目录，避免对正常评测环境产生影响。

不得把执行失败、无法验证或未实现的功能写成已经完成。

---

[RELY]

**一、进程复制与地址空间管理**

依赖当前项目中的：

- `do_fork`
- `copy_mm`
- `dup_mmap`
- `copy_range`
- `mm_create`
- `mm_map`
- `find_vma`
- `exit_mmap`
- `setup_pgdir`
- `put_pgdir`
- `user_mem_check`

具体函数签名、调用关系及引用语义以实际源码为准。

普通 fork 应继续建立独立的子进程 mm 和页表结构。

`CLONE_VM` 的现有共享地址空间语义必须保留。

**二、页面管理**

使用项目已有的：

- `struct Page`
- `pte_t`
- `pde_t`
- `get_pte`
- `page_insert`
- `page_remove`
- `pte2page`
- `page2kva`
- `alloc_page`
- `free_page`
- `page_ref`
- `page_ref_inc`
- `page_ref_dec`

需要确认：

1. `Page.ref` 的实际定义。
2. `page_insert` 和 `page_remove` 对引用计数的副作用。
3. 相同物理页是否可能通过多个虚拟地址映射。
4. 页表映射失败时的资源归属。
5. 页面释放与映射解除的关系。

不得未经核实就自行增加或减少页面引用。

**三、RISC-V Sv39 相关定义**

需要使用的页表属性包括：

- `PTE_V`
- `PTE_R`
- `PTE_W`
- `PTE_X`
- `PTE_U`

还应检查项目当前使用的：

- `PTE_A`
- `PTE_D`
- `PTE_ADDR`
- PTE 软件可用位
- TLB 同步接口
- Store/AMO Page Fault 原因编号

建议优先考虑使用一个未被占用的软件 PTE 位表示 COW，但必须先核对实际定义。

不允许将原本只读的页面直接转换成合法可写 COW 页面。

COW 标记与原始写权限之间必须建立明确关系。

**四、异常处理**

依赖：

- `struct trapframe`
- `exception_handler`
- `scause`
- `stval`
- `sepc`
- `sstatus`
- `SSTATUS_SPP`
- `do_exit`

已有不可恢复用户页故障退出逻辑应继续保留。

COW 可恢复故障应在该路径之前处理。

**五、进程生命周期**

需要检查：

- `do_exit`
- `do_wait`
- `do_execve`
- `copy_mm`
- `exit_mmap`
- 页面解除映射及页表释放函数

优先依赖已有回收机制，不重新设计进程退出框架。

---

[GUARANTEE]

以下为本次 COW 功能模块必须覆盖的主要接口。

**1. 物理页面共享与复制**

```c
int copy_range(pde_t *to, pde_t *from,
               uintptr_t start, uintptr_t end, bool share);
```

必须使普通 fork 能够建立正确的 COW 共享映射。

如果现有 `share` 参数已具有其他语义，应根据实际代码选择兼容的内部接口方案，不得直接覆盖原有语义。

**2. 虚拟地址空间复制**

```c
int dup_mmap(struct mm_struct *to, struct mm_struct *from);
```

必须支持通过 `copy_range` 或等价的内部接口建立 COW 映射。

**3. fork 地址空间处理**

```c
static int copy_mm(uint32_t clone_flags, struct proc_struct *proc);
```

若当前 `copy_mm` 已通过 `dup_mmap` 间接获得正确的 COW 行为，则无需修改。

如果需要修改，必须保留 `CLONE_VM` 的原有处理方式。

**4. 页故障处理**

```c
void exception_handler(struct trapframe *tf);
```

必须能够识别和处理合法的 COW 写故障。

允许新增模块内部辅助函数，例如：

- 判断故障地址是否对应合法 COW 映射。
- 为 COW 页面创建私有副本。
- 更新页表映射与权限。
- 维护引用计数并同步 TLB。

具体名称、参数和返回类型依据当前项目风格确定。

**5. 资源释放**

检查现有：

- `do_exit`
- `do_execve`
- `exit_mmap`
- `page_remove`

如已有实现能够正确处理共享页面引用，则不修改。

只有明确存在 COW 资源回收错误时才允许进行必要的局部修改。

**6. COW 测试**

必须提供能够验证：

- fork 后物理页真实共享。
- COW 页面写保护有效。
- 首次写入发生页面复制。
- 父子进程写入结果相互隔离。
- 引用计数与资源释放正确。
- 原有非法访存仍被拒绝。
- 既有 Lab5 功能不发生回归。

的可复现测试程序。

---

[SPECIFICATION]

## 1. copy_range

**Pre-Condition**：

- `to` 指向子进程有效的目标页表结构。
- `from` 指向父进程有效的源页表结构。
- `start` 和 `end` 表示需要处理的虚拟地址区间。
- 调用前已经建立必要的地址空间管理结构。
- 当前调用路径已经确定是普通私有地址空间复制还是其他共享模式。

**Post-Condition**：

- 对于 COW 适用的页面，父子进程分别拥有自己的 PTE 映射，但映射同一个物理页面。
- 原本可写的私有页面进入只读 COW 状态。
- 页面原有的读、执行和用户访问权限得到保留。
- 原始只读页面不会因 fork 获得写权限。
- 物理页引用计数与实际映射关系一致。
- fork 成功后父子进程均不能绕过 COW 写保护直接修改共享页面。
- 函数失败时，不留下失效映射、悬空引用或无法恢复的父进程状态。

**Case 1：源页面原本可写**

建立父子共享物理页面的映射，并为双方设置只读 COW 状态。

COW 状态必须保留页面原本具有合法写权限的信息，使后续 Store Page Fault 能够区分写时复制与非法写入。

**Case 2：源页面原本只读**

允许在符合当前页表和映射语义的前提下共享物理页面。

保留原有只读属性，不得设置允许未来写入的 COW 标记。

**Case 3：源页面已经处于 COW 状态**

再次 fork 时，新子进程可以共享相同物理页面。

需要正确增加共享映射引用，并保持已有进程的写保护状态。

**Case 4：源虚拟页没有有效映射**

按照当前虚拟内存复制语义处理映射空洞。

不得无条件分配物理页面，也不得为无效映射创建合法可写 PTE。

**Case 5：目标页表建立失败**

已经建立的子映射必须能够正确清理。

任何已修改的父进程 PTE 以及共享页面引用，都必须在失败后保持合法、一致的状态。

**Requirements**：

- 不改变原有物理页分配策略。
- 保留现有 `page_insert` 和 `page_remove` 的所有权约定。
- 检查 PTE 修改后是否需要 `sfence.vma`。
- 若父进程原有 PTE 被修改，应在父进程恢复执行前保证权限变化生效。
- 避免重复增加页面引用计数。
- 不为了简化实现而完全跳过失败回滚。

## 2. dup_mmap

**Pre-Condition**：

- 父进程具有合法的 `mm_struct` 与 VMA 列表。
- 子进程具有可用于建立独立地址空间的 mm。
- 相关页表管理接口已经初始化。

**Post-Condition**：

- 子进程获得符合父进程地址空间语义的 VMA。
- 普通 fork 路径通过 COW 共享适当的用户物理页面。
- VMA 的地址区间及访问权限保持正确。
- 子进程 VMA 与父进程 VMA 的管理结构按现有 fork 语义独立。
- 失败时由当前实现约定的负责层清理部分创建的资源。

**Case 1：普通可写私有 VMA**

复制 VMA 管理信息，并使其已映射的页面按 COW 语义共享。

**Case 2：只读 VMA**

保留只读权限，按当前系统允许的方式共享只读页面。

**Case 3：存在未分配或未映射的虚拟页**

保持 VMA 与页表之间的原有语义，不因 COW 强制分配所有虚拟页面。

**Case 4：部分复制失败**

正确清理当前复制过程中建立的资源。

父进程原有映射必须继续有效。

**Requirements**：

- 不修改 VMA 基本数据结构的已有语义。
- 不改变 `mm_map`、`find_vma` 等接口的公共约定。
- 不引入与 COW 无关的虚拟内存管理机制。
- 必须检查内核写用户内存时是否能够绕过 COW 保护。

## 3. copy_mm

**Pre-Condition**：

- 当前进程具备合法地址空间。
- `proc` 是正在创建的子进程。
- `clone_flags` 决定现有进程创建方式。

**Post-Condition**：

- 普通 fork 建立独立 mm 和 COW 共享用户页。
- 共享地址空间的创建方式仍满足原有 `CLONE_VM` 语义。
- 子进程地址空间能够在后续调度中正常使用。
- 创建失败时保持父进程地址空间和资源状态有效。

**Case 1：普通 fork**

由虚拟内存复制路径完成 COW 映射建立。

**Case 2：CLONE_VM**

按照现有实现继续共享 mm，不额外创建普通 fork 的私有 COW 地址空间。

**Case 3：内存分配失败**

确保子进程已经创建的页表和 VMA 能够正确释放，不破坏父进程。

**Requirements**：

- 不改变 PID、父子关系和调度接口。
- 不重构 `do_fork` 主流程。
- 如果当前 `copy_mm` 无需修改，应保持原实现。

## 4. exception_handler

**Pre-Condition**：

- 已经完成 Trap 上下文保存。
- `tf` 中包含当前异常的必要信息。
- 当前进程具有有效的内存管理上下文，或者系统能够识别异常并不来自普通用户进程。
- 当前页故障处理逻辑可以判断异常原因和故障地址。

**Post-Condition**：

- 合法 COW 写故障得到恢复。
- 成功处理后的进程能够重新执行导致异常的写入指令。
- 未发生 COW 的其他进程仍保持原页面内容。
- 原始只读页面不会被错误赋予写权限。
- 不可恢复用户页故障继续进入现有退出路径。
- 内核态故障仍遵循现有错误处理机制。

**Case 1：合法 COW Store Page Fault，物理页仍被共享**

检查对应 VMA、PTE 权限和 COW 标记。

在满足合法写入条件后，建立新的私有物理页，将原页面内容复制过去，并更新当前进程映射。

其他共享映射继续指向原物理页。

**Case 2：合法 COW Store Page Fault，当前映射已独占**

如果根据实际引用计数与映射所有权能够证明该物理页已独占，可直接恢复当前映射的写权限并清除 COW 标记。

如果无法安全证明独占，则使用完整的复制路径。

**Case 3：原始只读页面写入**

该页面没有合法的 COW 写入授权。

继续原有非法用户访问处理，不得直接设置 PTE_W。

**Case 4：未映射地址或非法虚拟地址**

不能按 COW 处理。

保持原有页故障退出行为。

**Case 5：页面分配失败**

保留原有共享页面及其他映射，避免提前释放页面或留下部分更新的 PTE。

根据当前内核错误处理约定结束或报告该故障。

**Case 6：内核态页故障**

保留已有致命故障处理。

如果现有内核确实存在需要遵守 COW 的用户内存写入路径，应按照实际接口设计必要的局部处理；不能简单放开用户页的写权限。

**Requirements**：

- COW 成功处理后，`sepc` 应继续指向原故障指令。
- 修改 PTE 后必须完成必要的 TLB 同步。
- COW 处理必须在不可恢复用户页故障的退出处理之前进行。
- 不更改普通 ecall、时钟中断和其他异常的既有行为。
- 不修改无关的 `SAVE_ALL`、`RESTORE_ALL` 汇编逻辑。

## 5. 页面引用计数与生命周期

**Pre-Condition**：

- 同一物理页面可能被多个进程映射。
- 每个映射均由现有页表和页面描述符管理。
- 进程可能执行写入、退出、exec 或解除映射。

**Post-Condition**：

- 页面引用数与当前实际映射及既有其他合法引用关系一致。
- 仍然被其他进程使用的页面不会提前释放。
- 不再被任何合法引用持有的页面能够按现有规则释放。
- 页面复制、映射替换和失败处理不会导致重复释放。

**Case 1：fork 后页面共享**

共享映射增加，对应页面引用正确增加。

**Case 2：进程首次写入**

根据共享情况复制物理页，或者在独占条件满足时恢复写权限。

新旧页面的引用计数按实际映射变化更新。

**Case 3：某个进程退出**

解除当前进程持有的页面映射。

其他进程继续正常使用仍被引用的页面。

**Case 4：最后一个引用解除**

页面引用归零后，按现有 PMM 规则释放物理页面。

**Case 5：exec 替换进程映像**

原地址空间中的 COW 页面引用正确减少，新映像重新建立合法映射。

**Case 6：复制或映射过程中失败**

保持原有页面的合法引用，不释放仍被使用的页面。

**Requirements**：

- 优先复用已有引用计数接口。
- 不自行重复增加 `page_insert` 已经维护的引用。
- 不直接使用未核实的引用计数数值作为独占依据。
- 不改变现有进程树、退出码和 wait 回收语义。

## 6. COW 测试

**Pre-Condition**：

- COW 实现已经完成必要的编译检查。
- 现有 Lab5 测试环境能够使用。
- 测试程序可以通过临时项目副本执行。
- 已有测试脚本和评分判据保持不变。

**Post-Condition**：

- 提供可复现的 COW 专项测试。
- 测试能够证明实际物理页共享及写时复制。
- 测试能够验证页面权限与引用计数。
- 原有 Lab5 功能保持正常。
- 测试记录与真实执行结果一致。

**Case 1：fork 后不写入**

父子进程共享用户物理页。

验证未提前发生完整页面复制。

**Case 2：子进程先写入**

子进程触发 COW，获得独立物理页。

父进程原数据不变。

**Case 3：父进程先写入**

父进程获得合法可写页面，子进程继续保留原页面内容。

**Case 4：父子均写入**

双方写入不同数据后仍相互隔离。

**Case 5：多进程共享**

多个后代进程共享同一原页面，并在写入时分别建立私有页面。

检查引用计数变化。

**Case 6：最后一个引用者写入**

验证独占页面的写权限恢复或复制方案与实现一致。

**Case 7：异常输入**

对只读页面、未映射地址、内核地址和非法 PTE 状态进行访问验证。

不得因 COW 处理而允许非法写入。

**Case 8：资源不足**

验证 COW 分配失败、fork 失败和部分映射失败后的页面引用与清理行为。

**Case 9：进程生命周期**

验证退出、wait、kill、exec 以及连续多轮 fork/write/exit/wait。

**Case 10：原版实验回归**

执行现有 Lab5 自动评测及必要的重点用户程序测试。

目标是保持原版 130/130 评分，并确认没有回归错误。

**Requirements**：

- COW 专项测试必须检查物理页号、PTE 状态或等价的内核级证据。
- 单纯验证父子数据隔离不能作为 COW 完成的充分证明。
- 不修改原版评分脚本。
- 记录测试命令、关键输出、判据和结果。
- 对未执行或失败的测试如实报告。

## 7. Dirty COW 分析

**Pre-Condition**：

- 已实现或明确设计当前内核的 COW 机制。
- 已检查项目的单核、调度、共享映射和用户内存访问能力。

**Post-Condition**：

- 在报告中说明 Dirty COW（CVE-2016-5195）的基本机制。
- 明确当前 ucore 与 Linux 对应机制的差异。
- 判断是否具备真实复现条件。
- 如可行，提供隔离实验内核中的受控状态模拟或不变量测试。
- 所有实验结论均有实际依据。

**Case 1：具备可控模拟条件**

在隔离测试环境中验证页面身份、写权限和引用计数之间的状态一致性。

**Case 2：不具备等价复现条件**

说明缺少的内核机制及其对复现的影响。

可以构造简化状态模型解释潜在竞态，但须明确其与真实 Linux 漏洞的区别。

**Requirements**：

- 参考实验指导书给出的 https://dirtycow.ninja/。
- 不修改宿主操作系统。
- 不实现或运行宿主机提权利用程序。
- 不将理论推断、受控模拟和真实漏洞复现混为一谈。

## 8. COW 状态转换与实验报告

**Pre-Condition**：

- 实际 COW 实现及其关键测试结果已经明确。
- 正式实验报告具有既定 Markdown 章节结构。

**Post-Condition**：

- 报告完整覆盖 COW 设计、核心实现、状态转换、测试和 Dirty COW 分析。
- 状态转换规则与实际 PTE 标记、物理页引用和代码行为一致。
- 保留其他成员已有实验报告内容。
- 不编造实验数据或开发经历。

**Case 1：COW 实现和测试全部完成**

按照现有报告格式填写：

1. Challenge 实验目的。
2. COW 整体设计。
3. 页面共享与权限控制。
4. 页故障处理流程。
5. 引用计数与资源回收。
6. 核心函数实现分析。
7. COW 状态转换表。
8. 测试过程和实际结果。
9. Dirty COW 分析。
10. 实际遇到的问题及解决方法。
11. 实验总结。

**Case 2：实现部分完成**

只记录已完成的实现和真实测试结果。

未完成部分放入技术审查文档，正式报告不得虚构其实现过程。

**Requirements**：

- 状态转换表至少包含独占可写、共享 COW、单引用 COW、复制后私有可写、原始只读、解除映射及错误状态。
- 明确各转换对应的 PTE 状态和引用计数变化。
- 按课程实验报告风格使用客观、断言式表述。
- 避免大量“不是……而是……”“没有……也没有……”等模板化语言。
- 重点介绍真实代码、接口、状态变化和实验结果。
- 保留现有报告的章节组织。
- 不修改无关章节。

## 9. 最终验收

**Pre-Condition**：

- 所有允许实施的 COW 修改已经完成。
- 已获得实际编译与测试结果。
- 已检查代码修改范围。

**Post-Condition**：

- 每项修改都有明确原因和测试依据。
- COW 机制的实际完成程度可以核实。
- 原有 Lab5 功能得到回归验证。
- Challenge 报告与当前实现保持一致。
- 未执行任何 Git 写操作。

**Case 1：完全通过**

COW 共享、写入复制、数据隔离、引用计数、资源回收、异常处理和回归测试均满足要求。

可将 Challenge 标记为完成。

**Case 2：部分通过**

存在尚未完成或无法验证的功能。

应记录具体问题、原因和影响，不得标记为完全完成。

**Case 3：存在严重回归**

COW 修改破坏原有 Lab5 基础功能或产生页表、内存管理问题。

应停止扩大修改范围，检查导致回归的具体变更，并在能够安全修复的条件下处理；否则记录阻碍及恢复建议，不执行 Git 写操作。

**Requirements**：

最终创建：

`docs/lab5_cow_implementation_audit.md`

说明：

- 实际修改的源码文件。
- 主要函数和修改原因。
- COW 页表标记及引用计数机制。
- COW 测试结果。
- 原版评分结果。
- Dirty COW 分析结果。
- 正式报告新增内容。
- 未解决问题与潜在风险。
- 对后续 Lab6 开发的影响。

终端最终汇报必须包含 COW 完成状态、测试情况、修改范围及输出文档路径。
`````