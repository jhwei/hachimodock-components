#!/bin/sh
set -e
cd "$(dirname "$0")"
cc -O1 -Wall -Wno-unused-function -o /tmp/morse_test test_morse.c
/tmp/morse_test
