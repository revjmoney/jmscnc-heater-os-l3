package main

import (
	"bytes"
	"mime/multipart"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func shareApp(t *testing.T) *App {
	return &App{ConfigDir: t.TempDir(), StateDir: t.TempDir()}
}

func uploadReq(name string, body []byte) *http.Request {
	var b bytes.Buffer
	w := multipart.NewWriter(&b)
	f, _ := w.CreateFormFile("midi", name)
	f.Write(body)
	w.Close()
	r := httptest.NewRequest("POST", "/?action=share-sound-upload", &b)
	r.Header.Set("Content-Type", w.FormDataContentType())
	return r
}

func TestShareSoundDefaultsToWoop(t *testing.T) {
	st := shareApp(t).shareSoundState()
	s := st["share_sound"].(shareSound)
	if !s.Enabled || s.MaxSeconds != 10 || s.Sound != "woop" || st["has_file"] != false || st["player_installed"] != false {
		t.Fatalf("defaults %+v %v", s, st)
	}
}

func TestShareSoundSaveValidates(t *testing.T) {
	a := shareApp(t)
	for _, body := range []string{
		`{"enabled":true,"max_seconds":10,"sound":"siren"}`,
		`{"enabled":true,"max_seconds":0,"sound":"woop"}`,
		`{"enabled":true,"max_seconds":500,"sound":"woop"}`,
		`{"enabled":true,"max_seconds":10,"sound":"midi"}`, // no file uploaded yet
		`not json`,
	} {
		if _, e := a.saveShareSound(strings.NewReader(body)); e == nil {
			t.Fatalf("accepted %s", body)
		}
	}
	if _, e := a.saveShareSound(strings.NewReader(`{"enabled":false,"max_seconds":30,"sound":"dixie"}`)); e != nil {
		t.Fatal(e)
	}
	if s := a.loadShareSound(); s.Enabled || s.MaxSeconds != 30 || s.Sound != "dixie" {
		t.Fatalf("saved %+v", s)
	}
}

func TestShareSoundUploadNeedsPlayerAndMIDI(t *testing.T) {
	a := shareApp(t)
	if _, e := a.uploadShareSound(uploadReq("x.mid", []byte("MThd\x00\x00\x00\x06"))); e == nil {
		t.Fatal("upload accepted with no player installed")
	}
	os.WriteFile(filepath.Join(a.ConfigDir, "beep"), []byte("stub"), 0o755)
	if _, e := a.uploadShareSound(uploadReq("x.mp3", []byte("ID3 not a midi file"))); e == nil || !strings.Contains(e.Error(), "MIDI") {
		t.Fatalf("non-MIDI accepted: %v", e)
	}
	big := append([]byte("MThd"), make([]byte, maxShareMIDI)...)
	if _, e := a.uploadShareSound(uploadReq("big.mid", big)); e == nil {
		t.Fatal("oversized upload accepted")
	}
	if _, e := os.Stat(filepath.Join(a.ConfigDir, "share.mid")); e == nil {
		t.Fatal("a rejected upload left a file")
	}
}

func TestShareSoundRemoveFallsBackToWoop(t *testing.T) {
	a := shareApp(t)
	os.WriteFile(filepath.Join(a.ConfigDir, "share.mid"), []byte("MThd"), 0o600)
	if _, e := a.saveShareSound(strings.NewReader(`{"enabled":true,"max_seconds":10,"sound":"midi"}`)); e != nil {
		t.Fatal(e)
	}
	if _, e := a.removeShareSound(); e != nil {
		t.Fatal(e)
	}
	st := a.shareSoundState()
	if st["has_file"] != false || st["share_sound"].(shareSound).Sound != "woop" {
		t.Fatalf("after remove %v", st)
	}
}

func TestCleanName(t *testing.T) {
	for in, want := range map[string]string{
		`C:\Users\x\song.mid`:    "song.mid",
		"../../etc/passwd":       "passwd",
		"bad\x00\x1bname.mid":    "badname.mid",
		"":                       "song.mid",
		strings.Repeat("a", 200): strings.Repeat("a", 64),
	} {
		if got := cleanName(in); got != want {
			t.Fatalf("cleanName(%q) = %q, want %q", in, got, want)
		}
	}
}
