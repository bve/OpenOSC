#include <errno.h>
#include <stddef.h>
#include <stdint.h>

/* newlib's _sbrk_r copies this syscall error into its caller's reentrancy state. */
#undef errno
extern int errno;

extern unsigned char _end[];
extern unsigned char _heap_limit[];

/* The caller lives in the toolchain archive outside the LTO unit. */
__attribute__((used)) void *_sbrk(ptrdiff_t increment)
{
    static uintptr_t current = (uintptr_t)_end;
    const uintptr_t previous = current;
    if (increment >= 0) {
        const uintptr_t growth = (uintptr_t)increment;
        if (growth <= (uintptr_t)_heap_limit - current) {
            current += growth;
            return (void *)previous;
        }
    } else {
        /* Unsigned negation also handles PTRDIFF_MIN. */
        const uintptr_t shrink = (uintptr_t)0 - (uintptr_t)increment;
        if (shrink <= current - (uintptr_t)_end) {
            current -= shrink;
            return (void *)previous;
        }
    }
    errno = ENOMEM;
    return (void *)-1;
}
