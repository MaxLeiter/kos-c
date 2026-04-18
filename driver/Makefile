# driver/Makefile — kos-cc is a shell script; no compile step.
#
# `make` / `make kos-cc` are no-ops other than verifying the script is
# executable. `make install` symlinks kos-cc into $(PREFIX)/bin (default
# /usr/local/bin).

.PHONY: all kos-cc install uninstall

PREFIX ?= /usr/local
BINDIR ?= $(PREFIX)/bin
SCRIPT := $(CURDIR)/kos-cc

all: kos-cc

kos-cc:
	@test -x "$(SCRIPT)" || (echo "driver: $(SCRIPT) not executable" >&2; exit 1)
	@echo "driver: kos-cc ready at $(SCRIPT)"

install: kos-cc
	install -d "$(BINDIR)"
	ln -sf "$(SCRIPT)" "$(BINDIR)/kos-cc"
	@echo "driver: installed -> $(BINDIR)/kos-cc"

uninstall:
	rm -f "$(BINDIR)/kos-cc"
