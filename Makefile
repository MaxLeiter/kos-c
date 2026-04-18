# kos-c top-level Makefile. Thin wrapper over per-component CMake builds.
# Real build logic lives in each subdirectory.

.PHONY: all llvm-z80 kos-peep driver stdlib tests clean help bootstrap

BUILD_DIR ?= $(CURDIR)/build
JOBS ?= $(shell sysctl -n hw.ncpu 2>/dev/null || nproc)

help:
	@echo "kos-c build targets:"
	@echo "  bootstrap   - fetch submodules, verify prerequisites"
	@echo "  llvm-z80    - build our out-of-tree LLVM z80 backend"
	@echo "  kos-peep    - build the extracted KCC peephole optimizer"
	@echo "  driver      - build the kos-cc driver"
	@echo "  stdlib      - stage KOS stdlib headers for clang"
	@echo "  tests       - run the differential test harness vs KCC"
	@echo "  all         - build everything in dependency order"
	@echo "  clean       - remove $(BUILD_DIR)"

bootstrap:
	@scripts/bootstrap.sh

all: llvm-z80 kos-peep stdlib driver

llvm-z80:
	@$(MAKE) -C llvm-z80 BUILD_DIR=$(BUILD_DIR)/llvm-z80 JOBS=$(JOBS)

kos-peep:
	@$(MAKE) -C kos-peep BUILD_DIR=$(BUILD_DIR)/kos-peep JOBS=$(JOBS)

driver: kos-peep llvm-z80
	@$(MAKE) -C driver BUILD_DIR=$(BUILD_DIR)/driver JOBS=$(JOBS)

stdlib:
	@$(MAKE) -C stdlib

tests: all
	@scripts/run-diff-tests.sh

clean:
	rm -rf $(BUILD_DIR)
