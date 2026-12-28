// SPDX-License-Identifier: BSD-3-Clause
package bridge

import (
	"encoding/json"
	"os"
	"path/filepath"
	"syscall"
	"testing"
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
