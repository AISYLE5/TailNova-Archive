// SPDX-License-Identifier: BSD-3-Clause
package bridge

import (
	"encoding/json"
	"fmt"
	"os"
	"path/filepath"
	"strings"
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
	return os.Remove(record)
}
