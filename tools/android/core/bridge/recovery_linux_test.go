// SPDX-License-Identifier: BSD-3-Clause
package bridge

import (
	"encoding/json"
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"syscall"
	"testing"
	"unicode/utf8"
)

func TestStageRecovery(t *testing.T) {
	for _, state := range []string{"partial", "linked", "renamed", "replaced"} {
		t.Run(state, func(t *testing.T) {
			root, err := os.OpenRoot(t.TempDir())
			if err != nil {
				t.Fatal(err)
			}
			defer root.Close()
			const tmp = ".tailnova-test.part"
			if err := root.WriteFile(tmp, []byte("data"), 0600); err != nil {
				t.Fatal(err)
			}
			info, err := root.Stat(tmp)
			if err != nil {
				t.Fatal(err)
			}
			st := info.Sys().(*syscall.Stat_t)
			record := filepath.Join(t.TempDir(), "receipt")
			data, err := json.Marshal(stagedFile{tmp, st.Dev, st.Ino})
			if err != nil {
				t.Fatal(err)
			}
			if err := writeSetting(record, string(data)); err != nil {
				t.Fatal(err)
			}
			switch state {
			case "linked":
				err = root.Link(tmp, "final")
			case "renamed", "replaced":
				err = root.Rename(tmp, "final")
				if err == nil && state == "replaced" {
					err = root.WriteFile(tmp, []byte("other"), 0600)
				}
			}
			if err != nil {
				t.Fatal(err)
			}
			err = recoverStage(root, record)
			if state == "partial" {
				if err != nil {
					t.Fatal(err)
				}
				if _, err := root.Stat(tmp); !os.IsNotExist(err) {
					t.Fatal("stale temp")
				}
				if _, err := os.Stat(record); !os.IsNotExist(err) {
					t.Fatal("stale receipt")
				}
				return
			}
			if err == nil {
				t.Fatal("unsafe replay")
			}
			if _, err := os.Stat(record); err != nil {
				t.Fatal(err)
			}
			if b, err := root.ReadFile("final"); err != nil || string(b) != "data" {
				t.Fatal("lost published file")
			}
			if state == "replaced" {
				if b, err := root.ReadFile(tmp); err != nil || string(b) != "other" {
					t.Fatal("removed unrelated file")
				}
			}
		})
	}
}

func TestReceiptReconciliation(t *testing.T) {
	dir := t.TempDir()
	name := "video.mp4"
	record := receiptPath(dir, name)
	if err := writeAtomic(record, "hold", true); err != nil {
		t.Fatal(err)
	}
	if err := reconcileReceipts(dir, []string{name}); err != nil {
		t.Fatal(err)
	}
	if _, err := os.Stat(record); err != nil {
		t.Fatal(err)
	}
	if err := reconcileReceipts(dir, nil); err != nil {
		t.Fatal(err)
	}
	if _, err := os.Stat(record); !os.IsNotExist(err) {
		t.Fatal("stale hold")
	}
	root, err := os.OpenRoot(dir)
	if err != nil {
		t.Fatal(err)
	}
	defer root.Close()
	if err := recoverStage(root, record); err != nil {
		t.Fatal(err)
	}
	if err := exportFile(root, ".", name, strings.NewReader("new"), 3); err != nil {
		t.Fatal(err)
	}
}

func TestLongConflictNames(t *testing.T) {
	for _, ext := range []string{".zip", ".tar.gz", ".tar.bz2", ".tar.xz", ".tar.zst"} {
		name := strings.Repeat("文", (255-len(ext))/3) + ext
		got := numbered(name, 1000)
		if len(got) > 255 || !utf8.ValidString(got) || !strings.HasSuffix(got, " (1000)"+ext) {
			t.Fatal(got)
		}
	}
}

func TestAcknowledgementWaitsForPreferenceEdit(t *testing.T) {
	for _, changed := range []bool{false, true} {
		var lock sync.Mutex
		lock.Lock()
		removed := false
		account := "initial"
		started := make(chan struct{})
		done := make(chan error, 1)
		go func() {
			close(started)
			done <- acknowledge(&lock, func() error {
				if account != "initial" {
					return os.ErrPermission
				}
				return nil
			}, func() error { removed = true; return nil })
		}()
		<-started
		if len(done) != 0 {
			t.Fatal("did not wait for preference edit")
		}
		if changed {
			account = "other"
		}
		lock.Unlock()
		if err := <-done; (err != nil) != changed || removed == changed {
			t.Fatal(err, removed)
		}
	}
}

func BenchmarkSmallDelivery(b *testing.B) {
	dir := b.TempDir()
	root, err := os.OpenRoot(dir)
	if err != nil {
		b.Fatal(err)
	}
	defer root.Close()
	payload := strings.Repeat("x", 1024)
	b.SetBytes(int64(len(payload)))
	for i := 0; b.Loop(); i++ {
		name := fmt.Sprintf("%d.txt", i)
		record := receiptPath(dir, name)
		if err := writeAtomic(record, "hold", true); err != nil {
			b.Fatal(err)
		}
		if err := exportFile(root, ".", name, strings.NewReader(payload), int64(len(payload))); err != nil {
			b.Fatal(err)
		}
		if err := clearReceipt(record); err != nil {
			b.Fatal(err)
		}
	}
}
