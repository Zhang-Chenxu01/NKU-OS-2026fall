#include <stdio.h>
#include <ulib.h>
#include <error.h>
#include "cow_image.inc"
static volatile int value = 7;
static unsigned char bad[128];
int main(void) {
    int pid = fork(), code = -1; assert(pid >= 0);
    if (pid == 0) {
        value = 99;
        assert(exec("bad", 3, bad, sizeof(bad)) == -E_INVAL_ELF && value == 99);
        cprintf("COW exec child before pid=%d\n", getpid());
        int ret = exec("cow-child", 9, image, sizeof(image)); panic("exec returned %d", ret);
    }
    assert(waitpid(pid, &code) == 0 && code == 0 && value == 7);
    cprintf("COW exec parent isolation PASS pid=%d\n", getpid());
    int ret = exec("cow-parent", 10, image, sizeof(image)); panic("exec returned %d", ret);
}
