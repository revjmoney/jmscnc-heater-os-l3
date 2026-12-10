package main

import (
	"crypto/hmac"
	"crypto/sha256"
	"encoding/binary"
	"math/bits"
)

// Scrypt with N=1024, r=1, p=1 and a 32-byte result: Litecoin's proof of work.
// scratch is reused between calls (128 KiB).

type scratch struct {
	v [1024 * 32]uint32
	x [32]uint32
	b [128]byte
}

func pbkdf2once(pass, salt []byte, out []byte) {
	// PBKDF2-HMAC-SHA256 with one iteration: block i = HMAC(pass, salt || BE32(i)).
	var ctr [4]byte
	for i := 0; i*32 < len(out); i++ {
		m := hmac.New(sha256.New, pass)
		m.Write(salt)
		binary.BigEndian.PutUint32(ctr[:], uint32(i+1))
		m.Write(ctr[:])
		copy(out[i*32:], m.Sum(nil))
	}
}

func salsa8(b *[16]uint32) {
	x0, x1, x2, x3, x4, x5, x6, x7 := b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7]
	x8, x9, x10, x11, x12, x13, x14, x15 := b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]
	for i := 0; i < 8; i += 2 {
		x4 ^= bits.RotateLeft32(x0+x12, 7)
		x8 ^= bits.RotateLeft32(x4+x0, 9)
		x12 ^= bits.RotateLeft32(x8+x4, 13)
		x0 ^= bits.RotateLeft32(x12+x8, 18)
		x9 ^= bits.RotateLeft32(x5+x1, 7)
		x13 ^= bits.RotateLeft32(x9+x5, 9)
		x1 ^= bits.RotateLeft32(x13+x9, 13)
		x5 ^= bits.RotateLeft32(x1+x13, 18)
		x14 ^= bits.RotateLeft32(x10+x6, 7)
		x2 ^= bits.RotateLeft32(x14+x10, 9)
		x6 ^= bits.RotateLeft32(x2+x14, 13)
		x10 ^= bits.RotateLeft32(x6+x2, 18)
		x3 ^= bits.RotateLeft32(x15+x11, 7)
		x7 ^= bits.RotateLeft32(x3+x15, 9)
		x11 ^= bits.RotateLeft32(x7+x3, 13)
		x15 ^= bits.RotateLeft32(x11+x7, 18)
		x1 ^= bits.RotateLeft32(x0+x3, 7)
		x2 ^= bits.RotateLeft32(x1+x0, 9)
		x3 ^= bits.RotateLeft32(x2+x1, 13)
		x0 ^= bits.RotateLeft32(x3+x2, 18)
		x6 ^= bits.RotateLeft32(x5+x4, 7)
		x7 ^= bits.RotateLeft32(x6+x5, 9)
		x4 ^= bits.RotateLeft32(x7+x6, 13)
		x5 ^= bits.RotateLeft32(x4+x7, 18)
		x11 ^= bits.RotateLeft32(x10+x9, 7)
		x8 ^= bits.RotateLeft32(x11+x10, 9)
		x9 ^= bits.RotateLeft32(x8+x11, 13)
		x10 ^= bits.RotateLeft32(x9+x8, 18)
		x12 ^= bits.RotateLeft32(x15+x14, 7)
		x13 ^= bits.RotateLeft32(x12+x15, 9)
		x14 ^= bits.RotateLeft32(x13+x12, 13)
		x15 ^= bits.RotateLeft32(x14+x13, 18)
	}
	b[0] += x0
	b[1] += x1
	b[2] += x2
	b[3] += x3
	b[4] += x4
	b[5] += x5
	b[6] += x6
	b[7] += x7
	b[8] += x8
	b[9] += x9
	b[10] += x10
	b[11] += x11
	b[12] += x12
	b[13] += x13
	b[14] += x14
	b[15] += x15
}

// blockMix for r=1: Y0 = salsa(B0 ^ B1), Y1 = salsa(Y0 ^ B1).
func blockMix(x *[32]uint32) {
	var a, c [16]uint32
	for i := 0; i < 16; i++ {
		a[i] = x[i] ^ x[16+i]
	}
	salsa8(&a)
	for i := 0; i < 16; i++ {
		c[i] = a[i] ^ x[16+i]
	}
	salsa8(&c)
	copy(x[:16], a[:])
	copy(x[16:], c[:])
}

func smix(s *scratch, n int) {
	x := &s.x
	for i := 0; i < n; i++ {
		copy(s.v[i*32:i*32+32], x[:])
		blockMix(x)
	}
	for i := 0; i < n; i++ {
		j := int(x[16]) & (n - 1)
		v := s.v[j*32 : j*32+32]
		for k := 0; k < 32; k++ {
			x[k] ^= v[k]
		}
		blockMix(x)
	}
}

// scryptN computes scrypt(pass, salt, N=n, r=1, p=1, dkLen=len(out)). n must be a power of two <= 1024.
func scryptN(s *scratch, pass, salt []byte, n int, out []byte) {
	pbkdf2once(pass, salt, s.b[:])
	for i := 0; i < 32; i++ {
		s.x[i] = binary.LittleEndian.Uint32(s.b[i*4:])
	}
	smix(s, n)
	for i := 0; i < 32; i++ {
		binary.LittleEndian.PutUint32(s.b[i*4:], s.x[i])
	}
	pbkdf2once(pass, s.b[:], out)
}

// powHash is Litecoin's scrypt(header, header, 1024, 1, 1, 32).
func powHash(s *scratch, header []byte, out *[32]byte) {
	scryptN(s, header, header, 1024, out[:])
}
