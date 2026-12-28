// SPDX-License-Identifier: BSD-3-Clause
package com.aisyle.tailnova;

import static com.aisyle.tailnova.TestSupport.check;

import java.util.List;

public class PeerTest {
	private static Api.Peer windows(String id, String ip, boolean online) {
		return new Api.Peer(id, "DESKTOP", ip, "windows", online, "", "", "idle");
	}

	public static void main(String[] args) {
		check(Api.SEND_LIMIT_MS == 24L * 3600_000 + 30_000, "core deadline plus startup grace");

		Api.Peer first = windows("a", "100.64.0.1", true);
		Api.Peer second = windows("b", "100.64.0.2", true);
		check(Api.resolve(List.of(first, second), "a") == first, "resolve by node ID");

		Api.Peer moved = windows("a", "100.64.0.3", true);
		check(Api.resolve(List.of(second, moved), "a") == moved, "resolve by node ID after address change");

		Api.Peer offline = windows("a", first.ip, false);
		for (String id : List.of("", "DESKTOP", "100.64.0.1", "a")) {
			try {
				Api.resolve(List.of(offline, second), id);
				throw new AssertionError("Unexpected fallback for " + id);
			} catch (IllegalStateException expected) {
				// Expected: an offline target must not silently fall back.
			}
		}

		System.out.println("PASS PeerTest");
	}
}
