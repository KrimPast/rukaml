#ifndef RUKAML_STDLIB_H
#define RUKAML_STDLIB_H

#include <stdbool.h>
#include <stdint.h>

#if __amd64__
typedef uint64_t *value;
#endif

void rukaml_initialize (uint64_t ebp, int argc, char **argv);

void dfs (uint64_t *allocated, uint64_t *root);

void rukaml_gc_compact (uint64_t rsp);
void rukaml_gc_print_stats (void);
void rukaml_print_alloc_closure_count (void);

void rukaml_print_int (int64_t);
void rukaml_print_int_kaml (int64_t);

void **rukaml_array_stdin (void);

void *rukaml_stdin (void);
void *rukaml_stdout (void);
void *rukaml_stderr (void);

void *rukaml_open_in (void **path);
void *rukaml_open_out (void **path);
void rukaml_close_channel (void *channel);

int64_t rukaml_input_char (void *channel);
int64_t rukaml_end_of_input (void *channel);

void **rukaml_string_of_char_list (void **chs);
bool rukaml_string_equal (void **left, void **right);
char rukaml_string_nth (void **str, uint64_t n);

void *rukaml_alloc_printf_closure (void **fmt);
void *rukaml_alloc_fprintf_closure (void *out_channel, void **fmt);
void *rukaml_alloc_sprintf_closure (void **fmt);

void *rukaml_alloc_block (uint64_t size, uint64_t tag);
value rukaml_alloc_extra_args (uint64_t args);

uint64_t rukaml_block_size (void **obj);
uint64_t rukaml_block_tag (void **obj);
void *rukaml_block_nth (void **obj, uint64_t n);

void *rukaml_field (void **obj, uint64_t n);

uint64_t rukaml_equal_struct (void **left, void **right);

void rukaml_array_set (void **arr, uint64_t n, void *a);

void rukaml_match_failure ();

typedef void *(*fun6) (void *, void *, void *, void *, void *, void *);

void *rukaml_apply1 (value f, value arg);
void *rukaml_apply2 (value f, value arg1, value arg2);
void *rukaml_apply3 (value f, value arg1, value arg2, value arg3);
void *rukaml_applyN (value f, int64_t argc, value arg1, value arg2, value arg3,
                     value *in_extra_args);

void *rukaml_alloc_pair (void *l, void *r);

void *rukaml_alloc_closure (void *func, int32_t argsc);

void *rukaml_argv (void);

#endif // RUKAML_STDLIB_H
