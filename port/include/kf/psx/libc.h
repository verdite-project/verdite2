#ifndef KF_PSX_LIBC_H
#define KF_PSX_LIBC_H

// C library and BIOS file calls as the original sources use them. The game
// translation units are freestanding; each name binds to a kf_psx_* runtime
// symbol so it never resolves to the host C library by accident.

#include <kf/psx/sdk.h>

// The console's 32-bit long, for the original sources only (the host headers
// have their own u_long).
typedef u_int u_long;

#define KF_PSX_SYMBOL(name) __asm__("kf_psx_" #name)

#ifdef __cplusplus
extern "C" {
#endif

void *memcpy(void *destination, const void *source, __SIZE_TYPE__ size) KF_PSX_SYMBOL(memcpy);
void *memset(void *destination, int value, __SIZE_TYPE__ size) KF_PSX_SYMBOL(memset);
void *malloc(__SIZE_TYPE__ size) KF_PSX_SYMBOL(malloc);
void free(void *allocation) KF_PSX_SYMBOL(free);
int kf_psx_heap_used(void); // bytes in use, headers and all
int rand(void) KF_PSX_SYMBOL(rand);
void srand(unsigned int seed) KF_PSX_SYMBOL(srand);
int printf(const char *format, ...) KF_PSX_SYMBOL(printf);
void exit(int status) KF_PSX_SYMBOL(exit);
char *strcpy(char *destination, const char *source) KF_PSX_SYMBOL(strcpy);
char *strcat(char *destination, const char *source) KF_PSX_SYMBOL(strcat);
int strncmp(const char *left, const char *right, __SIZE_TYPE__ count) KF_PSX_SYMBOL(strncmp);
int abs(int value) KF_PSX_SYMBOL(abs);
int atoi(const char *string) KF_PSX_SYMBOL(atoi);

int open(const char *name, int mode) KF_PSX_SYMBOL(open);
int close(int file) KF_PSX_SYMBOL(close);
int lseek(int file, int offset, int origin) KF_PSX_SYMBOL(lseek);
int read(int file, void *buffer, int length) KF_PSX_SYMBOL(read);
int write(int file, const void *buffer, int length) KF_PSX_SYMBOL(write);
int erase(const char *name) KF_PSX_SYMBOL(erase);
int bios_delete(const char *name) KF_PSX_SYMBOL(delete);
int format(const char *device) KF_PSX_SYMBOL(format);
struct DIRENTRY *firstfile(const char *pattern, struct DIRENTRY *entry) KF_PSX_SYMBOL(firstfile);
struct DIRENTRY *nextfile(struct DIRENTRY *entry) KF_PSX_SYMBOL(nextfile);

#ifdef __cplusplus
}
#endif

#define FREAD 0x0001
#define FWRITE 0x0002
#define FNBLOCK 0x0004
#define FCREAT 0x0200
#define FTRUNC 0x0400
#define FASYNC 0x8000

#endif // KF_PSX_LIBC_H
