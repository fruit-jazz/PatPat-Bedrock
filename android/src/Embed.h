#pragma once
// Puts a file into the library as it is. NAME and NAME_end are where it starts and ends.

#define PATPAT_EMBED(NAME, PATH)                                                                                       \
    asm(".section .rodata." #NAME ", \"a\"\n.global " #NAME "\n.hidden " #NAME "\n.global " #NAME "_end\n.hidden " #NAME \
        "_end\n" #NAME ":\n.incbin \"" PATH "\"\n" #NAME "_end:\n.previous\n");                                         \
    extern "C" unsigned char const NAME[] __attribute__((visibility("hidden")));                                       \
    extern "C" unsigned char const NAME##_end[] __attribute__((visibility("hidden")))
