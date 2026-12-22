// The pieces that let 32-bit game code run on a 64-bit host: argument words read
// back from a va_list, and pointers kept in the 32 bits a disc or save record has.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <kf/lib/image_pointer.h>
#include <kf/platform/variadic_words.h>

#include <cstdarg>

u8 kf_image_anchor[1];

namespace {
struct Words {
    int integer;
    const void *pointer;
    int last, past_capacity;
};

Words read_words(int named, ...) {
    va_list list;
    va_start(list, named);
    VariadicWords view;
    variadic_words_start(&view, &list, named);
    // Out of order: word 3 fetches the two before it.
    const int last = variadic_word(&view, 3);
    const Words words = {variadic_word(&view, 1), variadic_pointer(&view, 2), last,
                         variadic_word(&view, VARIADIC_WORDS_CAPACITY)};
    va_end(list);
    return words;
}

int targets[4];
ImagePointer<int> stored;
} // namespace

TEST_CASE("argument words read back integers and pointers") {
    const Words words = read_words(1, -5, static_cast<const void *>(&targets[2]), 7);
    CHECK(words.integer == -5);
    CHECK(words.pointer == &targets[2]);
    CHECK(words.last == 7);
    CHECK(words.past_capacity == 0);
}

TEST_CASE("an image pointer is 32 bits and points back at the program's globals") {
    static_assert(sizeof(ImagePointer<int>) == 4);
    CHECK(static_cast<int *>(stored) == nullptr);
    stored = &targets[3];
    CHECK(static_cast<int *>(stored) == &targets[3]);
    stored = nullptr;
    CHECK(static_cast<int *>(stored) == nullptr);
    CHECK(stored.word() == 0);
}

TEST_CASE("an image pointer also carries a saved offset") {
    stored.set_word(36);
    CHECK(stored.word() == 36);
}
