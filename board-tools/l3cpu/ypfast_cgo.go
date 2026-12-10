//go:build cgo

package main

/*
#cgo CFLAGS: -O3 -fomit-frame-pointer
#include "ypfast.h"
#include <stdint.h>
#include <stddef.h>
struct ypo;
struct ypo *ypo_new(int N, int r);
int ypo_hash(struct ypo *c, const uint8_t *src, size_t len, uint8_t *dst);
*/
import "C"

import (
	"crypto/hmac"
	"crypto/sha256"
	"unsafe"
)

const haveFast = true

// newFastYespower: yespower 1.0 with the smix in C; the SHA-256 steps stay in Go (they are a tiny part of the time).
func newFastYespower(N, r int) func([]byte, *[32]byte) {
	c := C.ypf_new(1, C.int(N), C.int(r))
	B := C.malloc(C.size_t(128 * r))
	b := unsafe.Slice((*byte)(B), 128*r)
	return func(src []byte, out *[32]byte) {
		h := sha256.Sum256(src)
		pbkdf2once(h[:], nil, b)
		copy(h[:], b[:32])
		C.ypf_smix(c, (*C.uint8_t)(B))
		m := hmac.New(sha256.New, b[len(b)-64:])
		m.Write(h[:])
		copy(out[:], m.Sum(nil))
	}
}

// newOptYespower: the official optimized yespower 1.0 code (ypopt/), whole hash in C.
func newOptYespower(N, r int) func([]byte, *[32]byte) {
	c := C.ypo_new(C.int(N), C.int(r))
	if c == nil {
		panic("yespower: out of memory")
	}
	in := (*C.uint8_t)(C.malloc(256))
	out := (*C.uint8_t)(C.malloc(32))
	inb, outb := unsafe.Slice((*byte)(unsafe.Pointer(in)), 256), unsafe.Slice((*byte)(unsafe.Pointer(out)), 32)
	return func(src []byte, o *[32]byte) {
		n := copy(inb, src)
		if C.ypo_hash(c, in, C.size_t(n), out) != 0 {
			panic("yespower failed")
		}
		copy(o[:], outb)
	}
}
