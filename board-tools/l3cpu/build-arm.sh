#!/bin/sh
# Build l3cpu on a Linux build box over SSH (arm-linux-gnueabihf-gcc 13, Go 1.27.4 in ~/sdk/go1.27.4). Run from this folder:
#   BUILD_HOST=me@buildbox sh build-arm.sh                                ->  l3cpu-arm-c
#   XCF="-DNO_ARM_PREFETCH" OUT=x sh build-arm.sh    (extra C flags, other output name)
# Flags: benchmarked on the AM335x 2026-12-09. -marm plus no auto-vectorize is the big win (1.79 -> 2.97 H/s).
set -e
HOST=${BUILD_HOST:?set BUILD_HOST=user@host, a Linux box with arm-linux-gnueabihf-gcc and Go}
OUT=${OUT:-l3cpu-arm-c}
CF="-mcpu=cortex-a8 -mtune=cortex-a8 -mfpu=neon -mfloat-abi=hard -fomit-frame-pointer -marm -O3 -funroll-loops -fno-tree-vectorize -fprefetch-loop-arrays $XCF"
tar cf - go.mod *.go ypfast.c ypfast.h ypopt_wrap.c ypopt | ssh -o BatchMode=yes $HOST "rm -rf ~/l3cpu-build && mkdir -p ~/l3cpu-build && cd ~/l3cpu-build && tar xf - &&
 export PATH=\$HOME/sdk/go1.27.4/bin:\$PATH GOTOOLCHAIN=local GOPROXY=off GOFLAGS=-mod=mod CGO_ENABLED=1 GOOS=linux GOARCH=arm GOARM=7 CC=arm-linux-gnueabihf-gcc &&
 CGO_CFLAGS='$CF' nice go build -tags netgo,osusergo -trimpath -ldflags='-s -w -linkmode external -extldflags -static' -o l3cpu-arm-c . > build.log 2>&1 || { cat build.log; exit 1; }"
ssh -o BatchMode=yes $HOST 'cat ~/l3cpu-build/l3cpu-arm-c' > "$OUT"
ls -l "$OUT"
