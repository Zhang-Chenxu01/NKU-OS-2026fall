#!/usr/bin/env python3
"""Run isolated COW tests; never build or inject into the repository code tree."""
import argparse,json,os,pathlib,shutil,subprocess,tempfile
HERE=pathlib.Path(__file__).resolve().parent
CODE=HERE.parent.parent
QEMU=os.environ.get('QEMU','/opt/qemu-4.1.1/bin/qemu-system-riscv64')

def run(cmd,cwd,log,timeout=30):
    with log.open('wb') as f:
        try: return subprocess.run(cmd,cwd=cwd,stdout=f,stderr=subprocess.STDOUT,timeout=timeout).returncode
        except subprocess.TimeoutExpired: return 124

def boot(tree,name,root):
    build=run(['make','-j4','build-'+name],tree,root/(name+'.build.log'))
    rc=build or run([QEMU,'-machine','virt','-nographic','-bios','default','-device','loader,file=bin/ucore.img,addr=0x80200000'],tree,root/(name+'.log'),8)
    log=root/(name+'.log')
    s=log.read_text(errors='replace') if log.exists() else ''
    good=build==0 and rc==0 and 'all user-mode processes have quit.' in s and 'init check memory pass.' in s and 'kernel panic' not in s and 'user panic' not in s
    if name=='cowtest': good=good and 'COW user lifecycle PASS' in s and 'COW kernel checks PASS' in s and 'COW physical checks PASS' in s
    if name=='cowexec': good=good and 'COW exec parent isolation PASS' in s and s.count('hello pass.')==2
    expected={'exit':'exit pass.','hello':'hello pass.','forktest':'forktest pass.',
              'waitkill':'kill child1 ok.','yield':'yield pass.','pgdir':'Sv39 page table root=',
              'badarg':'badarg pass.','spin':'spin may pass.'}
    if name in expected: good=good and expected[name] in s
    if name in ('faultread','faultreadkernel','testbss'): good=good and s.count('trapframe at')==1
    return dict(name=name,build=build,rc=rc,passed=good,evidence=[l for l in s.splitlines() if 'COW ' in l],traps=s.count('trapframe at'))

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--output');ap.add_argument('--regression',action='store_true');a=ap.parse_args()
    root=pathlib.Path(a.output or tempfile.mkdtemp(prefix='cow-tests-')).resolve()
    if root == CODE or CODE in root.parents:
        ap.error('--output must be outside code/ (use /tmp)')
    root.mkdir(parents=True,exist_ok=True)
    tree=root/'tree';shutil.copytree(CODE,tree,ignore=shutil.ignore_patterns('obj','bin'))
    shutil.copy(HERE/'cowtest.c',tree/'user/cowtest.c')
    # Temporary test hooks only: original grading and production code stay intact.
    shutil.copy(HERE/'kernel_checks.c',tree/'kern/debug/cow_checks.c')
    p=tree/'kern/mm/pmm.c';s=p.read_text();key='struct Page *alloc_pages(size_t n) {'
    assert s.count(key)==1
    s=s.replace(key,key+"\n    extern int cow_fail_after;\n    if (cow_fail_after == 0) return NULL;\n    if (cow_fail_after > 0) cow_fail_after--;\n")
    p.write_text(s)
    p=tree/'kern/init/init.c';s=p.read_text().replace('vmm_init();','vmm_init();\n    extern void cow_kernel_checks(void); cow_kernel_checks();');p.write_text(s)
    # Resolve the dedicated user's physical-evidence page without adding an ABI.
    rc=run(['make','-j4'],tree,root/'initial.build.log');assert rc==0,'see initial.build.log'
    nm=subprocess.check_output(['riscv64-unknown-elf-nm',str(tree/'obj/__user_cowtest.out')],text=True)
    symbols={line.split()[2]:int(line.split()[0],16) for line in nm.splitlines() if len(line.split())==3}
    header='#define COW_TARGET 0x%xUL\n#define COW_PHASE 0x%xUL\n' % (symbols['cow_page'],symbols['cow_phase'])
    (tree/'kern/debug/cow_addresses.h').write_text(header)
    p=tree/'kern/debug/cow_checks.c';p.write_text(p.read_text().replace('/* USER_HOOK */',(HERE/'physical_checks.inc').read_text()))
    p=tree/'kern/syscall/syscall.c';s=p.read_text().replace('    print_pgdir();','    extern void cow_physical_check(void); cow_physical_check();');p.write_text(s)
    p=tree/'kern/trap/trap.c';s=p.read_text().replace('            print_trapframe(tf);\n            if (!trap_in_kernel(tf)', '            extern void cow_fault_failure_check(struct trapframe *);\n            cow_fault_failure_check(tf);\n            print_trapframe(tf);\n            if (!trap_in_kernel(tf)');p.write_text(s)
    image=(tree/'obj/__user_hello.out').read_bytes()
    (tree/'user/cow_image.inc').write_text('static unsigned char image[]={'+','.join(str(v) for v in image)+'};\n')
    shutil.copy(HERE/'cowexec.c',tree/'user/cowexec.c')
    results=[boot(tree,'cowtest',root)]
    results.append(boot(tree,'cowexec',root))
    fatal=root/'kernel-fatal';shutil.copytree(CODE,fatal,ignore=shutil.ignore_patterns('obj','bin'))
    p=fatal/'kern/init/init.c';s=p.read_text().replace('proc_init();','proc_init();\n    *(volatile unsigned *)0 = 1;');p.write_text(s)
    build=run(['make','-j4'],fatal,root/'kernel-fatal.build.log')
    rc=build or run([QEMU,'-machine','virt','-nographic','-bios','default','-device','loader,file=bin/ucore.img,addr=0x80200000'],fatal,root/'kernel-fatal.log',8)
    s=(root/'kernel-fatal.log').read_text(errors='replace') if (root/'kernel-fatal.log').exists() else ''
    results.append(dict(name='kernel-fatal',build=build,rc=rc,passed=build==0 and rc==124 and s.count('trapframe at')==1 and 'unhandled kernel page fault' in s,evidence=['expected S-mode panic; monitor stopped by timeout']))
    if a.regression:
        # Regression uses pristine production sources, without the dedicated hooks.
        tree=root/'regression';shutil.copytree(CODE,tree,ignore=shutil.ignore_patterns('obj','bin'))
        for name in ['exit','hello','forktest','forktree','waitkill','yield','pgdir','faultread','faultreadkernel','testbss','badarg','spin']:
            results.append(boot(tree,name,root))
    (root/'results.json').write_text(json.dumps(results,ensure_ascii=False,indent=2))
    print(root);print(json.dumps(results,ensure_ascii=False,indent=2))
    raise SystemExit(0 if all(x['passed'] for x in results) else 1)
if __name__=='__main__':main()
