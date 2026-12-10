#include <3ds.h>

// task-6.66: replaces libctru's weak process end
// - libctru unmaps both heaps, then exits the process
// - workers still run, with stacks on those heaps
// - a worker waking in between faults
// - svcExitProcess ends them and frees the heaps
// - the kernel also closes the handles
extern "C" {
extern u32 __ctru_heap;
extern u32 __ctru_heap_size;
extern u32 __ctru_linear_heap;
extern u32 __ctru_linear_heap_size;
extern void (*__system_retAddr)(void);
void envDestroyHandles(void);
void __sync_fini(void);

void __attribute__((noreturn)) __libctru_exit(int)
{
    // A loader to return to needs the heaps back
    if (__system_retAddr) {
        u32 unused = 0;
        svcControlMemory(&unused, __ctru_linear_heap, 0x0, __ctru_linear_heap_size, MEMOP_FREE, (MemPerm)0);
        svcControlMemory(&unused, __ctru_heap, 0x0, __ctru_heap_size, MEMOP_FREE, (MemPerm)0);
        envDestroyHandles();
        __sync_fini();
        __system_retAddr();
    }
    // Workers stop here, their stacks still mapped
    svcExitProcess();
}
}
