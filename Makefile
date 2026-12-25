
##  Copyright (c) 2020-2021 Thakee Nathees
##  Distributed Under The MIT License

CC             = gcc
CFLAGS         = -fPIC
DEBUG_CFLAGS   = -D DEBUG -g3 -Og
RELEASE_CFLAGS = -g -O3
LDFLAGS        = -lm -ldl

TARGET_EXEC = pocket
TARGET_LIB = libpocketlang.a
BUILD_DIR   = ./build/

SRC_DIRS = ./cli/ ./src/core/ ./src/libs/
LIB_SRC_DIRS = ./src/core/ ./src/libs/
INC_DIRS = ./src/include/

BIN_DIR = bin/
OBJ_DIR = obj/
LIB_DIR = lib/

SRCS := $(foreach DIR,$(SRC_DIRS),$(wildcard $(DIR)*.c))
OBJS := $(SRCS:.c=.o)
DEPS := $(OBJS:.o=.d)

# Library sources exclude CLI main.c
LIB_SRCS := $(foreach DIR,$(LIB_SRC_DIRS),$(wildcard $(DIR)*.c))
LIB_SRCS += $(wildcard ./src/libs/thirdparty/cJSON/*.c)
LIB_SRCS += $(wildcard ./src/libs/thirdparty/cwalk/*.c)
LIB_OBJS := $(LIB_SRCS:.c=.o)

INC_FLAGS := $(addprefix -I,$(INC_DIRS))
DEP_FLAGS  = -MMD -MP
CC_FLAGS   = $(INC_FLAGS) $(DEP_FLAGS) $(CFLAGS)

DEBUG_DIR     = $(BUILD_DIR)Debug/
DEBUG_TARGET  = $(DEBUG_DIR)$(BIN_DIR)$(TARGET_EXEC)
DEBUG_LIB     = $(DEBUG_DIR)$(LIB_DIR)$(TARGET_LIB)
DEBUG_OBJS   := $(addprefix $(DEBUG_DIR)$(OBJ_DIR), $(OBJS))
DEBUG_LIB_OBJS := $(addprefix $(DEBUG_DIR)$(OBJ_DIR), $(LIB_OBJS))

RELEASE_DIR     = $(BUILD_DIR)Release/
RELEASE_TARGET  = $(RELEASE_DIR)$(BIN_DIR)$(TARGET_EXEC)
RELEASE_LIB     = $(RELEASE_DIR)$(LIB_DIR)$(TARGET_LIB)
RELEASE_OBJS   := $(addprefix $(RELEASE_DIR)$(OBJ_DIR), $(OBJS))
RELEASE_LIB_OBJS := $(addprefix $(RELEASE_DIR)$(OBJ_DIR), $(LIB_OBJS))

.PHONY: debug release all clean lib-debug lib-release lib test-embedding fuzz

# default; target if run as `make`
debug: $(DEBUG_TARGET) $(DEBUG_LIB)

$(DEBUG_TARGET): $(DEBUG_OBJS)
	@mkdir -p $(dir $@)
	$(CC) $^ -o $@ $(LDFLAGS)

$(DEBUG_DIR)$(OBJ_DIR)%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CC_FLAGS) $(DEBUG_CFLAGS) -c $< -o $@

release: $(RELEASE_TARGET) $(RELEASE_LIB)

$(RELEASE_TARGET): $(RELEASE_OBJS)
	@mkdir -p $(dir $@)
	$(CC) $^ -o $@ $(LDFLAGS)

$(RELEASE_DIR)$(OBJ_DIR)%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CC_FLAGS) $(RELEASE_CFLAGS) -c $< -o $@

# Static library targets
lib-debug: $(DEBUG_LIB)

$(DEBUG_LIB): $(DEBUG_LIB_OBJS)
	@mkdir -p $(dir $@)
	ar rcs $@ $^
	@mkdir -p $(DEBUG_DIR)include/
	@cp -r $(INC_DIRS)* $(DEBUG_DIR)include/

lib-release: $(RELEASE_LIB)

$(RELEASE_LIB): $(RELEASE_LIB_OBJS)
	@mkdir -p $(dir $@)
	ar rcs $@ $^
	@mkdir -p $(RELEASE_DIR)include/
	@cp -r $(INC_DIRS)* $(RELEASE_DIR)include/

lib: lib-debug lib-release

all: debug release lib

# Tests for host applications which run untrusted scripts.
EMBED_FLAGS = -g -O1 -D DEBUG -fsanitize=address,undefined $(INC_FLAGS)

test-embedding:
	@mkdir -p $(BUILD_DIR)
	$(CC) $(EMBED_FLAGS) tests/native/embedding_test.c $(wildcard src/core/*.c src/libs/*.c) -o $(BUILD_DIR)embedding_test $(LDFLAGS)
	$(BUILD_DIR)embedding_test

# Search for crashes with random scripts, ex: make fuzz FUZZ_TIME=600
FUZZ_TIME = 60

fuzz:
	@mkdir -p $(BUILD_DIR)fuzz_corpus
	clang -g -O1 -D DEBUG -D PK_NO_LIBS -D PK_NO_DL -fsanitize=fuzzer,address $(INC_FLAGS) tests/native/fuzz.c $(wildcard src/core/*.c) -o $(BUILD_DIR)fuzz -lm
	$(BUILD_DIR)fuzz $(BUILD_DIR)fuzz_corpus tests/lang -max_len=2000 -timeout=10 -max_total_time=$(FUZZ_TIME) -artifact_prefix=$(BUILD_DIR)

clean:
	rm -rf $(BUILD_DIR)

-include $(DEPS)
