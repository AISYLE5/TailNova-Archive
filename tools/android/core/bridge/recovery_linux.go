// SPDX-License-Identifier: BSD-3-Clause
package bridge

import (
	"crypto/sha256"
	"encoding/json"
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"syscall"
)

// A private record points to exactly one staged inode. The serialized worker
// never enumerates shared storage. A missing temp may mean publication won a
// race with process death, so never replay a name-only acknowledgement.
type stagedFile struct {
	Path     string
	Dev, Ino uint64
}

func recoverStage(dst *os.Root, record string) error {
	data, err := os.ReadFile(record)
	if os.IsNotExist(err) {
		return nil
	}
	if err != nil {
		return err
	}
	var item stagedFile
	if json.Unmarshal(data, &item) != nil || !strings.HasPrefix(filepath.Base(item.Path), ".tailnova-") || !strings.HasSuffix(item.Path, ".part") {
		return os.ErrInvalid
	}
	st, err := dst.Lstat(item.Path)
	if err != nil || !st.Mode().IsRegular() {
		return fmt.Errorf("verify previously received file before retrying: %s", record)
	}
	stat := st.Sys().(*syscall.Stat_t)
	// A second link may already be the published file after a crash.
	if stat.Dev != item.Dev || stat.Ino != item.Ino || stat.Nlink != 1 {
		return os.ErrInvalid
	}
	if err = dst.Remove(item.Path); err != nil {
		return err
	}
	return clearReceipt(record)
}

func acknowledge(lock *sync.Mutex, validate, remove func() error) error {
	lock.Lock()
	defer lock.Unlock()
	if err := validate(); err != nil {
		return err
	}
	return remove()
}

func receiptPath(dir, name string) string {
	return filepath.Join(dir, fmt.Sprintf("%x", sha256.Sum256([]byte(name))))
}

func clearReceipt(record string) error {
	if err := os.Remove(record); err != nil {
		return err
	}
	return syncDirectory(filepath.Dir(record))
}

// Only call after a complete listing for this exact inbox. Never remove
// a public file while retiring a hold whose source has disappeared.
func reconcileReceipts(dir string, names []string) error {
	files, err := os.ReadDir(dir)
	if os.IsNotExist(err) {
		return nil
	}
	if err != nil {
		return err
	}
	if len(files) == 0 {
		return nil
	}
	keep := make(map[string]bool, len(names))
	for _, name := range names {
		keep[receiptPath(dir, name)] = true
	}
	for _, file := range files {
		path := filepath.Join(dir, file.Name())
		if len(file.Name()) == 64 && file.Type().IsRegular() && !keep[path] {
			if err := clearReceipt(path); err != nil {
				return err
			}
		}
	}
	return nil
}
