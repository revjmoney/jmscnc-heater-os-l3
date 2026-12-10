//go:build windows

package main

import (
	"errors"
	"syscall"
)

func detachedAttr() *syscall.SysProcAttr { return nil }
func runTermDaemon(stateDir string) error {
	return errors.New("The web terminal runs only on the L3+ controller")
}
