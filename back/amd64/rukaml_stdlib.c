#include <assert.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "rukaml_stdlib.h"

/* #define clean_errno() (errno == 0 ? "None" : strerror(errno))
#define log_error(M, ...) fprintf(stderr, "[ERROR] (%s:%d: errno: %s) " M "\n",
__FILE__, __LINE__, clean_errno(), ##__VA_ARGS__)
#define assertf(A, M, ...)       \
  if (!(A))                      \
  {                              \
    log_error(M, ##__VA_ARGS__); \
    fflush(stderr);              \
    assert(A);                   \
  } */

#define DEBUG
#undef DEBUG

static uint64_t log_level = 0;

#define logGC(...)                                                             \
  if (log_level & 0x800)                                                       \
  printf(__VA_ARGS__)

#if __amd64__
typedef int64_t rukaml_int_t;
typedef uint64_t rukaml_uint_t;
#define Int_val(n) ((int64_t)n)
const size_t rukaml_word_size = 8;
#define PRIxVAL "lx"
#define PRIdVAL "ld"

#define HEADER(size, tag) ((uint64_t)((size << 10u) + (tag % 256u)))
#define SIZE(ptr) (*((uint64_t *)ptr - 1) >> 10)
#define TAG(ptr) (*((uint64_t *)ptr - 1) & 0xFF)

#define Val_int(n) ((value)n) // todo: add other values from rv64 backend

#define Set_field(dest, idx, newval) *((value *)dest + idx) = newval
#define Field(dest, idx) *((value *)dest + idx)

#define Clo_code(ans) (Field(ans, 0))
#define Clo_arity(ans) (Field(ans, 1))
#define Clo_received(ans) (Field(ans, 2))
#define Clo_arg(ans, i) (Field(ans, 3 + i))

#define Set_clo_code(ans, code) (ans[0] = code)
#define Set_clo_arity(ans, v) Set_field(ans, 1, v)
#define Set_clo_received(ans, v) Set_field(ans, 2, v)
#define Set_clo_arg(ans, i, v) Set_field(ans, 3 + i, v)
#endif

#define ARGS_IN_REGISTERS 5

// These two macroses are needed if we have va_arg function, but we are passed arguments via real Calling Convention
#define INIT_EXTRA_ARGS(start_value) void** extra_args; size_t argc_counter = start_value  
#define VA_ARG(var, va_list, type) \
  if (argc_counter == ARGS_IN_REGISTERS) \
    extra_args = va_arg(va_list, void **); \
  type var = (argc_counter < ARGS_IN_REGISTERS) \
    ? va_arg(va_list, type) \
    : (type)(uintptr_t)extra_args[argc_counter - ARGS_IN_REGISTERS]; \
  argc_counter++

// For convenient addressing of arguments
#define CC_GET(reg_args, regs_amount, extra_args, i) \
((i < regs_amount) ? (reg_args[i]) : (extra_args[i - regs_amount]))

#define CC3_GET(reg_args, extra_args, i) CC_GET(reg_args, 3, extra_args, i)


// normal 00, gray 01, black 11
#define MAKE_WHITE(ptr) (*ptr = (*ptr & ~(0b11 << 8)))
#define MAKE_GRAY(ptr) (*ptr = (*ptr | (0b01 << 8)))
#define MAKE_BLACK(ptr) (*ptr = (*ptr | (0b11 << 8)))

#define MAX_STRING_FROM_STDIN (2 << 15)

int HEAP_SIZE = 1024 * 1024;
const uint8_t Tuple_tag = 0;
const uint8_t Array_tag = 1;
const uint8_t Forward_tag = 250;
const uint8_t String_tag = 252;
const uint8_t Closure_tag = 247;
const uint8_t Extra_args_tag = 243;

void __mk_err_fatal(const char *file, int line, const char *msg) {
  fprintf(stderr, "[fatal] file=%s line=%d msg=\"%s\"\n", file, line, msg);
  fflush(stderr);
  exit(1);
}

void __mk_err_warning(const char *file, int line, const char *msg) {
  fprintf(stderr, "[warning] file=%s line=%d msg=\"%s\"\n", file, line, msg);
}

#define mk_err_fatal(msg) __mk_err_fatal(__FILE__, __LINE__, msg)
#define mk_err_warning(msg) __mk_err_warning(__FILE__, __LINE__, msg)

struct gc_stats {
  uint64_t gs_allocated_words; // allocated from beginning of the program
  uint64_t gs_current_bank;    // 0 = first bank, 1 = second
};

#define INITIAL_GC_STATIC_ROOTS_CAPACITY 64

struct gc_static_roots {
  uint64_t counter;
  uint64_t capacity;
  uint64_t **roots;
};

struct gc_data {
  uint64_t ebp;
  uint64_t *main_bank;
  uint64_t *main_bank_fin;
  uint64_t *backup_bank;
  uint64_t *backup_bank_fin;
  uint64_t allocated_words; // currently allocated
  struct gc_stats stats;
  struct gc_static_roots static_roots;
};

static struct gc_data GC = {
    .ebp = 0, .allocated_words = 0, .stats = {.gs_allocated_words = 0},
    // .static_roots is not compile-time constant, so it is not initialized here
};

void initialize_gc_static_roots() {
  GC.static_roots.capacity = INITIAL_GC_STATIC_ROOTS_CAPACITY;
  GC.static_roots.roots = (uint64_t **)(calloc(INITIAL_GC_STATIC_ROOTS_CAPACITY,
                                               sizeof(uint64_t *)));
  if (GC.static_roots.roots == NULL) {
    mk_err_fatal("memory allocation failed");
  }
  GC.static_roots.counter = 0;
}

void teardown_gc_static_roots() { free(GC.static_roots.roots); }

// TODO! (memory leak)
//  gc roots can not only be added but also disappear, at least in two cases:
//  1. shadowing of a global variable
//  2. mutation of a global variable
//  some mechanism for removing static roots is needed
void add_gc_static_root(void **static_root) {
  if (GC.static_roots.counter >= GC.static_roots.capacity) {
    uint64_t new_capacity = GC.static_roots.capacity * 2;
    uint64_t **new_roots = (uint64_t **)realloc(
        GC.static_roots.roots, new_capacity * sizeof(uint64_t *));
    if (new_roots == NULL) {
      mk_err_fatal("memory allocation failed");
    }
    GC.static_roots.capacity = new_capacity;
    GC.static_roots.roots = new_roots;
  }

  GC.static_roots.roots[GC.static_roots.counter++] = (uint64_t *)static_root;
}

uint64_t allocated_closures = 0;

static void *rukaml_sys_argv = NULL; // private field

void *rukaml_argv(void) // public getter
{
  return rukaml_sys_argv;
}

static void *rukaml_string_of_cstr(const char *cstr) {
  size_t len = strlen(cstr);
  size_t payload_words = (len + 7) / 8;
  void **str_block = rukaml_alloc_block(payload_words + 1, String_tag);
  memcpy(str_block, cstr, len);
  ((uint64_t *)str_block)[payload_words] = len;
  return str_block;
}

void rukaml_init_argv(int argc, char **argv) {
  if (argc < 1) {
    mk_err_fatal("argc < 1");
  }

#ifdef DEBUG
  printf("[debug] rukaml initialization: argc = %d\n", argc);
#endif

  void **arr = (void **)rukaml_alloc_block(argc, Array_tag);
  for (int n = 0; n < argc; n++) {
    char *nth = rukaml_string_of_cstr(argv[n]);
#ifdef DEBUG
    printf("[debug] rukaml initialization: argv[%d] = %s\n", n, nth);
#endif
    arr[n] = nth;
  }

  rukaml_sys_argv = arr;
}

void rukaml_initialize(uint64_t ebp, int argc, char **argv) {
  setbuf(stdout, NULL);
  {
    char *env = getenv("RUKAMLRUNPARAM");
    if (env) {
      char *temp;
      temp = strtok(env, ",");
      while (temp != NULL) {
        if (strlen(temp) <= 2 || temp[1] != '=')
          continue;

        switch (temp[0]) {
        case 'v': {
          uint64_t v = strtol(temp + 2, (char **)NULL, 10);
          log_level = v;
          break;
        }
        case 'm': {
          long v = strtol(temp + 2, (char **)NULL, 10);
          assert(v > 0);
          logGC("Setting heap size to be %ld words\n", v);
          HEAP_SIZE = (uint32_t)v;
          break;
        }
        default:
          fprintf(stderr, "Unrecongnized env switch\n");
          break;
        }
        temp = strtok(NULL, ",");
      }
    }
  }
  GC.ebp = ebp;
  logGC("%s. EBP=0x%lX\n", __func__, GC.ebp);
  const uint64_t size = sizeof(uint64_t *) * HEAP_SIZE;
  GC.main_bank = malloc(size);
  GC.main_bank_fin = GC.main_bank + HEAP_SIZE;
  GC.backup_bank = malloc(size);
  GC.backup_bank_fin = GC.backup_bank + HEAP_SIZE;
  GC.allocated_words = 0;
  GC.stats.gs_current_bank = 0;

  initialize_gc_static_roots();
  rukaml_init_argv(argc, argv);
  add_gc_static_root(&rukaml_sys_argv); // sys_argv needs to be a static root
  ; // because it's allocated via rukaml_alloc_block
  ; // otherwise GC may collect its block.
}

static bool is_old_bank(uint64_t *ptr) {
  return GC.main_bank <= ptr && ptr < GC.main_bank_fin;
}

static bool is_backup_bank(uint64_t *ptr) {
  return GC.backup_bank <= ptr && ptr < GC.backup_bank_fin;
}

void dfs(uint64_t *allocated, uint64_t *root) {
  if (is_backup_bank(root))
    return;
  if (!is_old_bank(root))
    return;

  uint8_t tag = TAG(root);
  logGC("%s root = 0x%lX, tag = %u\n", __func__, (uint64_t)root, tag);
  if (tag == Forward_tag)
    return;
  uint64_t size = SIZE(root);
  assert(size >= 1);
  if (*allocated + size + 1 > HEAP_SIZE)
    mk_err_fatal("GC: out of memory in backup bank");
  uint64_t *new_loc = GC.backup_bank + *allocated + 1;
  logGC("new_loc = 0x%lX\n", (uint64_t)new_loc);
  memcpy(new_loc - 1, root - 1, (size + 1) * sizeof(uint64_t));
  *allocated += size + 1;
  logGC("Copying %lX to %lX\n", (uint64_t)root, (uint64_t)(new_loc));
  root[-1] = HEADER(1, Forward_tag);
  root[0] = (uint64_t)new_loc;
  for (uint64_t i = 0; i < size; ++i) {
    uint64_t *child = (uint64_t *)new_loc[i];
    if (is_old_bank(child)) {
      if (TAG(child) != Forward_tag)
        dfs(allocated, child);
      new_loc[i] = *child;
    }
  }
  logGC("%s root = 0x%lX finished\n", __func__, (uint64_t)root);
}

void rukaml_gc_compact(uint64_t rsp) {
  assert(GC.ebp >= rsp);
  logGC("=== %s. EBP=0x%lX, RSP=0x%lX\n", __func__, GC.ebp, rsp);
  logGC("stack width = 0x%lX / 8\n", GC.ebp - rsp);
  uint64_t cur = GC.ebp;
  uint64_t new_size = 0;

  logGC("begin stack walking\n");
  for (uint64_t cur = GC.ebp; cur >= rsp; cur -= 8) {
    uint64_t *obj = *((uint64_t **)cur);
    if (GC.main_bank <= obj && obj < GC.main_bank_fin) {
      if (SIZE(obj) > HEAP_SIZE)
        continue;

      logGC("\t0x%lX a candidate?\n", (uint64_t)obj);
      if (TAG(obj) != Forward_tag) {
        dfs(&new_size, obj);
      }

      *((uint64_t *)cur) = *obj;
    }
  }

  logGC("begin static roots walking\n");
  for (uint64_t i = 0; i < GC.static_roots.counter; i++) {
    uint64_t *root = GC.static_roots.roots[i];
    uint64_t *obj = (uint64_t *)(*root);
    if (!is_old_bank(obj) || is_backup_bank(obj))
      continue;

    if (TAG(obj) != Forward_tag)
      dfs(&new_size, obj);

    *root = *obj;
  }

  GC.allocated_words = new_size;

  // swap banks
  uint64_t *tmp = GC.main_bank;
  GC.main_bank = GC.backup_bank;
  GC.backup_bank = tmp;
  GC.main_bank_fin = GC.main_bank + HEAP_SIZE;
  GC.backup_bank_fin = GC.backup_bank + HEAP_SIZE;
}

void rukaml_gc_print_stats(void) {
  printf("GC statistics\n");
  printf("Total allocations: %ld(words)\n", GC.stats.gs_allocated_words);
  printf("Currently allocated: %ld(words)\n", GC.allocated_words);
  printf("Current bank: %ld\n", GC.stats.gs_current_bank);
  fflush(stdout);
}

void rukaml_print_alloc_closure_count(void) {
  printf("Total closure allocations: %ld\n", allocated_closures);
  fflush(stdout);
}

// TODO: implement tagged int's to distinguish immediate values from heap blocks
// properly

// good implementation:
// #define IS_IMM(v) (((uint64_t)(v) & 1) == 1)
// #define IS_BLOCK(v) (((uint64_t)(v) & 1) == 0)
// #define BOX_IMM(v) (((int64_t)(v) << 1) | 1)
// #define UNBOX_IMM(v) (((int64_t)(v) >> 1))

// bad implementation:
#define IS_BLOCK(v)                                                            \
  (is_backup_bank((uint64_t *)v) || is_old_bank((uint64_t *)v))
#define IS_IMM(v) (!IS_BLOCK(v))

void rukaml_print_int(int64_t x) {
  printf("%s %ld\n", __func__, x);
  fflush(stdout);
}

void rukaml_print_int_kaml(int64_t x) {
  rukaml_print_int(x);
}

void **rukaml_array_stdin(void) {
  char buf[MAX_STRING_FROM_STDIN];
  int code = scanf("%s", buf);
  if (!code) {
    return rukaml_alloc_block(0, Array_tag);
  }
  size_t size = strlen(buf);
  void **arr = rukaml_alloc_block(size, Array_tag);

  for (int i = 0; i < size; i++) {
    arr[i] = (void *)((size_t)(buf[i]));
  }
  return arr;
}

void **rukaml_array_read_in(void **str) {
  int len = 0;
  while (str[len++] != 0)
    ;
  char path[len];
  for (int i = 0; i < len; i++) {
    path[i] = (char)((size_t)str[i]);
  }

  FILE *fp = fopen(path, "r");
  if (!fp) {
    return rukaml_alloc_block(0, Array_tag);
  }

  fseek(fp, 0, SEEK_END);
  size_t size = ftell(fp);
  fseek(fp, 0, SEEK_SET);

  void **arr = rukaml_alloc_block(size, Array_tag);

  for (int i = 0; i < size; i++) {
    int c = fgetc(fp);
    arr[i] = (void *)((int64_t)(c));
  }
  fread(arr, sizeof(void *), size, fp);
  fclose(fp);
  return arr;
}

void rukaml_array_set(void **arr, uint64_t n, void *a) {
  assert(is_backup_bank((value)arr) || is_old_bank(((value)arr)));

  assert(TAG(arr) == Array_tag);
  if (n >= SIZE(arr)) {
    fprintf(stderr, "Index out of bounds");
    exit(1);
  }
  arr[n] = a;
  return;
}

void rukaml_match_failure() {
  fprintf(stderr, "Match failure\n");
  exit(1);
}

value rukaml_alloc_string(value len) {
  size_t payload_words_n = (Int_val(len) + rukaml_word_size) / rukaml_word_size;
  assert(payload_words_n * rukaml_word_size > len);
  void *block = rukaml_alloc_block(payload_words_n, String_tag);
  assert(TAG(block) == String_tag);
  assert(SIZE(block) == payload_words_n);
  memset(block, '\0', payload_words_n * rukaml_word_size);
  // log("payload_words_n = %u\n", payload_words_n);
  // printf("String created at addr = 0x%lX\n", block);

  return block;
}


typedef struct {
  void *code;
  int64_t argsc; // TODO(Kakadu): uint32_t or byte ???
  int64_t args_received;
  void *args[0];
} rukaml_closure;

value copy_closure(value src) {
  assert(IS_BLOCK(src));
  value dst = rukaml_alloc_closure(Clo_code(src), Int_val(Clo_arity(src)));
  assert(TAG(dst) == Closure_tag);
  assert(Clo_arity(dst) == Clo_arity(src));
  Set_clo_received(dst, Clo_received(src));
  assert(Clo_received(dst) == Clo_received(src));
  for (size_t i = 0; i < Int_val(Clo_received(src)); i++) {
    Set_clo_arg(dst, i, Clo_arg(src, i));
  }
  return dst;
}

void *rukaml_alloc_block(uint64_t size, uint64_t tag) {
  if (GC.allocated_words + size + 1 > HEAP_SIZE) {
    mk_err_fatal("Not enough memory");
  }
  uint64_t **rez = (uint64_t **)(GC.main_bank + GC.allocated_words);
  GC.allocated_words += size + 1;
  GC.stats.gs_allocated_words += size + 1;
  *rez = (uint64_t *)HEADER(size, tag);
  assert(SIZE(rez + 1) == size);
  assert(TAG(rez + 1) == tag);

  logGC("A block %lX is created. Allocated words = %lu\n", (uint64_t)(rez + 1),
        GC.allocated_words);

  return rez + 1;
}

uint64_t rukaml_block_tag(void **obj) {
  // constant adt variants are lowered to int (TODO: adjust for tagged ones)
  if (IS_IMM(obj)) {
    return (uint64_t)(obj);
  }

  return TAG(obj);
}

uint64_t rukaml_block_size(void **obj) {
  return SIZE(obj);
}

void *rukaml_block_nth(void **obj, uint64_t n) {
  return obj[n];
}

void *rukaml_field(void **obj, uint64_t n) { return obj[n]; }

void *rukaml_alloc_closure(void *func, int32_t argsc) {
  assert(func != NULL);
  assert(argsc > 0);

  size_t size = 3 + argsc;
  value *ans = (value *)rukaml_alloc_block(size, Closure_tag);
  assert(TAG(ans) == Closure_tag);
  assert(SIZE(ans) == size);
  allocated_closures += 1;

  Set_clo_code(ans, func);
  Set_clo_arity(ans, Val_int((rukaml_int_t)argsc));
  Set_clo_received(ans, Val_int(0));
#if RUKAML_DEBUG == 1
  // printf("\nstore code ptr = 0x%" PRIxPTR "\n", (Clo_code(ans)));
#endif
  memset(ans + 3, 0, argsc * sizeof(void *));
#if RUKAML_DEBUG == 1
  printf("%s argc = %" PRIdVAL ", ans = 0x%" PRIxPTR "\n\n", __func__,
         (int)Clo_arity(ans), (uintptr_t)ans);
  fflush(stdout);
#endif
  assert(Clo_arity(ans) == Val_int((rukaml_int_t)argsc));
  assert(Clo_received(ans) == Val_int(0));
  return ans;
}

#pragma GCC push_options 
#pragma GCC optimize ("O2") // For tail calls from apply1..applyN

void* rukaml_applyN(value f, int64_t argc, value arg1, value arg2, value arg3, value *in_extra_args) {
  // TODO: return support of this check
  // if (!IS_ON_HEAP(f)) {
  //   printf("%s, 0x%" PRIxVAL "\n", __func__,  (uintptr_t)f);
  //   printf("main bank:     0x%" PRIxPTR "...0x%" PRIxPTR "\n", GC.main_bank,
  //          GC.main_bank_fin);
  //   mk_err_fatal("closure is not on heap");
    // assert(IS_ON_HEAP(f));
  // }

  assert(TAG(f) == Closure_tag);
#if (RUKAML_DEBUG == 1)
  rukaml_trace_val(f, 2);
  log("%s argc = %" PRIx32 ", clo_val = 0x%" PRIxVAL "\n\n", __func__, argc,  (uintptr_t)f);
  fflush(stdout);

  log("%s Clo_code = 0x%" PRIxVAL "\n", __func__, (uintptr_t)(Clo_code(f)));
  log("%s Clo_arity = %" PRIdVAL ", Clo_received = %" PRIdVAL "\n\n", __func__,
      Int_val(Clo_arity(f)), Int_val(Clo_received(f)));

  for (size_t i = 0; i < Int_val(Clo_received(f)); ++i) {
    value arg = Clo_arg(f, i);
    if (IS_ON_HEAP(arg)) {
      rukaml_trace_val(arg, 7);
    } else
      log("    Arg %zu is not on heap: 0x%" PRIxVAL "\n", i,  (uintptr_t)arg);
  }
  fflush(stdout);
#endif
  // printf("f->arg_received = %u\n", f_closure->args_received);
  //  printf("%d\n", __LINE__);
  assert(Int_val(Clo_arity(f)) < 100);
  assert(Clo_received(f) < Clo_arity(f));
  value *in_regs = (value[]){arg1, arg2, arg3};
  if (Int_val(Clo_received(f)) + argc == Int_val(Clo_arity(f))) {
    // for full application we can omit copying closure
    size_t i = 0;
    fun6 callable = (fun6)(uintptr_t)(Clo_code(f));
    size_t received = Int_val(Clo_received(f));
    size_t arity = Int_val(Clo_arity(f));

    value *args_temp_space = malloc(rukaml_word_size * arity);
    // TODO: Add check if NULL

    for (i = 0; i < received; i++){
      args_temp_space[i] = Clo_arg(f, i);
    }
    
    for (i = 0; i < argc; i++){
      args_temp_space[received + i] = CC3_GET(in_regs, in_extra_args, i);
    }

    value out_regs[ARGS_IN_REGISTERS];
    value *out_extra_args = NULL;

    if (arity <= ARGS_IN_REGISTERS){
      for (i = 0; i < arity; i++){
        out_regs[i] = args_temp_space[i];
      }
    }
    else{
      for (i = 0; i < ARGS_IN_REGISTERS; i++){
        out_regs[i] = args_temp_space[i];
      }
      size_t extra_amount = arity - ARGS_IN_REGISTERS;
      out_extra_args = (value*)rukaml_alloc_extra_args(extra_amount);
      for (i = 0; i < extra_amount; i++){
        out_extra_args[i] = args_temp_space[ARGS_IN_REGISTERS + i];
      }
    }
    free(args_temp_space);
    return callable(out_regs[0], out_regs[1], out_regs[2], out_regs[3], out_regs[4], out_extra_args);
  } else {
    // There we have under application
    value ans_closure = copy_closure(f);

    for (size_t i = 0; i < argc; i++) {
      value arg = CC3_GET(in_regs, in_extra_args, i);
      size_t received = Int_val(Clo_received(ans_closure));
      Set_clo_arg(ans_closure, received, arg);
      received++;
      Set_clo_received(ans_closure, Val_int(received));
    }
#ifdef DEBUG
    printf("\nf->arg_received = %lu, f->argc = %lu\n",
           ans_closure->args_received, ans_closure->argsc);
    fflush(stdout);
#endif

    return ans_closure;
  }
  __builtin_unreachable();
}
void* rukaml_apply1(value f, value arg) {
  return rukaml_applyN(f, 1, arg, 0, 0, NULL);
}
void* rukaml_apply2(value f, value arg1, value arg2) {
  return rukaml_applyN(f, 2, arg1, arg2, 0, NULL);
}
void* rukaml_apply3(value f, value arg1, value arg2, value arg3) {
  return rukaml_applyN(f, 3, arg1, arg2, arg3, NULL);
}

#pragma GCC pop_options

uint64_t rukaml_string_len_imm(value str) {
  if (str == NULL) {
    mk_err_fatal("unexpected null ptr");
  }

  if (TAG(str) != String_tag) {
    mk_err_fatal("tag mismatch");
  }

  return (uint64_t)(str[SIZE(str) - 1]);
}

char rukaml_string_nth_imm(value str, uint64_t n) {
  if (str == NULL) {
    mk_err_fatal("unexpected null ptr");
  }

  if (TAG(str) != String_tag) {
    mk_err_fatal("tag mismatch");
  }

  uint64_t str_len = rukaml_string_len_imm(str);

  if (n >= str_len) {
    mk_err_fatal("index out of bounds");
  }

  return ((char *)str)[n];
}

char rukaml_string_nth(void **str, uint64_t n) {
  return rukaml_string_nth_imm((value)str, n);
}

char rukaml_string_len(void **str) {
  return rukaml_string_len_imm((value)str);
}

uint64_t rukaml_list_length(void **ls) {
  for (uint64_t size = 0;; ++size) {
    if (ls == 0) // [] lowered to int. TODO: adjust for tagged ints
    {
      return size;
    } else if (IS_BLOCK(ls) && (TAG(ls) == 1) &&
               (SIZE(ls) == 2)) // ( :: ) of 'a * 'a list
    {
      ls = (void **)(ls[1]);
    } else {
      mk_err_fatal("tag mismatch");
    }
  }
}

void **rukaml_string_of_char_list(void **chs) {
  uint64_t chars_n = rukaml_list_length(chs);
  uint64_t payload_words_n = (chars_n + 7) / 8;
  uint64_t *block =
      (uint64_t *)rukaml_alloc_block(payload_words_n + 1, String_tag);

  block[payload_words_n] = chars_n;
  assert(rukaml_string_len_imm((void **)block) == chars_n);

  for (size_t n = 0; n < chars_n; ++n) {
    assert(TAG(chs) == 1);                             // tag of ( :: )
    ((char *)(block))[n] = (char)((uint64_t)(chs[0])); // get head
    chs = (void **)(chs[1]);                           // get next list node
  }

  return (void **)block;
}

bool rukaml_string_equal(void **left, void **right) {
  if (left == NULL) {
    mk_err_fatal("unexpected null");
  }

  if (right == NULL) {
    mk_err_fatal("unexpected null");
  }

  if (TAG(left) != String_tag) {
    mk_err_fatal("tag mismatch");
  }

  if (TAG(right) != String_tag) {
    mk_err_fatal("tag mismatch");
  }

  if (rukaml_string_len_imm(left) != rukaml_string_len_imm(right)) {
    return false;
  }

  return memcmp(left, right, rukaml_string_len_imm(left)) == 0;
}
void *rukaml_stdin(void) { return (void *)stdin; }

void *rukaml_stderr(void) { return (void *)stderr; }

void *rukaml_stdout(void) { return (void *)stdout; }

void *rukaml_open_impl(void **path, const char *mode) {
  if (path == NULL) {
    mk_err_fatal("unexpected null ptr");
  }

  if (TAG(path) != String_tag) {
    mk_err_fatal("tag mismatch");
  }

  if (mode == NULL) {
    mk_err_fatal("unexpected null ptr");
  }

  uint64_t len = rukaml_string_len_imm(path);

  char *path_cstr = malloc(len + 1);

  if (path_cstr == NULL) {
    mk_err_fatal("memory allocation failed");
  }

  memcpy(path_cstr, (const void *)path, len);

  path_cstr[len] = '\0';

  FILE *file = fopen(path_cstr, mode);

  if (file == NULL) {
    mk_err_fatal("fopen failed");
  }

  free(path_cstr);

  return (void *)file;
}

void *rukaml_open_in(void **path) {
  return rukaml_open_impl(path, "r");
}

void *rukaml_open_out(void **path) {
  return rukaml_open_impl(path, "w");
}

void rukaml_close_channel(void *channel) {
  if (channel == NULL) {
    mk_err_warning("unexpected null");
  } else {
    fclose((FILE *)channel);
  }
}

int64_t rukaml_input_char(void *channel) {
  return fgetc((FILE *)channel);
}

int64_t rukaml_end_of_input(void *channel) {
  int ch = fgetc((FILE *)channel);

  if (ch == EOF) {
    return true;
  }

  ungetc(ch, (FILE *)channel);

  return false;
}

void rukaml_fwrite_string(FILE *dest, value str) {
  if (dest == NULL) {
    mk_err_fatal("unexpected null ptr");
  }

  if (str == NULL) {
    mk_err_fatal("unexpected null ptr");
  }

  if (TAG(str) != String_tag) {
    mk_err_fatal("tag mismatch");
  }

  uint64_t str_len = rukaml_string_len_imm(str);

  uint64_t n = fwrite((void *)(str), sizeof(char), str_len, dest);

  if (n != str_len) {
    mk_err_warning("fwrite failed");
  }
}

static size_t extra_args_start = 0; 
void rukaml_fprintf_impl(FILE *dest, value fmt, va_list args) {
  if (dest == NULL) {
    mk_err_fatal("unexpected null ptr");
  }

  if (fmt == NULL) {
    mk_err_fatal("unexpected null ptr");
  }

  if (TAG(fmt) != String_tag) {
    mk_err_fatal("tag mismatch");
  }

  uint64_t fmt_len = rukaml_string_len_imm(fmt);
  assert(extra_args_start == 1 || extra_args_start == 2); // 1 is sprintf, 2 is fprintf
  INIT_EXTRA_ARGS(extra_args_start);
  
  for (size_t pos = 0; pos < fmt_len; ++pos) {
    char ch = rukaml_string_nth_imm(fmt, pos);

    if (ch != '%') {
      fputc(ch, dest);
      continue;
    }

    pos++;

    if (pos >= fmt_len) {
      mk_err_fatal("invalid fmt");
    }

    ch = rukaml_string_nth_imm(fmt, pos);

    switch (ch) {
    case 'a': {
      VA_ARG(pp_item_closure, args, void *);
      VA_ARG(item, args, void *);
      rukaml_apply2(pp_item_closure, (value)dest, item);
      break;
    }
    case 'b': {
      VA_ARG(v, args, value);
      fprintf(dest, "%s", Int_val(v) ? "true" : "false");
      break;
    }
    case 'c': {
      VA_ARG(v, args, value);
      fprintf(dest, "%c", (char)Int_val(v));
      break;
    }
    case 'd': {
      VA_ARG(v, args, value);
      fprintf(dest, "%" PRIdVAL, Int_val(v));
      break;
    }
    case 's': {
      VA_ARG(str, args, value);
      rukaml_fwrite_string(dest, str);
      break;
    }

    case '%': {
      fputc('%', dest);
      break;
    }

    default: {
      mk_err_fatal("invalid fmt");
      break;
    }
    }
  }
}

void *rukaml_fprintf_wrap(void *out_channel, void **fmt, ...) {
  if (out_channel == NULL) {
    mk_err_fatal("unexpected null ptr");
  }

  if (fmt == NULL) {
    mk_err_fatal("unexpected null ptr");
  }

  if (TAG(fmt) != String_tag) {
    mk_err_fatal("tag mismatch");
  }

  va_list args;
  va_start(args, fmt);
  extra_args_start = 2;
  rukaml_fprintf_impl((FILE *)out_channel, fmt, args);
  va_end(args);
  return NULL;
}

// arity stands for amount of arguments which fprintf (or other format printer)
// expects after a format string for example, arity for "123" is equal to 0, for
// "%a" is equal to 2, for "%a %s" is equal to 3
uint64_t eval_fmt_arity(void **fmt) {
  if (fmt == NULL) {
    mk_err_fatal("unexpected null");
  }

  if (TAG(fmt) != String_tag) {
    mk_err_fatal("tag mismatch");
  }

  uint64_t fmt_len = rukaml_string_len_imm(fmt);

  uint64_t arity_acc = 0;

  for (size_t pos = 0; pos < fmt_len; ++pos) {
    char ch = rukaml_string_nth_imm(fmt, pos);

    if (ch != '%') {
      continue;
    }

    pos++;

    if (pos >= fmt_len) {
      mk_err_fatal("invalid fmt");
    }

    ch = rukaml_string_nth_imm(fmt, pos);

    switch (ch) {
    case 'a':
      arity_acc += 2;
      break;
    case 'b':
    case 'c':
    case 'd':
    case 's':
    case 'x':
      arity_acc++;
      break;
    case '%':
      break;

    default:
      mk_err_fatal("invalid fmt");
    }
  }

  return arity_acc;
}

void *rukaml_alloc_fprintf_closure(void *out_channel, void **fmt) {
  if (out_channel == NULL) {
    mk_err_fatal("unexpected null");
  }

  if (fmt == NULL) {
    mk_err_fatal("unexpected null");
  }

  if (TAG(fmt) != String_tag) {
    mk_err_fatal("tag mismatch");
  }

  uint64_t arity = eval_fmt_arity(fmt);

  if (arity == 0) {
    return rukaml_fprintf_wrap(out_channel, fmt);
  }

  void *closure = rukaml_alloc_closure(rukaml_fprintf_wrap, 2 + arity);

  return rukaml_apply2(closure, out_channel, (value)fmt);
}

void *rukaml_alloc_printf_closure(void **fmt) {
  return rukaml_alloc_fprintf_closure(stdout, fmt);
}

value rukaml_alloc_extra_args(uint64_t args){
  assert(0 < args && args < 65536);
  return rukaml_alloc_block(args, Extra_args_tag);
}

void *rukaml_sprintf_wrap(void **fmt, ...) {
  if (fmt == NULL) {
    mk_err_fatal("unexpected null ptr");
  }

  if (TAG(fmt) != String_tag) {
    mk_err_fatal("tag mismatch");
  }

  FILE *tmp = tmpfile();

  if (tmp == NULL) {
    mk_err_fatal("can not create temp file");
  }

  va_list args;
  va_start(args, fmt);
  extra_args_start = 1;
  rukaml_fprintf_impl(tmp, fmt, args);
  va_end(args);

  uint64_t bytes_n =
      ftell(tmp); // amount of bytes which fprintf_impl have stored to temp file
  rewind(tmp);

  uint64_t payload_words_n =
      (bytes_n + 7) / 8; // amount of (64-bits) words required to store bytes of
                         // string and pading
  void **obj = rukaml_alloc_block(
      payload_words_n + 1, String_tag); // +1 stands for additional word at the
                                        // end to store String.length
  obj[payload_words_n] = (void *)bytes_n; // stores String.length

  uint64_t n = fread((void *)obj, sizeof(char), bytes_n, tmp);

  if (n != bytes_n) {
    mk_err_fatal("fread failed");
  }

  return obj;
}

void *rukaml_alloc_sprintf_closure(void **fmt) {
  if (fmt == NULL) {
    mk_err_fatal("unexpected null");
  }

  if (TAG(fmt) != String_tag) {
    mk_err_fatal("tag mismatch");
  }

  uint64_t arity = eval_fmt_arity(fmt);

  if (arity == 0) {
    return rukaml_sprintf_wrap(fmt);
  }

  void *closure = rukaml_alloc_closure(rukaml_sprintf_wrap, 1 + arity);

  return rukaml_apply1(closure, (value)fmt);
}

uint64_t rukaml_equal_struct(void **left, void **right) {
  if (IS_IMM(left) && IS_IMM(right)) {
    return left == right;
  }

  if (IS_IMM(left) || IS_IMM(right)) {
    return false;
  }

  if ((TAG(left) != TAG(right)) || (SIZE(left) != SIZE(right))) {
    return false;
  }

  for (size_t n = 0; n < SIZE(left); n++) {
    if (!rukaml_equal_struct((void **)(left[n]), (void **)(right[n]))) {
      return false;
    }
  }

  return true;
}

uint64_t rukaml_trace_val(void *) {
  printf("%s not implemented\n", __func__);
  fflush(stdout);
}

value rukaml_substring_sysv(value _str, value _from, value _len) {
  assert(IS_BLOCK(_str));
  assert(TAG(_str) == String_tag);
  char *s = (char *)_str;
  size_t slen = strlen(s);
  assert(Int_val(_from) + Int_val(_len) <= slen);
  value _ans = rukaml_alloc_string(_len);
  memcpy((char *)_ans, s + Int_val(_from), Int_val(_len));
  return _ans;
}
