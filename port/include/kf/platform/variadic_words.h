#ifndef KF_PLATFORM_VARIADIC_WORDS_H
#define KF_PLATFORM_VARIADIC_WORDS_H

/* The original game reads its variable arguments as an array of 32-bit words
 * from the last named parameter's address, as they lie in the MIPS argument
 * area. That is undefined in C and wrong wherever a named parameter is not
 * stored next to the variable ones (the sanitizer build). VariadicWords gives
 * the same view over a va_list: word 0 is the last named parameter, and word n
 * is read from the va_list on first use, so a function reads only the words
 * its callers pass. The game passes every variable argument as one word
 * (integers and 32-bit pointers; the port is 32-bit), read as long, the
 * game's long. */

#include <stdarg.h>

enum { VARIADIC_WORDS_CAPACITY = 8 };

typedef struct VariadicWords {
    va_list *list;
    long words[VARIADIC_WORDS_CAPACITY];
    long fetched; /* words[0..fetched] are read */
} VariadicWords;

/* Starts the view; list must already be va_start-ed after last_named. */
static inline void variadic_words_start(VariadicWords *view, va_list *list, long last_named) {
    view->list = list;
    view->words[0] = last_named;
    view->fetched = 0;
}

/* Word index (1 is the first variable argument). An index past the capacity
 * reads as 0 rather than past the array. */
static inline long variadic_word(VariadicWords *view, long index) {
    if (index < 0 || index >= VARIADIC_WORDS_CAPACITY)
        return 0;
    while (view->fetched < index) {
        view->fetched++;
        view->words[view->fetched] = va_arg(*view->list, long);
    }
    return view->words[index];
}

#endif /* KF_PLATFORM_VARIADIC_WORDS_H */
