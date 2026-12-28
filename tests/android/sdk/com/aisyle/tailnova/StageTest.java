// SPDX-License-Identifier: BSD-3-Clause
package com.aisyle.tailnova;

import static com.aisyle.tailnova.TestSupport.check;
import java.io.File;
import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.nio.file.Files;

public final class StageTest {
	public static void main(String[] args) throws Exception {
		for (String name : new String[]{"normal.txt", "中文.png", ".hidden", "COM10.txt"})
			check(Stage.zipLeaf(name).equals(name), name);
		for (String name : new String[]{"", ".", "..", "../file", "a/b", "a\\b", "a.", "a ",
				"CON", "Lpt1.txt", "COM1 .txt", "CONIN$", "bad\u0000file"}) {
			try { Stage.zipLeaf(name); throw new AssertionError("accepted " + name); }
			catch (IOException expected) { }
		}
		for (int length : new int[]{100, 60, 30, 0, -1}) {
			ByteArrayOutputStream out = new ByteArrayOutputStream();
			ByteArrayInputStream in = new ByteArrayInputStream(new byte[60]);
			try {
				Stage.copy(in, out, length, new byte[7], new SendCancellation(), null);
				check(length != 100 && out.size() == (length < 0 ? 60 : length), "declared range");
				check(in.available() == 60 - out.size(), "no extra read");
			} catch (java.io.EOFException expected) { check(length == 100, "short source"); }
		}
		SendCancellation cancel = new SendCancellation();
		cancel.request();
		try {
			Stage.copy(new ByteArrayInputStream(new byte[1]), new ByteArrayOutputStream(), 1, new byte[1], cancel, null);
			throw new AssertionError("cancel ignored");
		} catch (SendCancellation.Cancelled expected) { }
		try {
			Stage.copy(new java.io.InputStream() {
				public int read() throws IOException { throw new IOException("provider"); }
			}, new ByteArrayOutputStream(), 1, new byte[1], new SendCancellation(), null);
			throw new AssertionError("read error ignored");
		} catch (IOException expected) { check("provider".equals(expected.getMessage()), "provider error"); }
		check(!Stage.imageFits(0, 1, Long.MAX_VALUE) && !Stage.imageFits(4096, 4096, 32L << 20)
				&& Stage.imageFits(1024, 1024, 64L << 20), "image budget");
		File file = Files.createTempFile("tailnova-stage-", ".part").toFile();
		try {
			Stage.retain(file);
			check(Stage.busy(file), "retained while active");
			Stage.discard(file);
			check(!Stage.busy(file) && !file.exists(), "release and delete");
		} finally { Stage.discard(file); }
		System.out.println("PASS Stage");
	}
}
