#!/bin/bash
test -t 1 || ninja_opts="--quiet"

target="$1"
test -z "$target" && target=test

set -e

rm -f build/images/*
for i in h3 ; do
	BOARD=$i PLATFORM=h3 ./configure.sh
	ninja $ninja_opts
	ninja $ninja_opts examples/"$target"/"$target"
	cp -p build/"$target".sdimg build/images/"$target"-h3-${i}.sdimg
done
for i in opiz2 opiz2w opiz3 x96q ; do
	BOARD=$i PLATFORM=h616 ./configure.sh
	ninja $ninja_opts
	ninja $ninja_opts examples/"$target"/"$target"
	cp -p build/"$target".sdimg build/images/"$target"-h616-${i}.sdimg
done
