/* Freestanding stand-ins for the C library the DOOM sources use. Force-included first in every engine file.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef CAM_PORT_H
#define CAM_PORT_H
#pragma clang diagnostic ignored "-Weverything"
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#if defined(__aarch64__)
/* Everything the engine can change lives in two sections, so that a second game starts from the same state
 * as the first (cam_sys.c saves the first section and clears the second). */
#pragma clang section data = "dm_data" bss = "dm_bss"
#endif
#define NORMALUNIX 1
typedef struct cam_file FILE;
#define stdout ((FILE *)0)
#define stderr ((FILE *)0)
#define fflush(f) ((void)0)
#define setbuf(f, b) ((void)0)
#define fclose(f) ((void)0)
#define getchar() 0
#define mkdir(a, b) (-1)
#define O_RDONLY 0
#define O_WRONLY 1
#define O_CREAT 0
#define O_TRUNC 0
#define O_BINARY 0
#define SEEK_SET 0
#define MAXINT		((int)0x7fffffff)	
#define MININT		((int)0x80000000)	
#define R_OK 4
#define alloca __builtin_alloca

void *memcpy(void *, const void *, size_t);
void *memset(void *, int, size_t);
void *memmove(void *, const void *, size_t);
int memcmp(const void *, const void *, size_t);

#define strlen d_strlen
#define strcpy d_strcpy
#define strncpy d_strncpy
#define strcmp d_strcmp
#define strncmp d_strncmp
#define strcasecmp d_strcasecmp
#define strncasecmp d_strncasecmp
#define strcat d_strcat
#define strupr d_strupr
#define toupper d_toupper
#define tolower d_tolower
#define isspace d_isspace
#define abs d_abs
#define atoi d_atoi
#define sprintf d_sprintf
#define printf d_printf
#define fprintf(f, ...) d_printf(__VA_ARGS__)
#define malloc d_malloc
#define free d_free
#define realloc d_realloc
#define exit d_exit
#define open(name, ...) d_open(name, __VA_ARGS__)
#define read(h, b, n) d_read(h, b, n)
#define write(h, b, n) d_write(h, b, n)
#define close(h) d_close(h)
#define lseek(h, o, w) d_lseek(h, o, w)
size_t d_strlen(const char *);
char *d_strcpy(char *, const char *);
char *d_strncpy(char *, const char *, size_t);
char *d_strcat(char *, const char *);
int d_strcmp(const char *, const char *);
int d_strncmp(const char *, const char *, size_t);
int d_strcasecmp(const char *, const char *);
int d_strncasecmp(const char *, const char *, size_t);
int d_toupper(int); int d_tolower(int); int d_isspace(int); int d_abs(int); int d_atoi(const char *);
int d_vsnprintf(char *, size_t, const char *, va_list);
int d_sprintf(char *, const char *, ...);
int d_printf(const char *, ...);
void *d_malloc(size_t);
void d_free(void *);
void *d_realloc(void *, size_t);
__attribute__((noreturn)) void d_exit(int);
int d_open(const char *, int, ...);
int d_read(int, void *, int);
int d_write(int, const void *, int);
int d_close(int);
int d_lseek(int, int, int);
static inline void cam_nofile(FILE *f, ...) { (void)f; }

int cam_filesize(int handle);
int cam_gamemode(void);
char *cam_wadname(void);
#endif
