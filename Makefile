CC      ?= cc
AR      ?= ar
CFLAGS  ?= -std=c11 -Wall -Wextra -Wpedantic -O2 -Ivm -Ibuilder
TEST_CFLAGS ?= -std=c11 -Wall -Wextra -Wpedantic -O0 -g -Ivm -Ibuilder -Itests/unity

VM_SRC  := vm/ccvm.c
VM_OBJ  := build/ccvm.o
VM_LIB  := build/libccvm.a

BLD_SRC := builder/ccvm_build.c
BLD_OBJ := build/ccvm_build.o
BLD_LIB := build/libccvm_build.a

.PHONY: all vm builder test test-c test-c3 test-cli test-hooks test-threaded test-unchecked test-asan fuzz-build fuzz-smoke bench clean

all: vm builder

vm: $(VM_LIB)
builder: $(BLD_LIB)

build:
	mkdir -p build

$(VM_OBJ): $(VM_SRC) vm/ccvm.h vm/bytecode.h | build
	$(CC) $(CFLAGS) -c $(VM_SRC) -o $(VM_OBJ)

$(VM_LIB): $(VM_OBJ)
	$(AR) rcs $(VM_LIB) $(VM_OBJ)

$(BLD_OBJ): $(BLD_SRC) builder/ccvm_build.h vm/bytecode.h | build
	$(CC) $(CFLAGS) -c $(BLD_SRC) -o $(BLD_OBJ)

$(BLD_LIB): $(BLD_OBJ)
	$(AR) rcs $(BLD_LIB) $(BLD_OBJ)

test-c: vm builder
	$(CC) $(TEST_CFLAGS) tests/test_vm.c tests/unity/unity.c $(VM_LIB) -o build/test_vm -lm
	./build/test_vm
	$(CC) $(TEST_CFLAGS) tests/test_vm_ops.c tests/unity/unity.c $(BLD_LIB) $(VM_LIB) -o build/test_vm_ops -lm
	./build/test_vm_ops
	$(CC) $(TEST_CFLAGS) tests/test_vm_state.c tests/unity/unity.c $(VM_LIB) -o build/test_vm_state -lm
	./build/test_vm_state
	$(CC) $(TEST_CFLAGS) tests/test_builder.c tests/unity/unity.c $(BLD_LIB) $(VM_LIB) -o build/test_builder -lm
	./build/test_builder

test-c3:
	cd tools && c3c test

test-cli:
	bash tests/test_cli.sh

test-hooks: | build
	$(CC) $(TEST_CFLAGS) -DCCVM_ENABLE_HOOKS -Itests/unity -Ivm -Ibuilder tests/test_vm.c tests/unity/unity.c vm/ccvm.c -o build/test_vm_hooks -lm
	./build/test_vm_hooks
	$(CC) $(TEST_CFLAGS) -DCCVM_ENABLE_HOOKS -Itests/unity -Ivm -Ibuilder tests/test_vm_ops.c tests/unity/unity.c builder/ccvm_build.c vm/ccvm.c -o build/test_vm_ops_hooks -lm
	./build/test_vm_ops_hooks
	$(CC) $(TEST_CFLAGS) -DCCVM_ENABLE_HOOKS -Itests/unity -Ivm -Ibuilder tests/test_vm_state.c tests/unity/unity.c vm/ccvm.c -o build/test_vm_state_hooks -lm
	./build/test_vm_state_hooks
	$(CC) $(TEST_CFLAGS) -DCCVM_ENABLE_HOOKS -Itests/unity -Ivm -Ibuilder tests/test_builder.c tests/unity/unity.c builder/ccvm_build.c vm/ccvm.c -o build/test_builder_hooks -lm
	./build/test_builder_hooks
	$(CC) $(TEST_CFLAGS) -DCCVM_ENABLE_HOOKS -Itests/unity -Ivm -Ibuilder tests/test_hooks.c tests/unity/unity.c vm/ccvm.c builder/ccvm_build.c -o build/test_hooks -lm
	./build/test_hooks

test-threaded: | build
	$(CC) $(TEST_CFLAGS) -DCCVM_THREADED_DISPATCH -Itests/unity -Ivm tests/test_vm.c tests/unity/unity.c vm/ccvm.c -o build/test_vm_td -lm
	./build/test_vm_td
	$(CC) $(TEST_CFLAGS) -DCCVM_THREADED_DISPATCH -Itests/unity -Ivm -Ibuilder tests/test_vm_ops.c tests/unity/unity.c builder/ccvm_build.c vm/ccvm.c -o build/test_vm_ops_td -lm
	./build/test_vm_ops_td
	$(CC) $(TEST_CFLAGS) -DCCVM_THREADED_DISPATCH -Itests/unity -Ivm tests/test_vm_state.c tests/unity/unity.c vm/ccvm.c -o build/test_vm_state_td -lm
	./build/test_vm_state_td
	$(CC) $(TEST_CFLAGS) -DCCVM_THREADED_DISPATCH -Itests/unity -Ivm -Ibuilder tests/test_builder.c tests/unity/unity.c builder/ccvm_build.c vm/ccvm.c -o build/test_builder_td -lm
	./build/test_builder_td

test-unchecked: | build
	$(CC) $(TEST_CFLAGS) -DCCVM_UNCHECKED -Itests/unity -Ivm tests/test_vm.c tests/unity/unity.c vm/ccvm.c -o build/test_vm_uc -lm
	./build/test_vm_uc
	$(CC) $(TEST_CFLAGS) -DCCVM_UNCHECKED -Itests/unity -Ivm -Ibuilder tests/test_vm_ops.c tests/unity/unity.c builder/ccvm_build.c vm/ccvm.c -o build/test_vm_ops_uc -lm
	./build/test_vm_ops_uc
	$(CC) $(TEST_CFLAGS) -DCCVM_UNCHECKED -Itests/unity -Ivm tests/test_vm_state.c tests/unity/unity.c vm/ccvm.c -o build/test_vm_state_uc -lm
	./build/test_vm_state_uc
	$(CC) $(TEST_CFLAGS) -DCCVM_UNCHECKED -Itests/unity -Ivm -Ibuilder tests/test_builder.c tests/unity/unity.c builder/ccvm_build.c vm/ccvm.c -o build/test_builder_uc -lm
	./build/test_builder_uc

test: test-c test-c3 test-cli test-hooks fuzz-smoke

ASAN_FLAGS := -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -Ivm -Ibuilder

test-asan: | build
	$(CC) $(ASAN_FLAGS) -Itests/unity -Ivm -Ibuilder tests/test_vm.c tests/unity/unity.c vm/ccvm.c -o build/test_vm_asan -lm
	./build/test_vm_asan
	$(CC) $(ASAN_FLAGS) -Itests/unity -Ivm -Ibuilder tests/test_vm_ops.c tests/unity/unity.c builder/ccvm_build.c vm/ccvm.c -o build/test_vm_ops_asan -lm
	./build/test_vm_ops_asan
	$(CC) $(ASAN_FLAGS) -Itests/unity -Ivm -Ibuilder tests/test_vm_state.c tests/unity/unity.c vm/ccvm.c -o build/test_vm_state_asan -lm
	./build/test_vm_state_asan
	$(CC) $(ASAN_FLAGS) -Itests/unity -Ivm -Ibuilder tests/test_builder.c tests/unity/unity.c builder/ccvm_build.c vm/ccvm.c -o build/test_builder_asan -lm
	./build/test_builder_asan

fuzz-build: | build
	clang -O1 -g -fsanitize=fuzzer,address,undefined -Ivm fuzz/fuzz_load.c vm/ccvm.c -o build/fuzz_load
	clang -O1 -g -fsanitize=fuzzer,address,undefined -Ivm -Ibuilder fuzz/fuzz_builder.c builder/ccvm_build.c vm/ccvm.c -o build/fuzz_builder -lm

fuzz-smoke: fuzz-build
	mkdir -p build/corpus_load build/corpus_builder
	cd build && ./fuzz_load corpus_load -max_total_time=3 -max_len=4096 >/dev/null
	cd build && ./fuzz_builder corpus_builder -max_total_time=3 -max_len=512 >/dev/null
	@echo "fuzz-smoke OK"

bench: vm builder
	$(CC) -O2 -Ivm -Ibuilder tests/bench_vm.c $(BLD_LIB) $(VM_LIB) -lm -o build/bench_vm
	./build/bench_vm

clean:
	rm -rf build
