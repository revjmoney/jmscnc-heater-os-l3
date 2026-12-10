package main

import (
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func boardDir(t *testing.T) string {
	t.Helper()
	dir := t.TempDir()
	boardConfig, boardJobDir = dir, filepath.Join(dir, "state")
	return dir
}


func jsonReq(target, body string) *http.Request {
	r := httptest.NewRequest("POST", target, strings.NewReader(body))
	r.Header.Set("Content-Type", "application/json")
	return r
}

func TestBoardModeDefaults(t *testing.T) {
	dir := boardDir(t)
	if boardMode() != "hashboards" {
		t.Fatal("plain Heater OS board (no tools, no mode file) must be hashboards")
	}
	os.WriteFile(filepath.Join(dir, "boot.sh"), nil, 0o755)
	os.WriteFile(filepath.Join(dir, "l3cpu"), nil, 0o755)
	if boardMode() != "cpu" {
		t.Fatal("tools installed, no mode file: cpu like boot.sh")
	}
	os.WriteFile(filepath.Join(dir, "mode"), []byte("hashboards\n"), 0o644)
	if boardMode() != "hashboards" {
		t.Fatal("mode file must win")
	}
}

func TestBoardDemoRefusedInHashboardMode(t *testing.T) {
	dir := boardDir(t)
	os.WriteFile(filepath.Join(dir, "mode"), []byte("hashboards\n"), 0o644)
	r := jsonReq("/?action=board-demo", `{"op":"all"}`)
	if _, e := (&App{}).boardDemo(r); e == nil || !strings.Contains(e.Error(), "Hashboard mode") {
		t.Fatalf("want the hashboard-mode refusal, got %v", e)
	}
}

func TestBoardSwitchModeNeedsTypedYES(t *testing.T) {
	dir := boardDir(t)
	os.WriteFile(filepath.Join(dir, "boot.sh"), nil, 0o755)
	r := jsonReq("/?action=board-mode", `{"mode":"hashboards","confirm":"yes please"}`)
	if _, e := (&App{}).boardSwitchMode(r); e == nil || !strings.Contains(e.Error(), "YES") {
		t.Fatalf("want a YES refusal, got %v", e)
	}
	if exists(filepath.Join(dir, "mode")) {
		t.Fatal("mode file written without confirmation")
	}
}

func TestBoardJobHbcheckValidates(t *testing.T) {
	dir := boardDir(t)
	os.WriteFile(filepath.Join(dir, "hbcheck"), nil, 0o755)
	for _, body := range []string{`{"job":"hbcheck","connector":5,"confirm":"GO"}`, `{"job":"hbcheck","connector":2,"confirm":"no"}`, `{"job":"rm -rf"}`} {
		r := jsonReq("/?action=board-job", body)
		if _, e := (&App{}).boardJob(r); e == nil {
			t.Fatalf("%s: want an error", body)
		}
	}
}

func TestMissingToolsAreReported(t *testing.T) {
	boardDir(t)
	r := jsonReq("/?action=board-mine", `{"on":true}`)
	if _, e := (&App{}).boardMine(r); e == nil || !strings.Contains(e.Error(), "board tools") {
		t.Fatalf("want a missing-tools message, got %v", e)
	}
}

func TestStatusWhenPausedInHashboardMode(t *testing.T) {
	dir := boardDir(t)
	os.WriteFile(filepath.Join(dir, "mode"), []byte("hashboards\n"), 0o644)
	os.WriteFile(filepath.Join(dir, "mine.off"), nil, 0o644)
	v, e := (&App{}).status()
	if e != nil {
		t.Fatal(e)
	}
	m := v.(map[string]any)
	if m["paused"] != true || m["board_mode"] != "hashboards" {
		t.Fatalf("got %v", m)
	}
}

func TestTermActionsNeedWritableRequest(t *testing.T) {
	a := &App{Preview: true}
	for _, act := range []string{"term-open", "term-write", "term-read", "board-mine", "board-mode"} {
		w := httptest.NewRecorder()
		a.ServeHTTP(w, httptest.NewRequest("POST", "/?action="+act, strings.NewReader(`{}`)))
		if w.Code != 403 {
			t.Fatalf("%s in preview: code %d, want 403", act, w.Code)
		}
	}
}
