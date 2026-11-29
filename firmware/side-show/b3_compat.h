/* side-show: compiled copy of vendor/b3_compat.h. */
/* Engine debug asserts are compiled out in the firmware. */
#ifndef assert
#define assert(x) ((void)0)
#endif
#ifndef isnan
#define isnan(x) ((x) != (x))
#endif
/* B3 firmware - freestanding compatibility layer for the Beatrix/setBfree C engine.
 * SPDX-License-Identifier: AGPL-3.0-or-later
 * See LICENSE and NOTICE.txt in this folder for the Beatrix/setBfree notices.
 */
#ifndef B3_COMPAT_H
#define B3_COMPAT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* --- static arena allocator (the VIBE firmware has no heap) ---------------- */
void *b3_malloc(size_t n);
void *b3_calloc(size_t n, size_t sz);
void *b3_realloc(void *p, size_t n);
void b3_free(void *p);
void b3_exit(int code);
void b3_abort(void);

/* --- minimal C library ------------------------------------------------------ */
int b3_rand(void);
#define RAND_MAX 0x7fffffff
int abs(int v);
long labs(long v);
void *memset(void *d, int c, size_t n);
void *memcpy(void *d, const void *s, size_t n);
void *memmove(void *d, const void *s, size_t n);
int memcmp(const void *a, const void *b, size_t n);
size_t strlen(const char *s);
int strcmp(const char *a, const char *b);
int strncmp(const char *a, const char *b, size_t n);
char *strcpy(char *d, const char *s);
char *strncpy(char *d, const char *s, size_t n);
char *strchr(const char *s, int c);
char *b3_strpbrk(const char *s, const char *set);
int b3_strcasecmp(const char *a, const char *b);
int b3_strncasecmp(const char *a, const char *b, size_t n);
long strtol(const char *s, char **end, int base);
int atoi(const char *s);

/* --- no-op stdio: debug/config paths only ---------------------------------- */
typedef struct b3_file B3_FILE;
extern B3_FILE *b3_stdin;
extern B3_FILE *b3_stdout;
extern B3_FILE *b3_stderr;
B3_FILE *b3_fopen(const char *path, const char *mode);
int b3_fclose(B3_FILE *f);
int b3_fprintf(B3_FILE *f, const char *fmt, ...);
int b3_printf(const char *fmt, ...);
int b3_sprintf(char *buf, const char *fmt, ...);
int b3_snprintf(char *buf, size_t n, const char *fmt, ...);
int b3_sscanf(const char *buf, const char *fmt, ...);
int b3_fflush(B3_FILE *f);
void b3_perror(const char *s);

/* --- math, implemented with the SDK's DSP primitives ----------------------- */
double b3_sin(double x);
double b3_cos(double x);
double b3_tan(double x);
double b3_exp(double x);
double b3_exp2(double x);
double b3_log(double x);
double b3_log2(double x);
double b3_log10(double x);
double b3_pow(double a, double b);
double b3_sqrt(double x);
double b3_fabs(double x);
double b3_floor(double x);
double b3_ceil(double x);
double b3_rint(double x);
double b3_round(double x);
double b3_trunc(double x);
double b3_fmod(double x, double y);
double b3_remainder(double x, double y);
float b3_sinf(float x);
float b3_cosf(float x);
float b3_expf(float x);
float b3_exp2f(float x);
float b3_logf(float x);
float b3_log2f(float x);
float b3_log10f(float x);
float b3_powf(float a, float b);
float b3_sqrtf(float x);
float b3_fabsf(float x);
float b3_floorf(float x);
float b3_ceilf(float x);
float b3_rintf(float x);
float b3_roundf(float x);
float b3_truncf(float x);
float b3_fmodf(float x, float y);
float b3_remainderf(float x, float y);

#define B3_ISNAN(x) ((x) != (x))
#define B3_ISFINITE(x) ((x) == (x) && (x) < 1e300 && (x) > -1e300)

#ifdef __cplusplus
}
#endif

#endif /* B3_COMPAT_H */
