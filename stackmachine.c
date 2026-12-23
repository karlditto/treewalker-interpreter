#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define STACK_SIZE 64

typedef enum {
  WORD_TYPE_NIL,
  WORD_TYPE_U64,
  WORD_TYPE_I64,
  WORD_TYPE_F64,
  WORD_TYPE_CSTR,
  WORD_TYPE_PTR,
} Word_Type;

typedef struct {
  Word_Type wrdtyp;
  union {
    uint64_t u64;
    int64_t i64;
    double f64;
    char *str;
    void *ptr;
  } val;
} Word;

#define U64_VAL(x)                                                             \
  (Word) { .wrdtyp = WORD_TYPE_U64, .val.u64 = (uint64_t)x }
#define I64_VAL(x)                                                             \
  (Word) { .wrdtyp = WORD_TYPE_I64, .val.i64 = (int64_t)x }
#define F64_VAL(x)                                                             \
  (Word) { .wrdtyp = WORD_TYPE_F64, .val.f64 = (double)x }
#define STR_VAL(x)                                                             \
  (Word) { .wrdtyp = WORD_TYPE_STR, .val.str = (char *)x }
#define PTR_VAL(x)                                                             \
  (Word) { .wrdtyp = WORD_TYPE_PTR, .val.ptr = (void *)x }

typedef struct {
  Word stack[STACK_SIZE];
  size_t used;
  int64_t pinst;
  int halt;
} VM;
