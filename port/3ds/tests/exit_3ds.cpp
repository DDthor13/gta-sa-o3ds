#include <3ds.h>

#include <pthread.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

// Model process exit with a worker thread still touching stack:
// - the worker wakes each 1 ms and touches its stack
// - its stack lies in the application heap
// - svcExitProcess ends it 20 ms later, not at once

extern "C" {
u32 __ctru_heap = 0x08000000;
u32 __ctru_heap_size = 0x3000000;
u32 __ctru_linear_heap = 0x14000000;
u32 __ctru_linear_heap_size = 0x2000000;
void (*__system_retAddr)(void);
void __libctru_exit(int rc);
}

namespace {

int failures;
// Calls in order: F linear, H heap, E env, S sync, R loader, X exit
char calls[16];
int callCount;
volatile bool heapMapped;
volatile bool workerStop;
volatile int workerFaults;
volatile int workerWakes;
jmp_buf exited;

#define CHECK(condition) do { if (!(condition)) { printf("FAIL line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

void Call(char kind)
{
    if (callCount < (int)sizeof(calls) - 1)
        calls[callCount++] = kind;
    calls[callCount] = '\0';
}

void *Worker(void *)
{
    while (!workerStop) {
        usleep(1000);
        workerWakes++;
        if (!heapMapped)
            workerFaults++;
    }
    return NULL;
}

void Loader()
{
    Call('R');
}

}  // namespace

extern "C" {

Result svcControlMemory(u32 *addr_out, u32 addr0, u32, u32 size, MemOp op, MemPerm)
{
    CHECK(op == MEMOP_FREE);
    if (addr0 == __ctru_linear_heap && size == __ctru_linear_heap_size)
        Call('F');
    else if (addr0 == __ctru_heap && size == __ctru_heap_size) {
        Call('H');
        heapMapped = false;
    } else
        CHECK(!"unknown block");
    if (addr_out)
        *addr_out = addr0;
    return 0;
}

void envDestroyHandles(void)
{
    Call('E');
}

void __sync_fini(void)
{
    Call('S');
}

// The kernel ends the workers a little later
void svcExitProcess()
{
    Call('X');
    usleep(20000);
    longjmp(exited, 1);
}

}  // extern "C"

namespace {

// libctru 2.6.2's own order, from its disassembly
void __attribute__((noreturn)) LibctruExit(int)
{
    u32 unused = 0;
    svcControlMemory(&unused, __ctru_linear_heap, 0x0, __ctru_linear_heap_size, MEMOP_FREE, (MemPerm)0);
    svcControlMemory(&unused, __ctru_heap, 0x0, __ctru_heap_size, MEMOP_FREE, (MemPerm)0);
    envDestroyHandles();
    __sync_fini();
    if (__system_retAddr)
        __system_retAddr();
    svcExitProcess();
}

// One exit with a running worker; its faults
int ExitWithWorker(void (*exitFunction)(int))
{
    callCount = 0;
    calls[0] = '\0';
    heapMapped = true;
    workerStop = false;
    workerFaults = 0;
    workerWakes = 0;
    pthread_t worker;
    pthread_create(&worker, NULL, Worker, NULL);
    usleep(3000);
    if (!setjmp(exited))
        exitFunction(0);
    workerStop = true;
    pthread_join(worker, NULL);
    CHECK(workerWakes > 0);
    return workerFaults;
}

void Launcher()
{
    __system_retAddr = NULL;
    CHECK(ExitWithWorker(__libctru_exit) == 0);
    // The kernel frees the heaps with the process
    CHECK(strcmp(calls, "X") == 0);
}

// The model sees the fault in libctru's order
void LibctruOrder()
{
    __system_retAddr = NULL;
    CHECK(ExitWithWorker(LibctruExit) > 0);
    CHECK(strcmp(calls, "FHESX") == 0);
}

// A loader to return to keeps libctru's order
void ReturnAddress()
{
    __system_retAddr = Loader;
    ExitWithWorker(__libctru_exit);
    CHECK(strcmp(calls, "FHESRX") == 0);
    __system_retAddr = NULL;
}

}  // namespace

int main()
{
    Launcher();
    LibctruOrder();
    ReturnAddress();
    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("exit_3ds: all checks passed\n");
    return 0;
}
