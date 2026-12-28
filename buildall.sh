#!/bin/bash
test -t 1 || ninja_opts="--quiet"

mkdir -p build/images

target="$1"
test -z "$target" && target=test

set -e

rm -f build/images/*
for i in h3 bananapi_m2_zero ; do
	BOARD=$i PLATFORM=h3 ./configure.sh
	ninja $ninja_opts
	ninja $ninja_opts examples/"$target"/"$target"
	arm-linux-gnueabi-objdump -marmv7 -d build/"$target".elf >build/"$target"-h3-${i}.disas
	cp -p build/"$target".sdimg build/images/"$target"-h3-${i}.sdimg
done
for i in opiz2 opiz2w opiz3 x96q x96q_lpddr3 x96-mate h96 ; do
	BOARD=$i PLATFORM=h616 ./configure.sh
	ninja $ninja_opts
	ninja $ninja_opts examples/"$target"/"$target"
	arm-linux-gnueabi-objdump -marmv7 -d build/"$target".elf >build/"$target"-h616-${i}.disas
	arm-linux-gnueabi-objdump -marmv7 -d build/h616_spl.elf >build/h616_spl-${i}.disas
	cp -p build/"$target".sdimg build/images/"$target"-h616-${i}.sdimg
done
