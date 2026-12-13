#!/bin/sh
set -eu
python3 vectors.py
python3 translate.py
aarch64-linux-gnu-as arm.s -o phone.o
aarch64-linux-gnu-ld -static phone.o -o cell-test
