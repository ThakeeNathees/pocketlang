/*
 *  Copyright (c) 2020-2022 Thakee Nathees
 *  Copyright (c) 2021-2022 Pocketlang Contributors
 *  Distributed Under The MIT License
 */

// Runs random scripts to find crashes, needs clang. See `make fuzz`.

#include <pocketlang.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static void ignore(PKVM* vm, const char* text) { }

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  PkConfiguration config = pkNewConfiguration();
  config.stdout_write = ignore;
  config.stderr_write = ignore;
  config.stdin_read = NULL;
  config.exit_fn = NULL;
  config.resolve_path_fn = NULL;
  config.load_script_fn = NULL;
  config.max_memory = 4 * 1024 * 1024;
  PKVM* vm = pkNewVM(&config);

  char* source = (char*)malloc(size + 1);
  memcpy(source, data, size);
  source[size] = '\0';

  // Small steps, so that it's paused at many different places.
  int64_t step = size % 50 + 1;
  pkSetInstructionBudget(vm, step);
  PkResult result = pkRunString(vm, source);
  for (int i = 0; i < 500 && result == PK_RESULT_PAUSED; i++) {
    pkSetInstructionBudget(vm, step);
    result = pkResume(vm);
  }

  free(source);
  pkFreeVM(vm);
  return 0;
}
