package main

// Share sound (CPU-miner mode): a MIDI file the owner uploads plays on the control board beeper
// after each accepted share. The player is the owner's /config/beep (it parses and plays the file);
// this side only stores the upload, the on/off switch and the length limit, and starts test plays.

import (
	"bytes"
	"encoding/json"
	"io"
	"net/http"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"time"
	"unicode"
)

const maxShareMIDI = 256 * 1024

type shareSound struct {
	Enabled    bool    `json:"enabled"`
	MaxSeconds float64 `json:"max_seconds"`
	Name       string  `json:"name"`
	Notes      int     `json:"notes"`
	Seconds    float64 `json:"seconds"`
	Sound      string  `json:"sound"` // woop (default chirp), dixie (retired horn call), midi (the upload)
}

func (a *App) shareSoundPaths() (cfg, song, player string) {
	return filepath.Join(a.ConfigDir, "share-sound.json"), filepath.Join(a.ConfigDir, "share.mid"), filepath.Join(a.ConfigDir, "beep")
}

func (a *App) loadShareSound() shareSound {
	cfg, _, _ := a.shareSoundPaths()
	s := shareSound{Enabled: true, MaxSeconds: 10}
	if b, e := os.ReadFile(cfg); e == nil {
		json.Unmarshal(b, &s)
	}
	if s.MaxSeconds <= 0 || s.MaxSeconds > 120 {
		s.MaxSeconds = 10
	}
	if s.Sound != "dixie" && s.Sound != "midi" {
		s.Sound = "woop"
	}
	return s
}

func (a *App) shareSoundState() map[string]any {
	s := a.loadShareSound()
	_, song, player := a.shareSoundPaths()
	_, eSong := os.Stat(song)
	_, ePlayer := os.Stat(player)
	if eSong != nil {
		s.Name, s.Notes, s.Seconds = "", 0, 0
	}
	return map[string]any{"share_sound": s, "has_file": eSong == nil, "player_installed": ePlayer == nil, "cpu_mode": cpuMode(), "max_upload": maxShareMIDI}
}

func (a *App) saveShareSound(body io.Reader) (any, error) {
	var in struct {
		Enabled    bool    `json:"enabled"`
		MaxSeconds float64 `json:"max_seconds"`
		Sound      string  `json:"sound"`
	}
	if e := json.NewDecoder(io.LimitReader(body, 4096)).Decode(&in); e != nil {
		return nil, fail(400, "Invalid share sound settings")
	}
	if in.MaxSeconds < 1 || in.MaxSeconds > 120 {
		return nil, fail(400, "Length limit must be 1 to 120 seconds")
	}
	if in.Sound != "woop" && in.Sound != "dixie" && in.Sound != "midi" {
		return nil, fail(400, "Sound must be woop, dixie or midi")
	}
	_, song, _ := a.shareSoundPaths()
	if _, e := os.Stat(song); in.Sound == "midi" && e != nil {
		return nil, fail(400, "Upload a MIDI file first")
	}
	s := a.loadShareSound()
	s.Enabled, s.MaxSeconds, s.Sound = in.Enabled, in.MaxSeconds, in.Sound
	if e := a.writeShareSound(s); e != nil {
		return nil, e
	}
	return a.shareSoundState(), nil
}

func (a *App) writeShareSound(s shareSound) error {
	cfg, _, _ := a.shareSoundPaths()
	b, _ := json.Marshal(s)
	return atomicFile(cfg, b, 0600)
}

// cleanName keeps a short, printable display name; it is never used as a path.
func cleanName(n string) string {
	n = filepath.Base(strings.ReplaceAll(n, "\\", "/"))
	if n == "." || n == "/" {
		n = ""
	}
	var b strings.Builder
	for _, r := range n {
		if unicode.IsPrint(r) && b.Len() < 64 {
			b.WriteRune(r)
		}
	}
	if b.Len() == 0 {
		return "song.mid"
	}
	return b.String()
}

func (a *App) uploadShareSound(r *http.Request) (any, error) {
	_, song, player := a.shareSoundPaths()
	if _, e := os.Stat(player); e != nil {
		return nil, fail(409, "The beeper player (/config/beep) is not installed")
	}
	r.Body = http.MaxBytesReader(nil, r.Body, maxShareMIDI+64*1024)
	if e := r.ParseMultipartForm(maxShareMIDI + 64*1024); e != nil {
		return nil, fail(400, "MIDI file is too large (256 KB limit) or the upload is invalid")
	}
	defer r.MultipartForm.RemoveAll()
	f, h, e := r.FormFile("midi")
	if e != nil {
		return nil, fail(400, "Choose a MIDI file")
	}
	defer f.Close()
	b, e := io.ReadAll(io.LimitReader(f, maxShareMIDI+1))
	if e != nil {
		return nil, e
	}
	if len(b) > maxShareMIDI {
		return nil, fail(400, "MIDI file is too large (256 KB limit)")
	}
	if !bytes.HasPrefix(b, []byte("MThd")) {
		return nil, fail(400, "Not a standard MIDI file (.mid)")
	}
	tmp := song + ".upload"
	if e = atomicFile(tmp, b, 0600); e != nil {
		return nil, e
	}
	out, e := run(10*time.Second, player, "-check", tmp)
	if e != nil {
		os.Remove(tmp)
		msg := strings.TrimSpace(strings.TrimPrefix(strings.TrimSpace(string(out)), "beep:"))
		if msg == "" {
			msg = "unreadable MIDI file"
		}
		return nil, fail(400, "MIDI file rejected: "+msg)
	}
	var info struct {
		Notes   int     `json:"notes"`
		Seconds float64 `json:"seconds"`
	}
	json.Unmarshal(bytes.TrimSpace(out), &info)
	if e = os.Rename(tmp, song); e != nil {
		os.Remove(tmp)
		return nil, e
	}
	s := a.loadShareSound()
	s.Name, s.Notes, s.Seconds, s.Sound = cleanName(h.Filename), info.Notes, info.Seconds, "midi"
	if e = a.writeShareSound(s); e != nil {
		return nil, e
	}
	return a.shareSoundState(), nil
}

func (a *App) removeShareSound() (any, error) {
	_, song, _ := a.shareSoundPaths()
	if e := os.Remove(song); e != nil && !os.IsNotExist(e) {
		return nil, e
	}
	s := a.loadShareSound()
	s.Name, s.Notes, s.Seconds = "", 0, 0
	if s.Sound == "midi" {
		s.Sound = "woop"
	}
	if e := a.writeShareSound(s); e != nil {
		return nil, e
	}
	return a.shareSoundState(), nil
}

// testShareSound starts one play in the background (even when switched off) and returns at once.
func (a *App) testShareSound() (any, error) {
	_, _, player := a.shareSoundPaths()
	if _, e := os.Stat(player); e != nil {
		return nil, fail(409, "The beeper player (/config/beep) is not installed")
	}
	cmd := exec.Command(player, "-test")
	if e := cmd.Start(); e != nil {
		return nil, e
	}
	go cmd.Wait()
	return map[string]any{"playing": true}, nil
}
