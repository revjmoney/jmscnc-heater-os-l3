package main

// yespower 0.5 and 1.0, written from the reference implementation's algorithm (yespower-ref.c layout:
// SIMD-shuffled words, pwxform S-boxes). Used for yespowerR16 (Yenten): version 1.0, N=4096, r=16, no pers.

import (
	"crypto/hmac"
	"crypto/sha256"
	"encoding/binary"
	"math/bits"
)

const (
	ypV05 = 5
	ypV10 = 10
)

type ypCtx struct {
	version        int
	N, r           int
	pers           []byte
	salsaRounds    int
	pwxRounds      int
	swidth         uint
	smask          uint32
	S              []uint32
	s0, s1, s2     int // word offsets of the three S-boxes in S
	w              int
	V, X, blk, pwx []uint32
	B              []byte
}

func newYespower(version, N, r int, pers []byte) *ypCtx {
	c := &ypCtx{version: version, N: N, r: r, pers: pers}
	if version == ypV05 {
		c.salsaRounds, c.pwxRounds, c.swidth = 8, 6, 8
	} else {
		c.salsaRounds, c.pwxRounds, c.swidth = 2, 3, 11
	}
	c.smask = uint32(((1 << c.swidth) - 1) * 2 * 8)
	nbox := 3
	if version == ypV05 {
		nbox = 2
	}
	c.S = make([]uint32, nbox*(1<<c.swidth)*2*2)
	c.V = make([]uint32, 32*r*N)
	c.X = make([]uint32, 32*r)
	c.blk = make([]uint32, 16)
	c.pwx = make([]uint32, 16)
	c.B = make([]byte, 128*r)
	return c
}

func ypSalsa(b []uint32, rounds int) {
	var x [16]uint32
	for i := 0; i < 16; i++ {
		x[i*5%16] = b[i]
	}
	for i := 0; i < rounds; i += 2 {
		x[4] ^= bits.RotateLeft32(x[0]+x[12], 7)
		x[8] ^= bits.RotateLeft32(x[4]+x[0], 9)
		x[12] ^= bits.RotateLeft32(x[8]+x[4], 13)
		x[0] ^= bits.RotateLeft32(x[12]+x[8], 18)
		x[9] ^= bits.RotateLeft32(x[5]+x[1], 7)
		x[13] ^= bits.RotateLeft32(x[9]+x[5], 9)
		x[1] ^= bits.RotateLeft32(x[13]+x[9], 13)
		x[5] ^= bits.RotateLeft32(x[1]+x[13], 18)
		x[14] ^= bits.RotateLeft32(x[10]+x[6], 7)
		x[2] ^= bits.RotateLeft32(x[14]+x[10], 9)
		x[6] ^= bits.RotateLeft32(x[2]+x[14], 13)
		x[10] ^= bits.RotateLeft32(x[6]+x[2], 18)
		x[3] ^= bits.RotateLeft32(x[15]+x[11], 7)
		x[7] ^= bits.RotateLeft32(x[3]+x[15], 9)
		x[11] ^= bits.RotateLeft32(x[7]+x[3], 13)
		x[15] ^= bits.RotateLeft32(x[11]+x[7], 18)
		x[1] ^= bits.RotateLeft32(x[0]+x[3], 7)
		x[2] ^= bits.RotateLeft32(x[1]+x[0], 9)
		x[3] ^= bits.RotateLeft32(x[2]+x[1], 13)
		x[0] ^= bits.RotateLeft32(x[3]+x[2], 18)
		x[6] ^= bits.RotateLeft32(x[5]+x[4], 7)
		x[7] ^= bits.RotateLeft32(x[6]+x[5], 9)
		x[4] ^= bits.RotateLeft32(x[7]+x[6], 13)
		x[5] ^= bits.RotateLeft32(x[4]+x[7], 18)
		x[11] ^= bits.RotateLeft32(x[10]+x[9], 7)
		x[8] ^= bits.RotateLeft32(x[11]+x[10], 9)
		x[9] ^= bits.RotateLeft32(x[8]+x[11], 13)
		x[10] ^= bits.RotateLeft32(x[9]+x[8], 18)
		x[12] ^= bits.RotateLeft32(x[15]+x[14], 7)
		x[13] ^= bits.RotateLeft32(x[12]+x[15], 9)
		x[14] ^= bits.RotateLeft32(x[13]+x[12], 13)
		x[15] ^= bits.RotateLeft32(x[14]+x[13], 18)
	}
	for i := 0; i < 16; i++ {
		b[i] += x[i*5%16]
	}
}

// pwxform on one 64-byte block X: PWXgather=4 lanes of PWXsimple=2 64-bit words (X[j][k][lo,hi] = j*4+k*2).
func (c *ypCtx) pwxform(X []uint32) {
	S := c.S
	s0, s1, s2 := c.s0, c.s1, c.s2
	w := c.w
	for i := 0; i < c.pwxRounds; i++ {
		for j := 0; j < 4; j++ {
			xl, xh := X[j*4], X[j*4+1]
			p0 := s0 + int((xl&c.smask)>>2)
			p1 := s1 + int((xh&c.smask)>>2)
			for k := 0; k < 2; k++ {
				sv0 := uint64(S[p0+k*2+1])<<32 | uint64(S[p0+k*2])
				sv1 := uint64(S[p1+k*2+1])<<32 | uint64(S[p1+k*2])
				lo, hi := X[j*4+k*2], X[j*4+k*2+1]
				x := uint64(hi)*uint64(lo) + sv0
				x ^= sv1
				X[j*4+k*2], X[j*4+k*2+1] = uint32(x), uint32(x>>32)
			}
			if c.version != ypV05 && (i == 0 || j < 2) {
				if j&1 != 0 {
					for k := 0; k < 2; k++ {
						S[s1+w*2], S[s1+w*2+1] = X[j*4+k*2], X[j*4+k*2+1]
						w++
					}
				} else {
					for k := 0; k < 2; k++ {
						S[s0+(w+k)*2], S[s0+(w+k)*2+1] = X[j*4+k*2], X[j*4+k*2+1]
					}
				}
			}
		}
	}
	if c.version != ypV05 {
		c.s0, c.s1, c.s2 = s2, s0, s1
		c.w = w & ((1<<c.swidth)*2 - 1)
	}
}

func (c *ypCtx) blockmixPwx(B []uint32, r int) {
	X := c.pwx
	r1 := 128 * r / 64
	copy(X, B[(r1-1)*16:r1*16])
	for i := 0; i < r1; i++ {
		if r1 > 1 {
			for k := 0; k < 16; k++ {
				X[k] ^= B[i*16+k]
			}
		}
		c.pwxform(X)
		copy(B[i*16:i*16+16], X)
	}
	i := (r1 - 1) * 64 / 64
	ypSalsa(B[i*16:i*16+16], c.salsaRounds)
	for i++; i < 2*r; i++ {
		for k := 0; k < 16; k++ {
			B[i*16+k] ^= B[(i-1)*16+k]
		}
		ypSalsa(B[i*16:i*16+16], c.salsaRounds)
	}
}

func (c *ypCtx) blockmixSalsa(B []uint32) {
	X := c.blk
	copy(X, B[16:32])
	for i := 0; i < 2; i++ {
		for k := 0; k < 16; k++ {
			X[k] ^= B[i*16+k]
		}
		ypSalsa(X, c.salsaRounds)
		copy(B[i*16:i*16+16], X)
	}
}

func p2floor(x uint32) uint32 {
	for y := x & (x - 1); y != 0; y = x & (x - 1) {
		x = y
	}
	return x
}

func (c *ypCtx) loadX(r int) {
	for k := 0; k < 2*r; k++ {
		for i := 0; i < 16; i++ {
			c.X[k*16+i] = binary.LittleEndian.Uint32(c.B[(k*16+i*5%16)*4:])
		}
	}
}

func (c *ypCtx) storeX(r int) {
	for k := 0; k < 2*r; k++ {
		for i := 0; i < 16; i++ {
			binary.LittleEndian.PutUint32(c.B[(k*16+i*5%16)*4:], c.X[k*16+i])
		}
	}
}

func (c *ypCtx) smix1(r, N int, V []uint32, isS bool) {
	s := 32 * r
	X := c.X[:s]
	c.loadX(r)
	if c.version != ypV05 {
		for k := 1; k < r; k++ {
			copy(X[k*32:k*32+32], X[(k-1)*32:k*32])
			c.blockmixPwx(X[k*32:k*32+32], 1)
		}
	}
	for i := 0; i < N; i++ {
		copy(V[i*s:i*s+s], X)
		if i > 1 {
			n := p2floor(uint32(i))
			j := int((X[(2*r-1)*16] & (n - 1)) + (uint32(i) - n))
			v := V[j*s : j*s+s]
			for k := range X {
				X[k] ^= v[k]
			}
		}
		if isS {
			c.blockmixSalsa(X)
		} else {
			c.blockmixPwx(X, r)
		}
	}
	c.storeX(r)
}

func (c *ypCtx) smix2(r, N, nloop int) {
	s := 32 * r
	X := c.X[:s]
	V := c.V
	c.loadX(r)
	for i := 0; i < nloop; i++ {
		j := int(X[(2*r-1)*16] & uint32(N-1))
		v := V[j*s : j*s+s]
		for k := range X {
			X[k] ^= v[k]
		}
		if nloop != 2 {
			copy(v, X)
		}
		c.blockmixPwx(X, r)
	}
	c.storeX(r)
}

func (c *ypCtx) smix() {
	nall := (c.N + 2) / 3
	nrw := nall
	nall = (nall + 1) &^ 1
	if c.version == ypV05 {
		nrw &^= 1
	} else {
		nrw = (nrw + 1) &^ 1
	}
	sN := len(c.S) * 4 / 128
	c.smix1(1, sN, c.S, true)
	c.smix1(c.r, c.N, c.V, false)
	c.smix2(c.r, c.N, nrw)
	c.smix2(c.r, c.N, nall-nrw)
}

func (c *ypCtx) hash(src []byte, out *[32]byte) {
	c.s0, c.s1, c.s2 = 0, (1<<c.swidth)*2*2, (1<<c.swidth)*2*2*2
	c.w = 0
	h := sha256.Sum256(src)
	salt := src
	if c.version != ypV05 {
		salt = c.pers
	}
	pbkdf2once(h[:], salt, c.B)
	copy(h[:], c.B[:32])
	if c.version == ypV05 {
		c.smix()
		pbkdf2once(h[:], c.B, out[:])
		if c.pers != nil {
			m := hmac.New(sha256.New, out[:])
			m.Write(c.pers)
			*out = sha256.Sum256(m.Sum(nil))
		}
		return
	}
	c.smix()
	m := hmac.New(sha256.New, c.B[len(c.B)-64:])
	m.Write(h[:])
	copy(out[:], m.Sum(nil))
}
