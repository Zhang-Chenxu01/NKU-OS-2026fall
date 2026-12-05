# Lab5 COW 测试用例

本目录随 Lab5 源码提交，包含用户测试、内核观测、失败注入和运行器。它不参与正常内核构建；运行器将当前 `code/` 复制到临时目录后接入测试，原内核、用户程序、Makefile 和原版评分工具保持原样。

配套文档：[独立设计报告](../../../report/cow_design.md)、[正式实验报告 4.5 节](../../../report/report.md#45-challengecopy-on-write)。

## 一、文件组成

| 文件 | 作用 |
|---|---|
| `cowtest.c` | 对齐目标页上的父/子先写、双方写、多代共享、单引用写入、AMO、跨页wait、非法访问、kill和连续16轮生命周期测试 |
| `cowexec.c` | 父子分别用同版本hello ELF执行exec，验证PID、父快照及坏ELF返回 |
| `kernel_checks.c` | 直接调用实际PMM/VMM接口，检查映射失败回滚、引用、跨页copyout、只执行页、别名计数和最终释放 |
| `physical_checks.inc` | 用PTE/物理页号/ref观测用户用例，并验证CLONE_VM、真实fork失败、wait失败重试和U态OOM |
| `run.py` | 构建隔离副本、临时接线、运行QEMU并按判据生成结果；只使用Python标准库 |
| `results/` | 提交目录接入后的真实运行结果、串口日志，以及单独标识的历史原版评分记录 |

`cow_image.inc` 与 `cow_addresses.h` 由运行器根据当前构建生成到临时副本，不需要预先提交。运行器不会为正常内核增加系统调用或调试接口。

## 二、执行方法

需要当前项目已有的GNU make、Python 3、`riscv64-unknown-elf-gcc/ld/nm` 和RISC-V系统QEMU。先按实验环境约定加载工具链：

```sh
source ~/.bashrc
source ~/OS/project/env.sh
```

在项目根目录运行，`--output` 指定尚未使用的临时目录：

```sh
# cowtest、cowexec，以及预期触发内核panic的隔离检查
python3 code/tests/cow/run.py --output /tmp/lab5-cow-check

# 同时执行12项原有重点用户程序回归
python3 code/tests/cow/run.py --output /tmp/lab5-cow-check-all --regression
```

不传 `--output` 时自动创建唯一的 `/tmp/cow-tests-*` 目录。输出目录必须在 `code/` 外，防止复制自身；重复运行使用新目录，不覆盖旧证据。

运行器优先读取环境变量 `QEMU`，未指定时使用 `/opt/qemu-4.1.1/bin/qemu-system-riscv64`。可使用实际安装位置：

```sh
QEMU=/opt/qemu-4.1.1/bin/qemu-system-riscv64 \
  python3 code/tests/cow/run.py --regression
```

最终生成 `results.json`、逐项 `.log` 与 `.build.log`。所有预期判据满足时运行器退出0，否则退出非零。每个正常QEMU场景限时8秒，必须出现完成与回收标记，不能仅凭QEMU正常关机判定成功。

## 三、专项测试矩阵

| 用例 | 输入与关键检查 | 预期结果 |
|---|---|---|
| fork真实共享 | 目标页写7后fork，子写之前检查父子mm、根、PTE和Page.ref | 管理结构独立，目标同PA，双方COW=1/W=0，ref2 |
| 子首次写 | 子写99，检查新PTE并读取父快照 | 子新PA、W=1/COW=0、ref1；父仍7 |
| 单引用COW | 子退出，父写原共享页 | 按实际完整复制策略更换PA，旧页最后引用释放 |
| 父先写及双方写 | 父fork后立即写11，子保留8再写22 | 双方隔离；父预热的可写TLB不能绕过降权 |
| 多代共享 | 目标页未写前子再fork | 三代同PA、ref3，写后分别分离 |
| Store/AMO | 子在共享页执行amoadd.w，5加3 | 子读取5并得到8，父仍5 |
| 跨页wait | 4字节退出码写入页尾起始的结果指针 | 两页均按需分离，结果为0x12345678 |
| 非法写 | 文本页、地址0、内核地址、栈guard | 父wait收取-E_FAULT，不能获得写权限 |
| CLONE_VM | 独立内核栈的worker共享当前mm并写88 | mm_count增加，叶ref不额外增加，写入可见；退出后mm仍有效 |
| 部分克隆失败 | 第二张目标表分配失败，首叶已共享 | 子清理撤销已取得引用，父保留合法COW |
| 真实fork失败 | 对实际alloc_pages设置0/1/2/3四档预算 | 均-E_NO_MEM，无子发布，页数及引用恢复 |
| COW分配失败 | 新数据页分配失败 | 提交前旧PTE/ref/内容保持，U态故障正常退出 |
| copyout中途失败 | 跨页写时第二页分离OOM | 用户内容尚未写，已分离页有效，可重试 |
| wait失败重试 | 退出码写回OOM后再次等待 | 第一次-E_INVAL且僵尸保留，重试写55并回收 |
| 权限及别名计数 | 只执行页共享、W+COW非法态、同页映射两个VA | 只执行页不增R/W/COW；非法态拒绝；两个叶计两份引用 |
| 显式立即复制 | share=false复制已有COW源 | 新独立页可写、无COW，不影响源快照 |
| 生命周期 | kill、坏ELF、父子exec、16轮fork/write/yield/exit/wait | 结果正确、可收割，无内核panic |
| 最后引用释放 | 解除全部测试映射与页表，SLOB预热后比较 | 空闲页精确恢复 |
| S态故障保留 | 另一副本在proc_init后内核写地址0 | 一次Trap并panic，monitor由8秒超时结束，预期rc124 |
| 受控身份模型 | 分离后故意写旧直映指针，再通过正确copyout写当前页 | 错误路径污染旧快照，正确路径保持隔离；明确为模型 |

## 四、内核证据的取得方式

`run.py` 只对临时副本进行以下操作：

1. 在实际 `alloc_pages` 入口加入 `cow_fail_after` 预算，接入 `kernel_checks.c`，在VMM初始化后执行检查。
2. 构建用户ELF，用nm获取 `cow_page/cow_phase` 地址，生成内核地址头，再加入物理观测片段。
3. 测试版sys_pgdir调用物理观测器。用户调用已有print_pgdir时，内核检查当前页与相关进程的PA/PTE/ref。正常sys_pgdir和ABI保持原样。
4. 在临时Trap致命分支前检查OOM瞬间的原映射，之后关闭注入，让正常do_exit回收。
5. 将hello ELF嵌入临时用户测试，执行父子exec；S态panic和原程序回归各用独立副本。

所有关键条件均由内核或用户断言检查。仅检查“父值不变”不足以证明COW，因为原立即复制也能满足；真实共享和延迟复制以PA/PTE/ref作为依据。

受控过期指针模型的危险写仅在临时测试内核执行。它没有文件映射、GUP或madvise对应机制，不是Linux Dirty COW漏洞复现，更不运行宿主提权程序。

## 五、结果记录与评分边界

`results/revalidation-2026-12-06/` 为本目录接入后的重新运行证据。`kernel-fatal` 的rc124属于明确的预期超时，其他用例要求构建0、运行0、回收完成且无panic。

`results/historical-grade-2026-12-02.log` 保存实现阶段的原版130/130评分。它是历史记录，本次补充测试材料不把它写成重新执行评分的结果；评分脚本和Makefile均未修改。

原版评分需要QEMU/GDB监听TCP端口。复测时在独立临时源码副本中执行原 `tools/inject.py` 和 `tools/grade.sh`，或在该副本调用原make grade；若沙箱拒绝socket，应取得相应运行许可，不能修改判据绕过。

本测试覆盖当前单hart、4KiB匿名私有映射。未穷举所有分配点、未验证SMP、swap、文件后备映射或无限期压力。
