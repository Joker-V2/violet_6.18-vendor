# SPDX-License-Identifier: GPL-2.0-only
# Build the vendor modules against a configured and built 6.18 kernel:
#   make KERNEL_SRC=<kernel> KERNEL_OUT=<kernel O=> [VENDOR_OUT=<dir>] \
#        ARCH=arm64 LLVM=1 [modules|modules_install|clean]
# A ROM build runs it from kernel.mk (TARGET_KERNEL_EXT_MODULES), which
# passes KERNEL_SRC and O.
#
# The kernel .config sets no vendor option, configs/violet.config does:
# Kbuild gets those options as make variables, the C code as a generated
# autoconf header.

VENDOR_SRC := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
KERNEL_SRC ?= $(VENDOR_SRC)/../msm_6.18
KERNEL_OUT ?= $(or $(O),$(KERNEL_SRC))
VENDOR_OUT ?= $(abspath $(KERNEL_OUT)/..)/vendor-modules
VENDOR_CONFIG ?= $(VENDOR_SRC)/configs/violet.config

autoconf := $(VENDOR_OUT)/include/generated/vendor_autoconf.h
config_vars := $(shell sed -n 's/^\(CONFIG_[A-Za-z0-9_]*=.*\)$$/\1/p' $(VENDOR_CONFIG))

vendor_flags := -I$(VENDOR_SRC)/include -I$(VENDOR_SRC)/include/uapi \
	-include $(autoconf)

kbuild := $(MAKE) -C $(KERNEL_SRC) O=$(KERNEL_OUT) M=$(VENDOR_SRC) \
	MO=$(VENDOR_OUT) NOSTDINC_FLAGS="$(vendor_flags)" $(config_vars)

modules: $(autoconf)
	+$(kbuild) modules

modules_install: $(autoconf)
	+$(kbuild) modules_install

clean:
	+$(kbuild) clean
	rm -f $(autoconf)

$(autoconf): $(VENDOR_CONFIG) $(VENDOR_SRC)/scripts/gen-autoconf.sh $(KERNEL_OUT)/.config
	mkdir -p $(dir $@)
	sh $(VENDOR_SRC)/scripts/gen-autoconf.sh $(VENDOR_CONFIG) \
		$(KERNEL_OUT)/.config > $@.tmp
	@if cmp -s $@.tmp $@; then rm -f $@.tmp; else mv $@.tmp $@; fi

.PHONY: modules modules_install clean
