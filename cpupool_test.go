package main

import (
	"encoding/json"
	"net/http/httptest"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func TestCPUPoolSaveWritesQuotedArgsAndKeepsExtra(t *testing.T) {
	boardConfig = t.TempDir()
	os.WriteFile(filepath.Join(boardConfig, "l3cpu.args"), []byte("EXTRA=\"-on-accept /config/beep\"\n"), 0o600)
	os.WriteFile(filepath.Join(boardConfig, "mode"), []byte("cpu\n"), 0o644)
	os.WriteFile(filepath.Join(boardConfig, "mine.off"), nil, 0o644) // paused: nothing to restart
	a := &App{ConfigDir: t.TempDir()}
	if _, e := a.saveCPUPool(jsonReq("/", `{"pool":"stratum+tcp://pool.example.com:3333","worker":"me.w1","pass":"","algo":"yespowerr16"}`)); e != nil {
		t.Fatal(e)
	}
	b, _ := os.ReadFile(filepath.Join(boardConfig, "l3cpu.args"))
	for _, want := range []string{"POOL='pool.example.com:3333'", "WORKER='me.w1'", "PASS='x'", "ALGO='yespowerr16'", "EXTRA='-on-accept /config/beep'"} {
		if !strings.Contains(string(b), want) {
			t.Errorf("args file lacks %s:\n%s", want, b)
		}
	}
	got := readCPUPool()
	if got.Pool != "pool.example.com:3333" || got.Worker != "me.w1" || got.Extra != "-on-accept /config/beep" {
		t.Fatalf("read back %+v", got)
	}
}

func TestCPUPoolRejectsShellSyntax(t *testing.T) {
	boardConfig = t.TempDir()
	a := &App{ConfigDir: t.TempDir()}
	for _, body := range []string{
		`{"pool":"","worker":"me';reboot;'","algo":"yespowerr16"}`,
		`{"pool":"x.com:1$(id)","worker":"me.w1","algo":"yespowerr16"}`,
		`{"pool":"","worker":"me.w1","pass":"a b","algo":"yespowerr16"}`,
		`{"pool":"","worker":"","algo":"yespowerr16"}`,
		`{"pool":"","worker":"me.w1","algo":"sha256"}`,
		`{"pool":"x.com:99999","worker":"me.w1","algo":"scrypt"}`,
	} {
		if _, e := a.saveCPUPool(jsonReq("/", body)); e == nil {
			t.Errorf("accepted %s", body)
		}
	}
	if _, e := os.Stat(filepath.Join(boardConfig, "l3cpu.args")); e == nil {
		t.Fatal("a rejected save wrote the file")
	}
}

func TestCPUPoolReadIsReadOnlyAction(t *testing.T) {
	boardConfig = t.TempDir()
	a := &App{ConfigDir: t.TempDir(), Preview: true}
	w := httptest.NewRecorder()
	a.ServeHTTP(w, httptest.NewRequest("GET", "/?action=cpu-pool", nil))
	var out map[string]any
	json.Unmarshal(w.Body.Bytes(), &out)
	if w.Code != 200 || out["algo"] != "yespowerr16" {
		t.Fatalf("%d %s", w.Code, w.Body.String())
	}
}
