/*
 * ff_libc.c: string functions used by the original FlashFloppy modules and
 * missing from v49's src/libc.c. Copied from the selector's
 * amiga/tinynix/libnix.c, written and released by Keir Fraser.
 */
#include <stddef.h>

size_t strlen(const char *s);
char *strncpy(char *dest, const char *src, size_t n);
int strncmp(const char *s1, const char *s2, size_t n);

char *strncpy(char *dest, const char *src, size_t n)
{
    char *p = dest;
    while (n-- && ((*p++ = *src++) != '\0'))
        continue;
    return dest;
}

size_t strlen(const char *s)
{
    const char *p = s;
    while (*p != '\0')
        p++;
    return (size_t)(p - s);
}

int strncmp(const char *s1, const char *s2, size_t n)
{
    while (n--) {
        int diff = *s1 - *s2;
        if (diff || !*s1)
            return diff;
        s1++; s2++;
    }
    return 0;
}
