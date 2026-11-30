#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# gen-autoconf.sh <vendor config> <kernel .config>
#
# Print the vendor options as an autoconf.h for the C code. The kernel
# .config must not set any of them: the vendor modules never override
# the kernel's own configuration.
set -eu

config=$1
kconfig=$2

echo "/* Generated from $(basename "$config") by gen-autoconf.sh */"
echo "#ifndef __VENDOR_AUTOCONF_H"
echo "#define __VENDOR_AUTOCONF_H"
sed -n 's/^\(CONFIG_[A-Za-z0-9_]*\)=\(.*\)$/\1 \2/p' "$config" |
while read -r sym val; do
	if grep -q "^$sym=" "$kconfig"; then
		echo "gen-autoconf.sh: $sym is set by the kernel .config too" >&2
		exit 1
	fi
	case $val in
	y) echo "#define $sym 1" ;;
	m) echo "#define ${sym}_MODULE 1" ;;
	n) ;;
	*) echo "#define $sym $val" ;;
	esac
done
echo "#endif"
