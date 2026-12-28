// SPDX-License-Identifier: BSD-3-Clause
package bridge

import (
	"archive/tar"
	"bytes"
	"compress/gzip"
	"crypto/sha256"
	"fmt"
	"io"
	"os"
	"strings"
	"testing"
)

func TestReleaseValidation(t *testing.T) {
	const valid = `{"repo":"AISYLE5/TailNova","version":"1.2.3","tag":"core","assets":{"arm64":"tailscale_1.2.3_arm64.tgz"},"publishedAtEpoch":123}`
	f, err := parseRelease([]byte(valid))
	if err != nil || f.Version != "1.2.3" || f.PublishedAtEpoch != 123 {
		t.Fatalf("parseRelease(valid) = %+v, %v", f, err)
	}
	for _, field := range []string{"AISYLE5", "core", "arm64.tgz", "123", "1.2.3"} {
		if _, e := parseRelease([]byte(strings.Replace(valid, field, "", 1))); e == nil {
			t.Fatalf("accepted feed without %q", field)
		}
	}
	for _, stamp := range []string{"0", "100000000000"} {
		if _, e := parseRelease([]byte(strings.Replace(valid, `"publishedAtEpoch":123`, `"publishedAtEpoch":`+stamp, 1))); e == nil {
			t.Fatalf("accepted publishedAtEpoch=%s", stamp)
		}
	}
	if _, err := parseRelease([]byte(`{"repo":"AISYLE5/TailNova","status":"unpublished"}`)); err == nil || err.Error() != "unpublished" {
		t.Fatalf("unpublished feed: %v", err)
	}
	sum := sha256.Sum256([]byte("data"))
	line := fmt.Sprintf("%x  %s\n", sum, f.Assets.Arm64)
	if err := verifyArchive(sum[:], line, f.Assets.Arm64); err != nil {
		t.Fatalf("valid manifest rejected: %v", err)
	}
	for _, bad := range []string{"", line + line, "a" + line, line[:64] + "  other"} {
		if verifyArchive(sum[:], bad, f.Assets.Arm64) == nil {
			t.Fatalf("accepted invalid manifest %q", bad)
		}
	}
}

func TestCoreArchive(t *testing.T) {
	for _, names := range [][]string{{"tailscaled"}, {"../tailscaled"}, {"tailscaled", "extra"}} {
		var b, out bytes.Buffer
		z := gzip.NewWriter(&b)
		w := tar.NewWriter(z)
		for _, name := range names {
			if err := w.WriteHeader(&tar.Header{Name: name, Size: 4, Mode: 0755}); err != nil {
				t.Fatal(err)
			}
			if _, err := w.Write([]byte("core")); err != nil {
				t.Fatal(err)
			}
		}
		if err := w.Close(); err != nil {
			t.Fatal(err)
		}
		if err := z.Close(); err != nil {
			t.Fatal(err)
		}
		err := unpackCore(&b, &out)
		valid := len(names) == 1 && names[0] == "tailscaled"
		if valid != (err == nil) || valid && out.String() != "core" {
			t.Fatalf("entries %v: err=%v, output=%q", names, err, out.String())
		}
	}
}

func TestDeliveryCollision(t *testing.T) {
	dst, e := os.OpenRoot(t.TempDir())
	if e != nil {
		t.Fatal(e)
	}
	defer dst.Close()
	for _, content := range []string{"original", "new"} {
		if e := exportFile(dst, ".", "sample.tar.gz", strings.NewReader(content), int64(len(content))); e != nil {
			t.Fatalf("export %q: %v", content, e)
		}
	}
	for name, want := range map[string]string{"sample.tar.gz": "original", "sample (1).tar.gz": "new"} {
		data, e := dst.ReadFile(name)
		if e != nil || string(data) != want {
			t.Fatalf("%s = %q, %v; want %q", name, data, e, want)
		}
	}
	if exportFile(dst, ".", "../unsafe", strings.NewReader("a"), 1) == nil {
		t.Fatal("escaped")
	}
	if exportFile(dst, ".", "short", strings.NewReader("a"), 2) == nil {
		t.Fatal("accepted short file")
	}
	if _, e := dst.Stat("short"); !os.IsNotExist(e) {
		t.Fatal("partial file", e)
	}
}

func TestUnpublishedCopy(t *testing.T) {
	dst, err := os.OpenRoot(t.TempDir())
	if err != nil {
		t.Fatal(err)
	}
	defer dst.Close()
	checkHidden := func() {
		if _, err := dst.Stat("report"); !os.IsNotExist(err) {
			t.Fatal("premature publication", err)
		}
	}
	hooks := deliveryHooks{
		staged: func(_ string, _ *os.File) error { checkHidden(); return nil },
		before: func() error { checkHidden(); return os.ErrPermission },
	}
	if err := exportWith(dst, ".", "report", strings.NewReader("ok"), 2, hooks); err != os.ErrPermission {
		t.Fatal(err)
	}
	checkHidden()
	if err := exportFile(dst, ".", "report", strings.NewReader("extra"), 2); err == nil {
		t.Fatal("oversize")
	}
	checkHidden()
	entries, err := os.ReadDir(dst.Name())
	if err != nil || len(entries) != 0 {
		t.Fatal(entries, err)
	}
}

func TestReleaseWindow(t *testing.T) {
	for _, age := range []int64{-1, 21599, 21600, 21601} {
		for _, newer := range []bool{true, false} {
			earliest, ready := releaseWindow(100, 100+age, newer)
			if earliest != 21700 || ready != (newer && age >= 21600) {
				t.Fatal(age, newer, earliest, ready)
			}
		}
	}
}

type brokenDelivery struct{ check func() }

func (r brokenDelivery) Read([]byte) (int, error) {
	r.check()
	return 0, io.ErrClosedPipe
}

func TestInterruptedDelivery(t *testing.T) {
	dst, err := os.OpenRoot(t.TempDir())
	if err != nil {
		t.Fatal(err)
	}
	defer dst.Close()
	check := func() {
		if _, err := dst.Stat("report"); !os.IsNotExist(err) {
			t.Fatal("partial file visible", err)
		}
	}
	src := io.MultiReader(strings.NewReader("partial"), brokenDelivery{check})
	if err := exportFile(dst, ".", "report", src, 10); err != io.ErrClosedPipe {
		t.Fatal(err)
	}
	check()
	hooks := deliveryHooks{
		before:  func() error { return dst.WriteFile("report", []byte("competitor"), 0600) },
		publish: (*os.Root).Link,
	}
	if err := exportWith(dst, ".", "report", strings.NewReader("complete"), 8, hooks); err != nil {
		t.Fatal(err)
	}
	for name, want := range map[string]string{"report": "competitor", "report (1)": "complete"} {
		if data, err := dst.ReadFile(name); err != nil || string(data) != want {
			t.Fatal(name, string(data), err)
		}
	}
}
