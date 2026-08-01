#include "libultra/libultra.h"
#include "libultra/osThread.h"
#include "_mem.h"

#ifndef GAMECUBE
#include <stdint.h>
#endif

void osCreateThread2(OSThread* t, OSId id, void(*entry)(void*), void* arg, void* stack_pointer, size_t stack_size, OSPriority priority){
#ifndef GAMECUBE
    // Console code commonly carries cached addresses through signed 32-bit
    // integers. Canonicalize those addresses before native pointer arithmetic.
    stack_pointer = (void*)(uintptr_t)(u32)(uintptr_t)stack_pointer;
    memset((u8*)stack_pointer - stack_size, 0xfd, stack_size);
#else
    memset((void*)((int)stack_pointer - stack_size),0xfd, stack_size);
#endif

    OSCreateThread(t, (void*)entry, arg, stack_pointer, stack_size, (0x1f - priority), 1);
} 
