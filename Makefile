obj-m := uhwmon.o
KDIR ?= /lib/modules/$(shell uname -r)/build
.PHONY: all clean
all:
	$(MAKE) -C $(KDIR) M=$(CURDIR) modules
clean:
	@set -eu; backup=$$(mktemp); \
	cp go.mod "$$backup"; \
	trap 'cp "$$backup" go.mod; rm -f "$$backup"' EXIT; \
	$(MAKE) -C $(KDIR) M=$(CURDIR) clean

SPARSE ?= sparse
CHECKPATCH ?= $(KDIR)/scripts/checkpatch.pl
.PHONY: checkstyle sparse
checkstyle:
	@test -f "$(CHECKPATCH)" || { echo "Set CHECKPATCH to Linux scripts/checkpatch.pl"; exit 1; }
	perl "$(CHECKPATCH)" --no-tree --strict --max-line-length=80 --file uhwmon.c
	perl "$(CHECKPATCH)" --no-tree --strict --max-line-length=80 --file include/uhwmon.h

sparse:
	$(MAKE) -C $(KDIR) M=$(CURDIR) C=2 CHECK="$(SPARSE)" W=1 modules
