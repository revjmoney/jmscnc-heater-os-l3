//go:build !linux

package main

// The player needs Linux (/dev/mem, SCHED_FIFO); elsewhere only the parser and its tests build.
func main() {}
