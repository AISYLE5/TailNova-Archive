#!/usr/bin/env bash
# Exercise the packaged installer with fake Android commands in a private tree.
set -euo pipefail

if [[ $# -lt 1 || $# -gt 2 || ! -f "$1" ]]; then
    echo "usage: $0 FULL_ZIP | SLIM_ZIP CORE_DIR" >&2
    exit 2
fi
ZIPFILE="$(realpath "$1")"
candidate=""
if [[ $# == 2 ]]; then candidate="$(realpath "$2")"; fi
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
cd "$root"
# Installing changes POSIX modes; a Windows shared folder may not unlink read-only files.
TMPDIR=$(mktemp -d "${TMPDIR:-/tmp}/tailnova-install.XXXXXX")
MODPATH="$TMPDIR/module"
trap 'cd "$root"; rm -rf "$TMPDIR"' EXIT
trap 'exit 1' HUP INT TERM

fail() {
    echo "FAIL: $*" >&2
    exit 1
}

check_line() {
    grep -Fxq -- "$1" "$2" || fail "missing '$1' in $2"
}

# The packaged installer scripts must be identical to the source tree.
unzip -p "$ZIPFILE" customize.sh | cmp - android/module/customize.sh ||
    fail "packaged customize.sh differs from source"
unzip -p "$ZIPFILE" tailscale/scripts/release.sh | cmp - android/module/tailscale/scripts/release.sh ||
    fail "packaged release.sh differs from source"

# Redirect all device paths into the fixture and skip starting the service.
unzip -p "$ZIPFILE" customize.sh |
    sed 's|/data/adb/tailscale|./private|g; s|^( \. "$MODPATH/service.sh" )$|test -x "$MODPATH/service.sh"|' \
    > "$TMPDIR/install.sh"
check_line 'TS_DIR="./private"' "$TMPDIR/install.sh"
check_line 'test -x "$MODPATH/service.sh"' "$TMPDIR/install.sh"
if grep -q '/data/adb/' "$TMPDIR/install.sh"; then
    fail "device path left in generated installer"
fi

mkdir "$MODPATH"
cd "$TMPDIR"

# Minimal Android environment used by customize.sh.
BOOTMODE=true KSU=false ARCH=arm64
getprop() { echo zh-CN; }
ui_print() { printf '%s\n' "$1"; }
abort() { echo "$1" >&2; exit 1; }
pm() { printf '%s\n' "$*" >> pm.log; }
set_perm() {
    test -e "$1" || fail "set_perm target missing: $1"
    printf '%s %s\n' "$1" "$4" >> modes
    chmod "$4" "$1"
}
set_perm_recursive() { test -d "$1" || fail "set_perm_recursive target missing: $1"; }
ln() { printf '%s\n' "$*" >> links; }

# Keep all HTTP requests offline. For the slim module, serve the actual
# candidate bytes, then stub only execution of the verified ARM64 binary.
curl() {
    [[ -n "$candidate" ]] || return 1
    local url="${!#}"
    case "$url" in
        */feeds/android-core-update.json)
            python3 -c 'import json,sys; print(json.dumps(dict(json.load(open(sys.argv[1])),repo="AISYLE5/TailNova")))' "$candidate/latest.json" ;;
        */core/*.tgz.sha256) cat "$candidate/SHA256SUMS" ;;
        */core/*.tgz) cat "$candidate/${url##*/}" ;;
        *) return 1 ;;
    esac
}
stub() {
    mv "$1" "$1.elf"
    printf '%s\n' '#!/bin/sh' \
        'case "$1" in --tailnova-info) echo TailNova-ABI-1 1.2.3 ;; *) exit 1 ;; esac' > "$1"
}
tar() {
    command tar "$@" || return 1
    cmp "$stage/tailscaled" "$root/build/seed-bin/tailscaled-arm64" || return 1
    stub "$stage/tailscaled"
}
unzip() {
    command unzip "$@" || return 1
    if [[ ${3:-} == 'tailscale/bin/*-arm64' ]]; then
        if [[ -n "$candidate" ]]; then
            [[ ! -e "$5/tailscaled-arm64" ]] || return 1
        else
            stub "$5/tailscaled-arm64"
        fi
    fi
}

source "$TMPDIR/install.sh"

check_line 'install -r -g ./private/app/TailNova.apk' pm.log
check_line './private/clipboard/bridge.dex.new 0400' modes
check_line '-sf tailscaled ./private/bin/tailscale' links
check_line 'description=tailscaled 已停止' "$MODPATH/module.prop"
for alias in tailscaled.service tailscaled.update; do
    check_line "-sf ./private/bin/tn-guard $MODPATH/system/bin/$alias" links
done

test ! -e private/bin/jq || fail "legacy jq binary was installed"
test ! -d private/scripts || fail "legacy scripts directory was installed"
test ! -e "$MODPATH/app" || fail "APK should not be copied into the module"
test ! -e private/backups || fail "fresh install created a backup"
test -x "$MODPATH/uninstall.sh" || fail "uninstall.sh is not executable"
test -s private/clipboard/bridge.dex || fail "bridge.dex missing"
test -s private/bin/tn-guard || fail "tn-guard missing"
command unzip -p "$ZIPFILE" app/TailNova.apk | cmp - private/app/TailNova.apk ||
    fail "installed APK differs from the packaged APK"

echo 'PASS install'
