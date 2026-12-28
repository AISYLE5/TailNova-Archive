// SPDX-License-Identifier: BSD-3-Clause
package bridge

import (
	"crypto/rand"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"strings"
	"unicode/utf8"
)

func numbered(name string, n int) string {
	if n == 0 {
		return name
	}
	ext := filepath.Ext(name)
	for _, suffix := range []string{".tar.gz", ".tar.bz2", ".tar.xz", ".tar.zst"} {
		if strings.HasSuffix(name, suffix) {
			ext = suffix
			break
		}
	}
	if ext == name {
		ext = ""
	}
	stem := strings.TrimSuffix(name, ext)
	tag := fmt.Sprintf(" (%d)", n)
	// Keep the extension intact unless it alone consumes the component budget.
	if len(ext)+len(tag)+utf8.UTFMax > 255 {
		stem, ext = name, ""
	}
	limit := 255 - len(tag) - len(ext)
	if len(stem) > limit {
		stem = stem[:limit]
		for len(stem) > 0 && !utf8.ValidString(stem) {
			stem = stem[:len(stem)-1]
		}
	}
	return stem + tag + ext
}

// The destination name is never visible until the entire payload is durable.
// Hooks let the Android worker record the private recovery state and recheck
// the account immediately before publication.
type deliveryHooks struct {
	staged  func(string, *os.File) error
	before  func() error
	publish func(*os.Root, string, string) error
}

func exportFile(dst *os.Root, dir, name string, src io.Reader, size int64) error {
	return exportWith(dst, dir, name, src, size, deliveryHooks{publish: (*os.Root).Link})
}

func exportWith(dst *os.Root, dir, name string, src io.Reader, size int64, hooks deliveryHooks) error {
	if name == "" || name == "." || name == ".." || filepath.Base(name) != name {
		return os.ErrInvalid
	}
	tmp := filepath.Join(dir, ".tailnova-"+rand.Text()+".part")
	out, err := dst.OpenFile(tmp, os.O_WRONLY|os.O_CREATE|os.O_EXCL, 0664)
	if err != nil {
		return err
	}
	defer dst.Remove(tmp)
	if hooks.staged != nil {
		err = hooks.staged(tmp, out)
	}
	if err == nil {
		var n int64
		n, err = io.Copy(out, src)
		if err == nil && size >= 0 && n != size {
			err = io.ErrUnexpectedEOF
		}
	}
	if err == nil {
		err = out.Sync()
	}
	if e := out.Close(); err == nil {
		err = e
	}
	if err != nil {
		return err
	}
	if hooks.before != nil {
		if err = hooks.before(); err != nil {
			return err
		}
	}
	for i := 0; i <= 1000; i++ {
		err = hooks.publish(dst, tmp, filepath.Join(dir, numbered(name, i)))
		if !os.IsExist(err) {
			return err
		}
	}
	return os.ErrExist
}
