/*
 *  Copyright (c) 2020-2022 Thakee Nathees
 *  Copyright (c) 2021-2022 Pocketlang Contributors
 *  Distributed Under The MIT License
 */

// Tests what a host application needs to run scripts that it doesn't trust.
// Run it with `make test-embedding`.

#include <pocketlang.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char out[1 << 16], err[1 << 16];
static int failed = 0;

#define CHECK(cond)                                                    \
  do {                                                                 \
    if (!(cond)) {                                                     \
      failed++;                                                        \
      printf("%s:%d: %s\n  out: %.300s\n  err: %.300s\n", __FILE__,    \
             __LINE__, #cond, out, err);                               \
    }                                                                  \
  } while (0)

static void append(char* buff, const char* text) {
  size_t count = strlen(buff), length = strlen(text);
  if (count + length < sizeof(out)) memcpy(buff + count, text, length + 1);
}
static void writeOut(PKVM* vm, const char* text) { append(out, text); }
static void writeErr(PKVM* vm, const char* text) { append(err, text); }

static PKVM* newVM(size_t max_memory) {
  PkConfiguration config = pkNewConfiguration();
  config.stdout_write = writeOut;
  config.stderr_write = writeErr;
  config.max_memory = max_memory;
  config.exit_fn = NULL;
  out[0] = err[0] = '\0';
  return pkNewVM(&config);
}

static PkResult run(PKVM* vm, const char* source) {
  // An exact size heap copy, so that a sanitizer can see reads past the end.
  size_t size = strlen(source) + 1;
  char* copy = (char*)malloc(size);
  memcpy(copy, source, size);
  PkResult result = pkRunString(vm, copy);
  free(copy);
  return result;
}

static void sleepNative(PKVM* vm) {
  pkSetInstructionBudget(vm, 0);
}

static void testCompileErrors() {
  const char* sources[] = {
    "f!", "x = 1 not", "\"\n", "\"", "'\n\n\n", "if u\"", "x = \"a${", "\"$",
    "def f(", "x = (1 +", "\"\\x", "\"\\", "0x", "0b", "1e", "x = )", "$", "f += 1",
    "dir &= 5", "def f() b = 1; b += e = 2 end", "",
  };
  PKVM* vm = newVM(0);
  for (int i = 0; i < (int)(sizeof(sources) / sizeof(*sources)); i++) {
    PkResult result = run(vm, sources[i]);
    CHECK(result == PK_RESULT_COMPILE_ERROR || sources[i][0] == '\0');
  }

  // Errors shouldn't leave anything behind in the VM.
  for (int i = 0; i < 1000; i++) run(vm, "x = )");
  CHECK(run(vm, "print('fine')") == PK_RESULT_SUCCESS);
  CHECK(strcmp(out, "fine\n") == 0);

  // The error should point to the line where the token starts.
  err[0] = '\0';
  run(vm, "a = 1\nb = 2\nc = )\nd = 4\n");
  CHECK(strstr(err, ":3 error") && strstr(err, "    3 | c = )"));
  CHECK(strstr(err, "    1 | a = 1") && strstr(err, "    4 | d = 4"));
  pkFreeVM(vm);
}

static void testStrings() {
  PKVM* vm = newVM(0);
  CHECK(run(vm, "print('abc' * 3, 'abc'.replace('b', 'zz'), 'aXa' * 0)\n"
                "print('aaa'.replace('a', ''), 'abc'.replace('abc', 'x'))")
        == PK_RESULT_SUCCESS);
  CHECK(strcmp(out, "abcabcabc azzc \n x\n") == 0);
  CHECK(run(vm, "'abcd' * 1073741825") == PK_RESULT_RUNTIME_ERROR);
  CHECK(run(vm, "'abcd' * 1e15") == PK_RESULT_RUNTIME_ERROR);
  CHECK(run(vm, "x = 'a' * 100000\nx.replace('a', x)")
        == PK_RESULT_RUNTIME_ERROR);
  pkFreeVM(vm);
}

static void testTypeErrors() {
  // All of these used to read memory from an invalid address.
  const char* sources[] = { "8 in 2", "[][-true]", "x = -true", "x = -false",
    "'' % 5", "0 << 1e111", "bin(1e30)", "for i in print do end", "exit()",
    "class A\nend\nA(1)", "class A\nend\nclass B is A\nend\nB(1, 2)",
  };
  PKVM* vm = newVM(0);
  for (int i = 0; i < (int)(sizeof(sources) / sizeof(*sources)); i++) {
    PkResult result = run(vm, sources[i]);
    CHECK(result == PK_RESULT_RUNTIME_ERROR || strstr(out, "-1"));
    run(vm, "print(-true)");
  }
  CHECK(run(vm, "import math\nx = 0/1\nprint(-(-3), 2 in [1, 2])")
        == PK_RESULT_SUCCESS);
  pkFreeVM(vm);
}

static void testImportWithoutCallbacks() {
  PkConfiguration config = pkNewConfiguration();
  config.stderr_write = writeErr;
  config.resolve_path_fn = NULL;
  config.load_script_fn = NULL;
  PKVM* vm = pkNewVM(&config);
  CHECK(run(vm, "import nothing") == PK_RESULT_RUNTIME_ERROR);
  pkFreeVM(vm);
}

static void testBudget() {
  PKVM* vm = newVM(0);
  CHECK(!pkIsPaused(vm) && pkGetInstructionBudget(vm) < 0);

  // Never ends, but never blocks the host.
  pkSetInstructionBudget(vm, 1000);
  CHECK(run(vm, "while true do end") == PK_RESULT_PAUSED);
  for (int i = 0; i < 100; i++) {
    CHECK(pkIsPaused(vm));
    pkSetInstructionBudget(vm, 1000);
    CHECK(pkResume(vm) == PK_RESULT_PAUSED);
  }

  // Another script could be started while one is paused.
  pkSetInstructionBudget(vm, -1);
  CHECK(run(vm, "print('next')") == PK_RESULT_SUCCESS);
  CHECK(!pkIsPaused(vm) && strcmp(out, "next\n") == 0);

  // Pausing at every single instruction shouldn't change the result.
  const char* source =
    "import lang\n"
    "class A\n"
    "  def _init(x) self.x = x end\n"
    "  def +(o) return A(self.x + o.x) end\n"
    "  def _str() return 'A${self.x}' end\n"
    "end\n"
    "def gen(n) for i in 0..n do yield(i) end\n return -1 end\n"
    "l = []; f = Fiber(gen); l.append(f.run(3))\n"
    "while not f.is_done do l.append(f.resume()) end\n"
    "def outer(a) return fn (b) a += b; return a end end\n"
    "add = outer(1); add(2)\n"
    "def fac(n, acc) if n < 2 then return acc end\n return fac(n-1, acc*n) end\n"
    "lang.gc()\n"
    "print(l, A(1) + A(2), add(3), fac(10, 1), {'a':[1, 2]}['a'][1])\n";
  out[0] = '\0';
  CHECK(run(vm, source) == PK_RESULT_SUCCESS);
  char* expected = strdup(out);
  out[0] = '\0';
  pkSetInstructionBudget(vm, 1);
  PkResult result = run(vm, source);
  int pauses = 0;
  while (result == PK_RESULT_PAUSED && pauses++ < 100000) {
    pkSetInstructionBudget(vm, 1);
    result = pkResume(vm);
  }
  CHECK(result == PK_RESULT_SUCCESS && pauses > 100);
  CHECK(strcmp(out, expected) == 0);
  free(expected);

  // A native function can pause the script.
  pkRegisterBuiltinFn(vm, "sleep", sleepNative, 0, NULL);
  out[0] = '\0';
  pkSetInstructionBudget(vm, 1000);
  CHECK(run(vm, "print('a'); sleep(); print('b')") == PK_RESULT_PAUSED);
  CHECK(strcmp(out, "a\n") == 0);
  pkSetInstructionBudget(vm, 1000);
  CHECK(pkResume(vm) == PK_RESULT_SUCCESS && strcmp(out, "a\nb\n") == 0);

  // Freeing the VM with a paused script.
  pkSetInstructionBudget(vm, 10);
  CHECK(run(vm, "while true do end") == PK_RESULT_PAUSED);
  pkFreeVM(vm);
}

static void testNestedCalls() {
  PKVM* vm = newVM(0);
  pkSetInstructionBudget(vm, 1000);
  CHECK(run(vm, "class A def _str() while true do end end end\nstr(A())")
        == PK_RESULT_RUNTIME_ERROR);
  pkSetInstructionBudget(vm, -1);
  CHECK(run(vm, "class A def _str() return str(self) end end\nstr(A())")
        == PK_RESULT_RUNTIME_ERROR);
  CHECK(run(vm, "class A def +(o) return self + o end end\nA() + A()")
        == PK_RESULT_RUNTIME_ERROR);
  CHECK(run(vm, "print('alive')") == PK_RESULT_SUCCESS);
  pkFreeVM(vm);
}

static void testMemory() {
  const size_t limit = 4 * 1024 * 1024;
  const char* sources[] = {
    "s = 'x'; while true do s = s + s end",
    "s = 'x'; while true do s += 'some more text' * 1000 end",
    "s = 'x' * 1000000000",
    "l = []; while true do l.append([]) end",
    "l = []; while true do l.append(1) end",
    "m = {}; i = 0; while true do m[i] = i; i += 1 end",
    "m = {}; for i in 0..999 do m[i] = [i] end\n l = []; while true do l.append(m.keys()); l.append(m.values()) end",
    "def f(n) return 1 + f(n + 1) end\n f(0)",
  };
  PKVM* vm = newVM(limit);
  for (int i = 0; i < (int)(sizeof(sources) / sizeof(*sources)); i++) {
    err[0] = '\0';
    // The budget is only here to end the test if the limit doesn't work.
    pkSetInstructionBudget(vm, 50 * 1000 * 1000);
    CHECK(run(vm, sources[i]) == PK_RESULT_RUNTIME_ERROR);
    CHECK(strstr(err, "Not enough memory") || strstr(err, "stack limit"));
  }

  // Slow because of the copies and not because of the instruction count.
  pkSetInstructionBudget(vm, 1000 * 1000);
  CHECK(run(vm, "s = 'x' * 1000000; while true do t = s + 'y' end")
        == PK_RESULT_PAUSED);

  // A lot of garbage is fine, and the VM is still usable.
  err[0] = '\0';
  out[0] = '\0';
  pkSetInstructionBudget(vm, -1);
  CHECK(run(vm, "x = ''; for i in 0..200000 do x = 'garbage ' + str(i) end\n print(x)")
        == PK_RESULT_SUCCESS);
  CHECK(strcmp(out, "garbage 199999\n") == 0);
  pkFreeVM(vm);
}

// Growing the stack moves it, while the calling script is still using it.
static void reserveMany(PKVM* vm) {
  pkReserveSlots(vm, 500);
  pkNewList(vm, 0);
  for (int i = 0; i < 100; i++) {
    pkSetSlotString(vm, 400, "item");
    pkListInsert(vm, 0, -1, 400);
  }
}

static void testReserveSlots() {
  PKVM* vm = newVM(0);
  pkRegisterBuiltinFn(vm, "reserveMany", reserveMany, 0, NULL);
  out[0] = '\0';
  CHECK(run(vm, "def f(a)\n b = 2\n l = reserveMany()\n b += a\n"
                " return [a, b, l.length, l[99]]\nend\nprint(f(1))")
        == PK_RESULT_SUCCESS);
  CHECK(strcmp(out, "[1, 3, 100, \"item\"]\n") == 0);
  pkFreeVM(vm);
}

int main() {
  setvbuf(stdout, NULL, _IONBF, 0); // To see the failures before a crash.
  testCompileErrors();
  testStrings();
  testTypeErrors();
  testImportWithoutCallbacks();
  testBudget();
  testNestedCalls();
  testMemory();
  testReserveSlots();
  if (failed == 0) printf("Embedding tests passed\n");
  return failed != 0;
}
