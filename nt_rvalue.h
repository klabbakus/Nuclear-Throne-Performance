#ifndef NT_RVALUE_H
#define NT_RVALUE_H

#include <stdint.h>

typedef struct RValue {
    union {
        double   val;
        int32_t  i32;
        int64_t  i64;
        void    *ptr;
    };
    uint32_t flags; /* +0x08 */
    uint32_t kind;  /* +0x0c */
} RValue;

#endif
