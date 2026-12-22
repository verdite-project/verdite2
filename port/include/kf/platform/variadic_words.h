#ifndef KF_PLATFORM_VARIADIC_WORDS_H
#define KF_PLATFORM_VARIADIC_WORDS_H

/* The original game reads its variable arguments as an array of 32-bit words
 * from the last named parameter's address, as they lie in the MIPS argument
 * area. That is undefined in C and wrong wherever a named parameter is not
 * stored next to the variable ones (the sanitizer build). VariadicWords gives
 * the same view over a va_list: word 0 is the last named parameter, and word n
 * is read from the va_list on first use, so a function reads only the words
 * its callers pass.
 *
 * The game passes every variable argument as an integer or a pointer. On the
 * hosts the port supports each takes one slot as wide as a pointer, so a word is
 * read as such a slot; an integer is its low 32 bits (the rest is not defined). */

#include <stdarg.h>

enum { VARIADIC_WORDS_CAPACITY = 8 };

typedef struct VariadicWords {
    va_list *list;
    __INTPTR_TYPE__ words[VARIADIC_WORDS_CAPACITY];
    int fetched; /* words[0..fetched] are read */
} VariadicWords;

/* Starts the view; list must already be va_start-ed after last_named. */
static inline void variadic_words_start(VariadicWords *view, va_list *list, __INTPTR_TYPE__ last_named) {
    view->list = list;
    view->words[0] = last_named;
    view->fetched = 0;
}

/* Argument index (1 is the first variable argument) as passed, integer or
 * pointer. An index past the capacity reads as 0 rather than past the array. */
static inline __INTPTR_TYPE__ variadic_slot(VariadicWords *view, int index) {
    if (index < 0 || index >= VARIADIC_WORDS_CAPACITY)
        return 0;
    while (view->fetched < index) {
        view->fetched++;
        view->words[view->fetched] = va_arg(*view->list, __INTPTR_TYPE__);
    }
    return view->words[index];
}

/* Argument index, passed as an integer. */
static inline int variadic_word(VariadicWords *view, int index) { return (int)variadic_slot(view, index); }

/* Argument index, passed as a pointer. */
static inline const void *variadic_pointer(VariadicWords *view, int index) {
    return (const void *)variadic_slot(view, index); // NOLINT(performance-no-int-to-ptr): the slot is a pointer
}

#endif /* KF_PLATFORM_VARIADIC_WORDS_H */
