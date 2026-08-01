#include "libc64/__osMalloc.h"
#include "libc64/malloc.h"

OSArena malloc_arena;

#ifdef GAMECUBE
extern void* malloc(size_t size) {
    return __osMalloc(&malloc_arena, size);
}

extern void free(void* ptr) {
    __osFree(&malloc_arena, ptr);
}
#endif

extern void DisplayArena(void) {
    __osDisplayArena(&malloc_arena);
}

#ifdef GAMECUBE
extern void GetFreeArena(u32* max, u32* free, u32* alloc)
#else
extern void GetFreeArena(size_t* max, size_t* free, size_t* alloc)
#endif
{
    #ifdef GAMECUBE
    //TODO
    __osGetFreeArena(&malloc_arena, max, free, alloc);
    #elif defined(LIBPORPOISE_PORT)
    u32 max32 = 0;
    u32 free32 = 0;
    u32 alloc32 = 0;

    __osGetFreeArena(&malloc_arena,
                     max != NULL ? &max32 : NULL,
                     free != NULL ? &free32 : NULL,
                     alloc != NULL ? &alloc32 : NULL);

    if (max != NULL) {
        *max = max32;
    }
    if (free != NULL) {
        *free = free32;
    }
    if (alloc != NULL) {
        *alloc = alloc32;
    }
    #endif
}
#ifdef GAMECUBE
extern void MallocInit(void* start, u32 size) 
#else
extern void MallocInit(void* start, size_t size) 
#endif
{
    #ifdef GAMECUBE
    //TODO
    __osMallocInit(&malloc_arena, start, size);
    #elif defined(LIBPORPOISE_PORT)
    __osMallocInit(&malloc_arena, (u8*)start, (s32)size);
    #endif
}

extern void MallocCleanup(void) {
    __osMallocCleanup(&malloc_arena);
}
