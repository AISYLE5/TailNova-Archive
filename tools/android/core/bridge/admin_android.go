// SPDX-License-Identifier: BSD-3-Clause
package bridge

import (
	"context"
	"encoding/json"
	"fmt"
	"io"
	"os"
	"strings"
	"time"

	"tailscale.com/version"
)

type document = map[string]any

func field(path, key string) string {
	data, _ := read(path)
	for line := range strings.SplitSeq(data, "\n") {
		if value, ok := strings.CutPrefix(line, key+"="); ok {
			return strings.TrimSpace(value)
		}
	}
	return ""
}

// Same dispatcher for the live socket and commands while the daemon is stopped.
func (s *service) admin(w io.Writer, args []string) {
	enc := json.NewEncoder(w)
	fail := func(reason string) { enc.Encode(document{"ok": false, "error": reason}) }
	if len(args) < 3 {
		fail("invalid command")
		return
	}
	state, adb := args[0], args[1]
	args = args[2:]
	op := args[0]
	switch op {
	case "receive-retry":
		if s == nil || len(args) != 3 || args[2] == "" {
			fail("invalid command")
			return
		}
		dir := localReceipts
		switch args[1] {
		case "account":
			id := s.deliveryAccount()
			if id == "" {
				fail("no account")
				return
			}
			dir = accountReceipts(id)
		case "local":
		default:
			fail("invalid command")
			return
		}
		s.delivery.Lock()
		if s.delivery.active {
			s.delivery.Unlock()
			fail("delivery busy")
			return
		}
		err := clearReceipt(receiptPath(dir, args[2]))
		s.delivery.Unlock()
		if err != nil {
			fail("receipt unavailable")
			return
		}
		go s.deliver(args[1] == "account")
		enc.Encode(document{"ok": true})
	case "receive-dir":
		if len(args) != 2 {
			fail("invalid storage path")
			return
		}
		dir, err := storageRelative(args[1])
		if err != nil {
			fail("invalid storage path")
			return
		}
		root, err := os.OpenRoot("/storage")
		if err != nil {
			fail("storage unavailable")
			return
		}
		defer root.Close()
		if root.MkdirAll(dir, 0755) != nil {
			fail("cannot create directory")
			return
		}
		dst, e := root.Stat(dir)
		if e != nil || !dst.IsDir() {
			fail("cannot create directory")
			return
		}
		if writeSetting(home+"/taildrop.dir", args[1]) != nil {
			fail("cannot save directory")
			return
		}
		enc.Encode(document{"ok": true})
		return
	case "bypass":
		switch len(args) {
		case 1:
			args[0] = "show"
		case 3:
			args[0] = "set"
		default:
			fail("invalid policy")
			return
		}
		result, err := run(home, "/data/misc/net/rt_tables", args)
		result.OK = err == nil
		if err != nil {
			result.Config = ""
			result.Error = err.Error()
		}
		enc.Encode(result)
		return
	case "update-check", "update", "rollback", "scheduled", "update-status":
		if s != nil && op != "update-check" {
			fail("requires maintenance process")
			return
		}
		result, err := maintenance(op, args[1:])
		if err != nil {
			fail(err.Error())
			return
		}
		enc.Encode(result)
		return
	case "set", "login", "logout":
		if s == nil {
			fail("core unavailable")
			return
		}
		if op == "set" {
			if len(args) != 3 {
				fail("invalid preference")
				return
			}
			op = args[1] + "=" + args[2]
		}
		ctx, cancel := context.WithTimeout(context.Background(), 20*time.Second)
		defer cancel()
		if !s.account(ctx, w, op) {
			return
		}
	case "report":
		if s != nil {
			s.report(w, args)
			return
		}
	case "status":
	default:
		fail("unknown command")
		return
	}
	supervisor := "running"
	if state == "absent" {
		supervisor = "stopped"
	}
	meta := []string{supervisor, os.Getenv("TS_PORT"), adb, field(moduleDir+"/module.prop", "version")}
	if s != nil && s.dashboard(w, meta) {
		return
	}
	daemon, backend := "stopped", "Stopped"
	if state == "running" {
		daemon, backend = "running", "NoState"
	} else if wanted() {
		daemon, backend = "starting", "Starting"
	}
	doc := document{"ok": true, "abi": abi, "bridge": false, "daemon": daemon, "backend": backend, "module": meta[3], "udpPort": meta[1], "adbPort": adb, "supervisor": supervisor, "version": version.Short(), "self": document{}, "tailnet": document{}, "peers": []string{}, "prefs": document{}, "exitNode": nil}
	cachedRelease(doc)
	enc.Encode(doc)
}

func (s *service) report(w io.Writer, args []string) {
	st := s.lb.Status()
	mode := "summary"
	if len(args) > 1 {
		mode = args[1]
	}
	fmt.Fprintln(w, "Backend", st.BackendState)
	if mode == "summary" || mode == "all" {
		if n := st.Self; n != nil {
			fmt.Fprintln(w, "Self", n.HostName, n.OS, n.TailscaleIPs, "Relay", n.Relay, "Endpoints", n.Addrs)
		}
		if t := st.CurrentTailnet; t != nil {
			fmt.Fprintln(w, "DNS", t.MagicDNSEnabled, t.MagicDNSSuffix)
		}
		if e := st.ExitNodeStatus; e != nil {
			fmt.Fprintln(w, "Exit", e.ID, e.Online, e.TailscaleIPs)
		}
	}
	online, exits := 0, 0
	for _, id := range st.Peers() {
		n := st.Peer[id]
		if n.Online {
			online++
		}
		if n.ExitNodeOption {
			exits++
		}
		if mode == "all" || mode == "peer" || mode == "exit-node" && n.ExitNodeOption || n.ExitNode {
			fmt.Fprintf(w, "%s\t%s\t%v\t%s\tonline=%t exit=%t rx=%d tx=%d\n", n.HostName, n.OS, n.TailscaleIPs, n.Relay, n.Online, n.ExitNodeOption, n.RxBytes, n.TxBytes)
		}
	}
	fmt.Fprintf(w, "Peers %d online / %d offline, %d exit nodes\n", online, len(st.Peer)-online, exits)
}
