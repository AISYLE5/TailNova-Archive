// SPDX-License-Identifier: BSD-3-Clause
package bridge

import (
	"context"
	"crypto/sha256"
	"encoding/json"
	"fmt"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"syscall"
	"time"

	"golang.org/x/sys/unix"
)

const receiptRoot = home + "/receipts"
const localReceipts = receiptRoot + "/local"

func (s *service) deliveryAccount() string {
	st := s.lb.Status()
	if st.Self == nil || st.Self.ID == "" || !wanted() {
		return ""
	}
	return fmt.Sprintf("%d:%s", st.Self.UserID, st.Self.ID)
}
func accountReceipts(id string) string {
	return fmt.Sprintf("%s/%x", receiptRoot, sha256.Sum256([]byte(id)))
}

func copyDelivery(dst *os.Root, dir, name string, src io.Reader, size int64, record string, validate func() error) error {
	df, err := dst.Open(dir)
	if err != nil {
		return err
	}
	defer df.Close()
	recorded := false
	hooks := deliveryHooks{
		staged: func(path string, file *os.File) error {
			st, err := file.Stat()
			if err != nil {
				return err
			}
			stat := st.Sys().(*syscall.Stat_t)
			data, err := json.Marshal(stagedFile{path, stat.Dev, stat.Ino})
			if err != nil {
				return err
			}
			parent := filepath.Dir(record)
			if _, err = os.Stat(parent); os.IsNotExist(err) {
				if err = os.MkdirAll(parent, 0700); err != nil {
					return err
				}
				if err = syncDirectory(home); err != nil {
					return err
				}
				if err = syncDirectory(receiptRoot); err != nil {
					return err
				}
			} else if err != nil {
				return err
			}
			err = writeAtomic(record, string(data), true)
			recorded = err == nil
			return err
		},
		before: validate,
		publish: func(root *os.Root, tmp, target string) error {
			fd := int(df.Fd())
			err := unix.Renameat2(fd, filepath.Base(tmp), fd, filepath.Base(target), unix.RENAME_NOREPLACE)
			if err == unix.EOPNOTSUPP || err == unix.EINVAL || err == unix.ENOSYS {
				return root.Link(tmp, target)
			}
			return err
		},
	}
	err = exportWith(dst, dir, name, src, size, hooks)
	if err != nil && recorded {
		if cleanup := clearReceipt(record); cleanup != nil {
			return fmt.Errorf("%w: receipt cleanup: %v", err, cleanup)
		}
	}
	return err
}

func moveDelivery(dst *os.Root, dir, path string) error {
	f, e := os.OpenFile(path, os.O_RDONLY|syscall.O_NOFOLLOW|syscall.O_NONBLOCK, 0)
	if e != nil {
		return e
	}
	defer f.Close()
	st, e := f.Stat()
	if e != nil || !st.Mode().IsRegular() {
		return os.ErrInvalid
	}
	name := filepath.Base(path)
	record := receiptPath(localReceipts, name)
	if e = recoverStage(dst, record); e != nil {
		return e
	}
	validate := func() error {
		current, err := os.Lstat(path)
		if err != nil || !os.SameFile(st, current) || !wanted() {
			return os.ErrInvalid
		}
		return nil
	}
	// Use a single no-clobber rename when the storage provider supports it.
	df, e := dst.Open(dir)
	if e != nil {
		return e
	}
	defer df.Close()
	if err := validate(); err != nil {
		return err
	}
	for i := 0; i <= 1000; i++ {
		e = unix.Renameat2(unix.AT_FDCWD, path, int(df.Fd()), numbered(name, i), unix.RENAME_NOREPLACE)
		if e == nil {
			return nil
		}
		if os.IsExist(e) {
			continue
		}
		break
	}
	if os.IsExist(e) {
		return e
	}
	if e = copyDelivery(dst, dir, name, f, st.Size(), record, validate); e != nil {
		return e
	}
	if e = validate(); e != nil {
		return e
	}
	if e = os.Remove(path); e != nil {
		return e
	}
	return clearReceipt(record)
}

// Only enumerate the private inbox. Recover public temps by exact private record.
const dropDir = "/data/adb/tailscale/incoming"

func (s *service) deliver(pull bool) {
	s.delivery.Lock()
	s.delivery.pull = s.delivery.pull || pull
	if s.delivery.active {
		s.delivery.again = true
		s.delivery.Unlock()
		return
	}
	s.delivery.active = true
	for {
		pull = s.delivery.pull
		s.delivery.pull = false
		s.delivery.again = false
		s.delivery.Unlock()
		s.drain(pull)
		s.delivery.Lock()
		if !s.delivery.again {
			break
		}
	}
	s.delivery.active = false
	s.delivery.Unlock()
}

func (s *service) drain(pull bool) {
	if !wanted() {
		return
	}
	count := 0
	failed := true
	defer func() { s.notifyDelivery(count, failed, pull) }()
	dst, e := os.OpenRoot("/storage")
	if e != nil {
		return
	}
	defer dst.Close()
	saved, err := readReceiveSetting(home + "/taildrop.dir")
	if err != nil {
		return
	}
	dir, e := prepareReceiveDir(dst, saved)
	if e != nil {
		return
	}
	failed = false
	entries, listErr := os.ReadDir(dropDir)
	if listErr == nil {
		names := make([]string, 0, len(entries))
		for _, entry := range entries {
			names = append(names, entry.Name())
		}
		if err := reconcileReceipts(localReceipts, names); err != nil {
			failed = true
			fmt.Fprintln(os.Stderr, err)
		}
	} else if !os.IsNotExist(listErr) {
		failed = true
		fmt.Fprintln(os.Stderr, listErr)
	}
	for _, entry := range entries {
		if !entry.Type().IsRegular() || strings.HasSuffix(entry.Name(), ".partial") {
			continue
		}
		if err := moveDelivery(dst, dir, filepath.Join(dropDir, entry.Name())); err == nil {
			count++
		} else {
			failed = true
			fmt.Fprintln(os.Stderr, "Taildrop delivery:", err)
		}
	}
	if pull {
		account := s.deliveryAccount
		id := account()
		if id == "" {
			return
		}
		validate := func() error {
			if id == "" || account() != id {
				return os.ErrPermission
			}
			return nil
		}
		ctx, cancel := context.WithTimeout(context.Background(), 24*time.Hour)
		defer cancel()
		pending, listErr := s.client.WaitingFiles(ctx)
		if listErr != nil {
			failed = true
			fmt.Fprintln(os.Stderr, "Taildrop list:", listErr)
		}
		receipts := accountReceipts(id)
		if listErr == nil && validate() == nil {
			names := make([]string, 0, len(pending))
			for _, item := range pending {
				names = append(names, item.Name)
			}
			if err := reconcileReceipts(receipts, names); err != nil {
				failed = true
				fmt.Fprintln(os.Stderr, err)
			}
		}
		for _, item := range pending {
			if validate() != nil || listErr != nil {
				break
			}
			if filepath.Base(item.Name) != item.Name {
				continue
			}
			record := receiptPath(receipts, item.Name)
			if err := recoverStage(dst, record); err != nil {
				failed = true
				fmt.Fprintln(os.Stderr, "Taildrop recovery:", err)
				continue
			}
			body, size, err := s.client.GetWaitingFile(ctx, item.Name)
			if err != nil {
				failed = true
				continue
			}
			if size != item.Size {
				body.Close()
				failed = true
				continue
			}
			err = copyDelivery(dst, dir, item.Name, body, size, record, validate)
			body.Close()
			if err != nil {
				failed = true
				fmt.Fprintln(os.Stderr, "Taildrop delivery:", err)
				continue
			}
			count++
			// A concurrent preference edit is bounded by the admin deadline.
			// Wait for it, then revalidate before issuing a name-only DELETE.
			err = acknowledge(&s.accountLock, validate, func() error {
				ack, stop := context.WithTimeout(ctx, 10*time.Second)
				defer stop()
				return s.client.DeleteWaitingFile(ack, item.Name)
			})
			if err != nil {
				failed = true
				fmt.Fprintln(os.Stderr, "Taildrop acknowledgement:", err)
				continue
			}
			if err := clearReceipt(record); err != nil {
				failed = true
				fmt.Fprintln(os.Stderr, err)
			}
		}
	}
}

func (s *service) notifyDelivery(count int, failed, pull bool) {
	warn := failed && !s.delivery.warned
	if pull || failed {
		s.delivery.warned = failed
	}
	if count > 0 || warn {
		action := "com.aisyle.tailnova.RECEIVED"
		if failed {
			action = "com.aisyle.tailnova.RECEIVE_REVIEW"
		}
		ctx, cancel := context.WithTimeout(context.Background(), 10*time.Second)
		defer cancel()
		exec.CommandContext(ctx, "/system/bin/am", "start", "-f", "0x10000000", "-n", "com.aisyle.tailnova/.ReceiveNotifier", "-a", action).Run()
	}
}
