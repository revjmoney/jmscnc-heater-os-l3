//go:build !cgo

package main

const haveFast = false

func newFastYespower(N, r int) func([]byte, *[32]byte) { return nil }

func newOptYespower(N, r int) func([]byte, *[32]byte) { return nil }
