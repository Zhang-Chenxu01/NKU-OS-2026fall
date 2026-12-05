# Lab5 Challenge 1：Copy on Write 设计报告

本报告与 [正式实验报告4.5节](report.md#45-challengecopy-on-write)、[测试用例及复现说明](../code/tests/cow/README.md) 一同提交。实现代码位于现有 `code/kern` 和 `code/libs` 中。2026-12-02完成实现与验证。

## 一、目标与实现范围

普通fork建立独立的子进程mm、VMA和页表，用户数据页在首次写入前共享物理内存。原可写私有页进入只读COW状态；合法写入触发页故障，由写者获得内容相同的独立可写页。原始只读页保持原权限。CLONE_VM继续共享整个mm，写入对该mm使用者可见。

实现保持已有数据结构布局、系统调用ABI、first-fit分配算法、调度和Trap现场保存恢复。范围为单hart、4KiB匿名私有用户映射。单引用COW页也完整复制，以统一共享页和单引用页的失败处理。

## 二、数据结构与权限模型

| 状态或计数 | 含义 |
|---|---|
| VMA的VM_WRITE | 地址区间具有合法写授权，不随COW临时写保护改变 |
| PTE_W | 当前硬件是否允许直接写该映射 |
| PTE_COW=0x100 | 使用Sv39 RSW bit8，表示保留私有写授权的临时只读映射 |
| Page.ref | 对用户数据页表示受管理的叶映射引用数；页表等其他页用途另按既有规则管理 |
| mm_count | 使用同一个mm的进程数，与数据页叶引用分开维护 |

合法COW页满足V/U/R=1、W=0、COW=1，所属VMA允许写入且不位于栈guard。物理页地址通过现有PTE_ADDR提取，低十位被屏蔽，COW位不影响地址转换。每个PTE保存自己的COW状态，不给Page增加全局COW字段。

原始只读页的W/COW均为0。VM_WRITE本身不足以把一个没有COW授权的只读PTE改成可写。W与COW同时置位、缺用户权限、非法物理范围或无有效引用的页均不能恢复。

## 三、接口与控制流

### 3.1 fork建立共享映射

```text
do_fork → copy_mm → 新mm与独立根页表
                    → 锁父mm → dup_mmap
                               → mm_map复制VMA
                               → copy_range(share=true)
                                  → 子页共享插入 → 父页清W/设COW → sfence.vma
```

[copy_range](../code/kern/mm/pmm.c) 保留签名 `int copy_range(pde_t *to, pde_t *from, uintptr_t start, uintptr_t end, bool share)`。true用于独立页表之间的私有COW克隆，false保留立即复制。CLONE_VM由copy_mm处理，不进入本逐页路径。

每个有效源页先检查用户叶、合法权限、物理范围和引用，确认目标为空。原可写页按以下顺序操作：

```c
perm = (perm & ~PTE_W) | PTE_COW;
ret = page_insert(to, source, start, perm);
/* 插入成功后，父页同页降权不改变引用。 */
*src = (*src & ~PTE_W) | PTE_COW;
tlb_invalidate(from, start);
```

实际代码在插入失败时直接返回错误。先成功取得子叶引用再改父PTE，且修改段不调度，避免共享期间父进程仍能直接写。原只读页直接共享、不设COW，保留只执行页原权限；已有COW页再次fork只取得新引用；空洞保持未映射。false分支复制已有COW源时，为新独立页恢复W并清COW。

[dup_mmap](../code/kern/mm/vmm.c) 保持VMA管理结构独立，先登记目标VMA，再复制其已映射页，检查PTE写授权与VM_WRITE一致。[copy_mm](../code/kern/process/proc.c) 继续保留原有CLONE_VM语义和子mm失败清理流程，无需改造do_fork主流程。

### 3.2 写故障分离

```text
U态Store/AMO Page Fault
    → exception_handler
    → cow_resolve_write(mm, badvaddr)
       → 验证VMA、PTE和物理页
       → alloc_page → 复制PGSIZE → page_insert替换当前叶
       → 设置W/A/D、清COW、同步TLB，X页执行fence.i
    → 保持epc，返回后重试原store/AMO
```

[异常分发](../code/kern/trap/trap.c) 仅在用户store fault时尝试恢复；load/fetch、普通非法写和未映射访问仍走原用户退出路径。内核态故障保持panic，不通过放宽S态恢复规则掩盖copyout问题。

[cow_resolve_write](../code/kern/mm/vmm.c) 是唯一新增的跨模块恢复入口，其余辅助函数为static。分离始终先分配并复制，再调用page_insert替换，不先解除旧页。单引用也完整复制，避免未经证明地把所有ref==1页认作可原地扩权。

### 3.3 内核用户内存写回

copy_to_user按“全范围验证—完成必要分离—逐页写入”执行。每次真正写入前重新从当前PTE取得目标物理页，防止通过分离前保存的直映指针修改另一快照。user_mem_check保持逻辑权限校验职责，不因COW清W而拒绝合法用户参数。

do_wait先把退出码保存到内核局部变量，经copy_to_user写回成功后才摘链、释放内核栈和PCB。写回失败返回-E_INVAL并保留僵尸，父进程能够重试。可信内核调用的mm=NULL分支保留原地址检查和复制规则。

## 四、引用与资源所有权

| 操作 | 引用与释放责任 |
|---|---|
| page_insert新增子叶 | 自动增加目标页引用，COW层不额外ref++ |
| 父PTE同页降权 | 只改权限，不增减Page.ref |
| COW替换当前叶 | page_insert取得新页引用并解除旧叶引用；旧页归零时释放 |
| page_remove | 清PTE、同步TLB后递减引用，归零free |
| CLONE_VM | 只增加mm_count，多个进程使用同一个PTE，不额外计数据页叶引用 |
| exit或exec | 沿原mm_count和exit_mmap回收路径处理；其他mm的共享叶继续有效 |
| 最后叶解除 | 物理页引用归零，按现有PMM规则释放 |

页表页与根页的所有权仍由现有地址空间管理负责，普通COW fork不共享用户中间页表。同一个物理页经两个虚拟地址映射时存在两份叶引用。当前没有用户mmap私有别名接口，本设计未扩展为通用别名关系维护系统。

## 五、状态转换表

表中C为PTE_COW，n为指向同一用户数据页的受管理叶映射数。

| 原状态 | 事件 | 转换后映射 | 引用变化 |
|---|---|---|---|
| 独占可写，W1/C0 | 普通fork | 父子同PA，双方W0/C1 | n→n+1 |
| 共享COW，W0/C1，n>1 | 合法写 | 当前mm新PA/W1/C0，其他保持旧PA/COW | 旧n→n-1，新0→1 |
| 单引用COW，W0/C1，n=1 | 合法写 | 完整复制为新PA/W1/C0 | 旧1→0释放，新0→1 |
| 复制后私有可写，W1/C0 | 后续写 | 直接写，PA保持 | 不变 |
| 原始只读，W0/C0 | fork | 保持原R/X/U权限，共享PA且无COW | n→n+1 |
| 原始只读，W0/C0 | 写 | 拒绝；U态以-E_FAULT退出 | 随正常退出解除引用 |
| 已有COW，W0/C1 | 再fork | 标记保留并共享 | n→n+1 |
| 无映射 | fork | 保持空洞 | 无 |
| 有效用户叶 | 解除映射 | 当前叶无效 | n→n-1，到0释放 |
| W+COW等非法状态 | fault/copyout | 拒绝扩权 | 提交前不变 |
| 有效COW | 分离OOM | 保留原PTE和内容 | 提交前不变 |

不变量：真正只读页不获得私有写授权；共享私有快照不能通过可写用户叶绕过分离；每个新叶取得一次引用，每个解除叶释放一次；有效PTE不指向已释放页；copyout写入的是当前mm经验证的页面。

## 六、失败处理与同步

fork部分成功后失败，由copy_mm销毁子mm，解除已建子叶、回收空表、根和VMA。父已经降权的页保留合法COW，内容和逻辑写权限仍有效。这是语义回滚，不保证父PTE逐位还原；不能把所有COW页盲目恢复W，因为可能仍与先前创建的子进程共享。

COW新页分配失败时旧映射不变；插入失败只释放未安装的新页。copyout第二页分离失败时，第一张已私有化的页可保留，用户内容尚未开始写；wait失败不丢弃僵尸。最后引用释放复用page_remove机制，不另加一套退出回收。

父写保护与页替换使用现有tlb_invalidate执行sfence.vma，X页复制/写回还执行fence.i。当前实现以单hart关中断、不调用schedule的段保持检查、复制和提交一致；恢复/copyout不新增会等待调度的mm_lock，fork保留原父mm锁。未来加入多核、内核抢占或阻塞分配时必须重审这些条件。

## 七、测试方案与结果

提交的 [测试说明](../code/tests/cow/README.md) 给出完整用例矩阵和一条命令运行方式：

```sh
python3 code/tests/cow/run.py --regression
```

验证分为三层：用户观察写入隔离和退出码；内核直接检查PA/PTE/ref/mm_count，证明物理共享及首写分离；实际分配失败注入验证回滚。测试仅在复制出来的树中接线，生产源码与原评测框架保持原样。

专项覆盖普通共享、双方首写、多代、单引用、AMO、只读/洞/非法PTE、跨页copyout、wait失败重试、CLONE_VM、exec、kill、连续16轮生命周期与最终释放。另对12项原用户程序回归，并单独检查S态故障仍致命。S态故障用例的预期结果是一次Trap后panic、monitor由超时停止，rc124单独标识，不作为正常退出。

2026-12-06在新的提交路径重新执行，两项专项、一次预期S态panic检查及12项原用户程序回归，共15组均满足预期判据，结果见 [结构化记录](../code/tests/cow/results/revalidation-2026-12-06/results.json)。实现阶段2026-12-02原版评分为130/130，其原始日志另以历史日期保存。

## 八、Dirty COW分析与边界

实验指导书给出的 [Dirty COW说明](https://dirtycow.ninja/) 涉及Linux私有只读映射的COW竞争。当前内核没有文件页缓存、私有文件mmap、madvise丢弃重取、GUP固定/强制写和/proc/self/mem，无法等价复现该Linux漏洞。

测试内核用两个真实mm构造受控页面身份模型：先保存旧页直映指针，COW替换后故意通过旧指针写入，检查旧快照被污染；再通过正确copyout写当前页，检查其他快照保持原值。模型验证写授权、当前页面身份与最终写入对象必须一致。危险写只存在于临时测试副本，不执行宿主提权程序，不将模型写成CVE复现。

本设计未覆盖SMP、远程TLB同步、swap、文件支持映射、所有失败点的穷举和无限期压力。完整复制策略下，单引用COW也可能OOM；后续若实现原地恢复优化，需要先证明Page.ref和映射所有权足以表示独占。

## 九、源码索引与提交对应

| 源码 | 已有实现职责 |
|---|---|
| [pmm.c](../code/kern/mm/pmm.c)、[pmm.h](../code/kern/mm/pmm.h) | 页面共享/立即复制、父降权、引用与映射接口 |
| [vmm.c](../code/kern/mm/vmm.c)、[vmm.h](../code/kern/mm/vmm.h) | VMA复制、写授权验证、COW恢复及copyout |
| [proc.c](../code/kern/process/proc.c) | 复用fork/exit/exec生命周期，wait显式写回 |
| [trap.c](../code/kern/trap/trap.c) | 用户store故障尝试恢复，成功原PC重试 |
| [riscv.h](../code/libs/riscv.h) | PTE_COW软件位及既有异常常量 |

实现代码、测试源和本设计报告均位于现有Lab5的 `code/`、`report/` 目录中。
