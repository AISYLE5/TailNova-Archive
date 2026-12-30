// SPDX-License-Identifier: BSD-3-Clause
package taildrop

import (
	"context"
	"errors"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func inboxManager(t *testing.T) (string, func() *manager) {
	t.Helper()
	dir := t.TempDir()
	ops, err := newFileOps(dir)
	if err != nil {
		t.Fatal(err)
	}
	return dir, func() *manager {
		m := managerOptions{fileOps: ops, TailNovaScope: "profile:node"}.New()
		t.Cleanup(m.Shutdown)
		return m
	}
}

func TestTailNovaInboxGeneration(t *testing.T) {
	dir, makeManager := inboxManager(t)
	m := makeManager()
	path := filepath.Join(dir, "same.txt")
	if err := os.WriteFile(path, []byte("one"), 0600); err != nil {
		t.Fatal(err)
	}
	page, err := m.tailnovaPage("", 0, 1024)
	rows := page.Items
	if err != nil || len(rows) != 1 {
		t.Fatal(rows, err)
	}
	old := rows[0]
	m2 := makeManager()
	page, err = m2.tailnovaPage("", 0, 1024)
	rows = page.Items
	if err != nil || len(rows) != 1 || old.ID != rows[0].ID {
		t.Fatal("generation not stable", rows, err)
	}
	if err = m.tailnovaDelete(context.Background(), old.ID); err != nil {
		t.Fatal(err)
	}
	if _, err = m2.PutFile("peer", "same.txt", strings.NewReader("two"), 0, 3); err != nil {
		t.Fatal(err)
	}
	page, err = m2.tailnovaPage("", 0, 1024)
	rows = page.Items
	if err != nil || len(rows) != 1 || old.ID == rows[0].ID {
		t.Fatal("replacement reused generation", rows, err)
	}
	if err = m2.tailnovaDelete(context.Background(), old.ID); !errors.Is(err, errTailNovaItemChanged) {
		t.Fatal("old ack:", err)
	}
	if b, err := os.ReadFile(path); err != nil || string(b) != "two" {
		t.Fatal("new file removed", err)
	}
}

func TestTailNovaInboxPartialRestart(t *testing.T) {
	dir, makeManager := inboxManager(t)
	m := makeManager()
	id := clientID("peer")
	name := "same.txt"
	partial := filepath.Join(dir, m.tailnovaPartialName(id, name))
	if err := os.WriteFile(partial, []byte("obsolete long partial"), 0600); err != nil {
		t.Fatal(err)
	}
	n, err := m.PutFile(id, name, strings.NewReader("two"), 0, 3)
	if err != nil || n != 3 {
		t.Fatal(n, err)
	}
	if b, err := os.ReadFile(filepath.Join(dir, name)); err != nil || string(b) != "two" {
		t.Fatal("stale trailing bytes", err, string(b))
	}
}

func TestTailNovaInboxLongNameAndPages(t *testing.T) {
	_, makeManager := inboxManager(t)
	m := makeManager()
	name := strings.Repeat("中", 85)
	for i := 0; i < 3; i++ {
		if _, err := m.PutFile("peer", name, strings.NewReader("hi"), 0, 2); err != nil {
			t.Fatal(err)
		}
	}
	p, err := m.tailnovaPage("", 0, 1)
	if err != nil || len(p.Items) != 1 || p.Next == "" {
		t.Fatal(p, err)
	}
	q, err := m.tailnovaPage(p.Next, p.Revision, 2)
	if err != nil || len(q.Items) != 2 || q.Next != "" {
		t.Fatal(q, err)
	}
	if err := m.tailnovaDelete(context.Background(), p.Items[0].ID); err != nil {
		t.Fatal(err)
	}
	if err := m.tailnovaDelete(context.Background(), p.Items[0].ID); !errors.Is(err, errTailNovaItemChanged) {
		t.Fatal(err)
	}
	if _, err := m.tailnovaPage(p.Next, p.Revision, 1); !errors.Is(err, errTailNovaInboxChanged) {
		t.Fatal(err)
	}
	for _, bad := range []string{"foo?.txt", "CON.txt", " bad", "name.", "x.Partial", "x.deleted"} {
		if _, err := m.PutFile("peer", bad, strings.NewReader("x"), 0, 1); !errors.Is(err, ErrInvalidFileName) {
			t.Fatal(bad, err)
		}
	}
}

func TestTailNovaContextReaderCancelled(t *testing.T) {
	ctx, cancel := context.WithCancel(context.Background())
	cancel()
	r := tailnovaContextReader{ctx, strings.NewReader("secret")}
	if n, err := r.Read(make([]byte, 8)); n != 0 || !errors.Is(err, context.Canceled) {
		t.Fatal(n, err)
	}
}
