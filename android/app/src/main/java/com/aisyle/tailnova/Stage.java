// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 paras-moharle

package com.aisyle.tailnova;

import android.content.ContentResolver;
import android.content.Context;
import android.net.Uri;
import android.os.CancellationSignal;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.database.Cursor;
import java.util.HashSet;
import java.util.Set;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;
import java.util.zip.Deflater;
import android.content.res.AssetFileDescriptor;
import android.system.Os;
import android.system.ErrnoException;

import java.io.File;
import java.io.IOException;
import java.io.BufferedReader;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.util.concurrent.atomic.AtomicReference;
import java.util.function.LongConsumer;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;

/** Copies a shared/picked content:// URI into a cache file we can send. */
final class Stage {

	private Stage() {}

	interface Progress {
		void preparing(String name, long copied, long total);
		void sending(String name, long sent, long total);
	}

	static final class Unconfirmed extends IOException {
		Unconfirmed() { super("send unconfirmed"); }
	}

	private static void quietlyClose(InputStream input) {
		try { input.close(); } catch (IOException ignored) {}
	}

	// Throttle local preparation updates; native transfer progress is already
	// coalesced by Taildrop.
	private static final class Counter implements LongConsumer {
		final LongConsumer report;
		long count, last;
		Counter(LongConsumer report) { this.report = report; }
		@Override public void accept(long n) {
			count += n;
			long now = System.nanoTime();
			if (now - last >= 180_000_000L) { last = now; report.accept(count); }
		}
		void finish() { report.accept(count); }
	}

	// Keep active cache entries out of startup cleanup, even across activities.
	private static final Set<File> active = java.util.concurrent.ConcurrentHashMap.newKeySet();
	private static final int COPY_BUFFER_SIZE = 64 * 1024;
	private static final java.util.regex.Pattern RESERVED_NAME = java.util.regex.Pattern.compile(
			"con|prn|aux|nul|conin\\$|conout\\$|com[0-9¹²³]|lpt[0-9¹²³]");

	static void retain(File file) { active.add(file); }
	static boolean busy(File file) { return active.contains(file); }
	static void release(File file) { active.remove(file); }
	static boolean charged(File file) { return SendQueue.SHARED.hasAux(file.getAbsoluteFile()); }
	static boolean restoreImage(Context ctx, Uri uri) {
		try {
			File file = cacheImage(ctx, uri);
			if (file == null || !file.isFile() || file.length() <= 0 || file.length() > IMAGE_LIMIT) return false;
			if (!charged(file) && !SendQueue.SHARED.reserveAux(file.getAbsoluteFile(), file.length())) return false;
			retain(file); return true;
		} catch (IOException e) { return false; }
	}
	static void discard(File file) { release(file); file.delete(); SendQueue.SHARED.releaseAux(file.getAbsoluteFile()); }
	private static final long IMAGE_LIMIT = 64L * 1024 * 1024;
	private static final long STAGE_LIMIT = 32L * 1024 * 1024 * 1024;

	private static OutputStream limited(File file, long limit) throws IOException {
		return new java.io.FilterOutputStream(new FileOutputStream(file)) {
			long count;
			private void reserve(int n) throws IOException {
				if (n < 0 || n > limit - count) throw new IOException("staging storage limit exceeded");
				count += n;
			}
			@Override public void write(int b) throws IOException { reserve(1); out.write(b); }
			@Override public void write(byte[] b, int start, int n) throws IOException { reserve(n); out.write(b, start, n); }
		};
	}
	private static long diskLimit(File dir) {
		return Math.max(0, Math.min(STAGE_LIMIT, dir.getUsableSpace() - 256L * 1024 * 1024));
	}

	// A clipboard image is distinct from an image file chosen in the picker.
	// Encode that image as a PNG, like the desktop clipboard path.
	static File image(Context ctx, Uri uri, SendCancellation cancel) throws Exception {
		return ProviderWork.runImage(cancel, pulse -> imageInternal(ctx, uri, cancel, pulse), Stage::discard);
	}

	private static File imageInternal(Context ctx, Uri uri, SendCancellation cancel, Runnable pulse) throws Exception {
		ContentResolver resolver = ctx.getContentResolver();
		BitmapFactory.Options bounds = new BitmapFactory.Options();
		bounds.inJustDecodeBounds = true;
		CancellationSignal signal = new CancellationSignal();
		try (SendCancellation.Registration operation = cancel.onCancel(signal::cancel)) {
			// One-open immutable local input: clipboard provider data may change
			// or be one-shot. Bound the compressed source before decoding twice.
			File dir = new File(ctx.getCacheDir(), "share");
			if (!dir.mkdirs() && !dir.isDirectory()) throw new IOException();
			File source = File.createTempFile(".clipboard-", ".source", dir);
			retain(source);
			Object sourceBudget = new Object();
			try {
				if (!SendQueue.SHARED.reserveAux(sourceBudget, IMAGE_LIMIT)) throw new IOException("image budget exhausted");
				try (AssetFileDescriptor fd = resolver.openAssetFileDescriptor(uri, "r", signal)) {
					if (fd == null) throw new IOException();
					try (InputStream in = fd.createInputStream(); SendCancellation.Registration close = cancel.onCancel(() -> quietlyClose(in));
							OutputStream out = limited(source, IMAGE_LIMIT)) {
						copy(in, out, fd.getLength(), new byte[COPY_BUFFER_SIZE], cancel, n -> pulse.run());
					}
				}
				SendQueue.SHARED.resizeAux(sourceBudget, source.length());
				BitmapFactory.decodeFile(source.getAbsolutePath(), bounds);
				Runtime runtime = Runtime.getRuntime();
				long available = runtime.maxMemory() - (runtime.totalMemory() - runtime.freeMemory());
				if (!imageFits(bounds.outWidth, bounds.outHeight, available)) throw new IOException("image too large");

				File file = File.createTempFile("Clipboard-", ".png", dir).getAbsoluteFile();
				retain(file);
				Bitmap bitmap = null;
				try {
					if (!SendQueue.SHARED.reserveAux(file, IMAGE_LIMIT)) throw new IOException("image budget exhausted");
					cancel.check(); pulse.run();
					BitmapFactory.Options decode = new BitmapFactory.Options();
					decode.inPreferredConfig = Bitmap.Config.ARGB_8888;
					bitmap = BitmapFactory.decodeFile(source.getAbsolutePath(), decode);
					if (bitmap == null || bitmap.getWidth() != bounds.outWidth || bitmap.getHeight() != bounds.outHeight)
						throw new IOException("invalid image");
					try (OutputStream out = limited(file, IMAGE_LIMIT)) {
						if (!bitmap.compress(Bitmap.CompressFormat.PNG, 100, out)) throw new IOException();
					}
					cancel.check();
					if (file.length() <= 0) throw new IOException("invalid image");
					bitmap.recycle(); bitmap = null;
					SendQueue.SHARED.resizeAux(file, file.length());
					return file;
				} catch (Exception | OutOfMemoryError failure) {
					discard(file);
					throw new IOException("cannot stage clipboard image", failure);
				} finally { if (bitmap != null) bitmap.recycle(); }
			} finally { discard(source); SendQueue.SHARED.releaseAux(sourceBudget); }
		}
	}

	static boolean imageFits(int width, int height, long available) {
		long pixels = (long) width * height;
		// Allow for wide-gamut RGBA and reserve half the remaining heap for encoding and UI.
		return width > 0 && height > 0 && pixels <= 32L * 1024 * 1024 && pixels <= available / 16;
	}

	// SAF trees do not have a single byte length. Create one local ZIP before
	// passing it to the existing sized file-transfer channel, even for one peer.
	private static Prepared folder(Context ctx, Uri tree, File dir, CancellationSignal signal,
			SendCancellation cancel, Progress progress) throws Exception {
		cancel.check();
		if (!dir.mkdirs() && !dir.isDirectory()) throw new java.io.IOException();
		String id = DocumentsContract.getTreeDocumentId(tree);
		Uri root = DocumentsContract.buildDocumentUriUsingTree(tree, id);
		String name = zipLeaf(displayName(ctx, root, signal));
		String archive = zipLeaf(name + ".zip");
		progress.preparing(archive, 0, -1);
		Counter counter = new Counter(n -> progress.preparing(archive, n, -1));
		File file = File.createTempFile("stage-", ".part", dir);
		retain(file);
		boolean complete = false;
		try {
			try (ZipBudget budget = new ZipBudget(); ZipOutputStream zip = new ZipOutputStream(limited(file, diskLimit(dir)))) {
				addDirectory(ctx.getContentResolver(), tree, id, name + "/", zip,
						new HashSet<>(), budget, 0, new byte[COPY_BUFFER_SIZE], signal, cancel, counter);
			}
			cancel.check();
			counter.finish();
			complete = true;
			return new Prepared(file, null, archive);
		} finally {
			if (!complete) discard(file);
		}
	}
	private static boolean unicodeSpace(int c) {
		return Character.isWhitespace(c) || Character.isSpaceChar(c) || c == 0x85;
	}

	static String zipLeaf(String name) throws java.io.IOException {
		if (name == null || name.isEmpty() || name.equals(".") || name.equals("..") ||
				name.endsWith(".") || unicodeSpace(name.codePointAt(0)) ||
				unicodeSpace(name.codePointBefore(name.length())) || name.toLowerCase(java.util.Locale.ROOT).endsWith(".partial")
				|| name.toLowerCase(java.util.Locale.ROOT).endsWith(".deleted") || name.getBytes(StandardCharsets.UTF_8).length > 255) throw new java.io.IOException("invalid folder entry name");
		for (int i = 0; i < name.length();) {
			int c = name.codePointAt(i);
			i += Character.charCount(c);
			int category = Character.getType(c);
			if (category == Character.CONTROL || category == Character.FORMAT || category == Character.SURROGATE
					|| category == Character.PRIVATE_USE || category == Character.UNASSIGNED
					|| category == Character.LINE_SEPARATOR || category == Character.PARAGRAPH_SEPARATOR
					|| "/\\:*?\"<>|".indexOf(c) >= 0)
				throw new IOException("invalid folder entry name");
		}
		int dot = name.indexOf('.');
		int end = dot < 0 ? name.length() : dot;
		while (end > 0 && name.charAt(end - 1) == ' ') end--;
		String stem = name.substring(0, end).toLowerCase(java.util.Locale.ROOT);
		if (RESERVED_NAME.matcher(stem).matches())
			throw new java.io.IOException("reserved folder entry name");
		return name;
	}

	// The shared desktop limit is measured in UTF-8 bytes of complete ZIP paths,
	// not UTF-16 code units or only the last component.
	static final class ZipBudget implements AutoCloseable {
		static final int MAX_ENTRIES = 100_000;
		static final long MAX_PATH_BYTES = 32L * 1024 * 1024;
		private final Set<String> paths = new HashSet<>();
		private final java.security.MessageDigest digest = newDigest();
		private static java.security.MessageDigest newDigest() {
			try { return java.security.MessageDigest.getInstance("SHA-256"); }
			catch (java.security.NoSuchAlgorithmException e) { throw new AssertionError(e); }
		}
		private long bytes;
		ZipBudget() throws IOException {
			if (!SendQueue.SHARED.reserveAux(this, 0)) throw new IOException("ZIP budget exhausted");
		}
		@Override public void close() { SendQueue.SHARED.releaseAux(this); }
		void add(String path) throws IOException {
			int length = path.getBytes(StandardCharsets.UTF_8).length;
			String key = (path.endsWith("/") ? path.substring(0, path.length() - 1) : path)
					.toLowerCase(java.util.Locale.ROOT);
			key = java.util.Base64.getEncoder().encodeToString(digest.digest(key.getBytes(StandardCharsets.UTF_8)));
			if (paths.size() >= MAX_ENTRIES || length > 65535 || length > MAX_PATH_BYTES - bytes || !paths.add(key))
				throw new IOException("folder entry limit or duplicate path");
			bytes += length;
			if (!SendQueue.SHARED.resizeAux(this, bytes * 2 + (long)paths.size() * 256))
				throw new IOException("ZIP budget exhausted");
		}
	}
	private static final Set<String> PACKED = new HashSet<>(java.util.Arrays.asList(
			"zip", "gz", "bz2", "xz", "zst", "7z", "rar", "apk", "deb", "jar",
			"docx", "xlsx", "pptx", "png", "jpg", "jpeg", "webp", "avif", "heic", "gif", "mp3",
			"aac", "flac", "ogg", "opus", "m4a", "mp4", "m4v", "mkv", "webm", "mov"));
	private static boolean precompressed(String path) {
		int dot = path.lastIndexOf('.');
		if (dot < 0) return false;
		String extension = path.substring(dot + 1).toLowerCase(java.util.Locale.ROOT);
		return PACKED.contains(extension);
	}
	private static void zipEntry(ZipOutputStream zip, String path, ZipBudget budget) throws Exception {
		budget.add(path);
		// Level 0 writes DEFLATE stored blocks without a second read just to
		// precompute CRC/size for ZipEntry.STORED. Others use low-cost level 1.
		zip.setLevel(precompressed(path) ? Deflater.NO_COMPRESSION : Deflater.BEST_SPEED);
		zip.putNextEntry(new ZipEntry(path));
	}

	private static android.system.StructStat stat(AssetFileDescriptor fd) throws IOException {
		try {
			android.system.StructStat s = Os.fstat(fd.getFileDescriptor());
			return android.system.OsConstants.S_ISREG(s.st_mode) ? s : null;
		} catch (ErrnoException e) { throw new IOException(e); }
	}

	private static void unchanged(AssetFileDescriptor fd, android.system.StructStat before) throws IOException {
		if (before == null) return;
		android.system.StructStat now = stat(fd);
		if (now == null || before.st_dev != now.st_dev || before.st_ino != now.st_ino ||
				before.st_size != now.st_size || !before.st_mtim.equals(now.st_mtim) || !before.st_ctim.equals(now.st_ctim))
			throw new IOException("provider file changed");
	}

	private static void addDirectory(ContentResolver resolver, Uri tree, String id, String path,
			ZipOutputStream zip, Set<String> directories, ZipBudget paths, int depth, byte[] buffer,
			CancellationSignal signal, SendCancellation cancel, Counter counter) throws Exception {
		cancel.check();
		// Document providers control ID length; store fixed-size fingerprints
		// instead of retaining potentially enormous IDs in the visited set.
		byte[] hash = java.security.MessageDigest.getInstance("SHA-256").digest(id.getBytes(StandardCharsets.UTF_8));
		String identity = java.util.Base64.getEncoder().encodeToString(hash);
		if (depth > 128 || !directories.add(identity)) throw new java.io.IOException("folder cycle or depth");
		zipEntry(zip, path, paths);
		zip.closeEntry();
		Uri children = DocumentsContract.buildChildDocumentsUriUsingTree(tree, id);
		String[] projection = {Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_MIME_TYPE};
		try (Cursor rows = resolver.query(children, projection, null, null, null, signal)) {
			if (rows == null) throw new java.io.IOException("cannot read folder");
			while (rows.moveToNext()) {
				cancel.check(); counter.accept(0);
				String child = rows.getString(0), name = zipLeaf(rows.getString(1)), type = rows.getString(2);
				if (child == null || child.isEmpty()) throw new java.io.IOException("invalid document ID");
				if (Document.MIME_TYPE_DIR.equals(type)) {
					addDirectory(resolver, tree, child, path + name + "/", zip, directories, paths, depth + 1, buffer, signal, cancel, counter);
				} else {
					zipEntry(zip, path + name, paths);
					Uri doc = DocumentsContract.buildDocumentUriUsingTree(tree, child);
					try (android.content.res.AssetFileDescriptor fd = resolver.openAssetFileDescriptor(doc, "r", signal)) {
						if (fd == null) throw new IOException("cannot read file");
						android.system.StructStat before = stat(fd);
						try (InputStream input = fd.createInputStream();
								SendCancellation.Registration reading = cancel.onCancel(() -> quietlyClose(input))) {
							copy(input, zip, fd.getLength(), buffer, cancel, counter);
							unchanged(fd, before);
						}
					}
					zip.closeEntry();
				}
			}
		}
	}

	// A provider may supply an immutable sealed memfd. A read-only handle to a
	// regular file alone does not imply immutability: another writer could
	// modify it during fan-out. Stage those sources exactly once instead.
	static final class ImmutableSource implements AutoCloseable {
		final AssetFileDescriptor fd;
		final String name;
		final long offset, length;
		ImmutableSource(AssetFileDescriptor fd, String name, long offset, long length) {
			this.fd = fd; this.name = name; this.offset = offset; this.length = length;
		}
		void send(String target, SendCancellation cancel, Progress progress) throws Exception {
			InputStream input = new InputStream() {
				private long position;
				@Override public int read() throws IOException {
					byte[] one = new byte[1]; return read(one, 0, 1) < 0 ? -1 : one[0] & 255;
				}
				@Override public int read(byte[] buffer, int start, int count) throws IOException {
					if (count == 0) return 0;
					if (position >= length) return -1;
					try {
						int n = Os.pread(fd.getFileDescriptor(), buffer, start, (int)Math.min(count, length - position), offset + position);
						position += n;
						return n == 0 ? -1 : n;
					} catch (ErrnoException e) { throw new IOException(e); }
				}
			};
			stream(target, name, length, input, cancel, progress);
		}
		@Override public void close() { try { fd.close(); } catch (IOException ignored) {} }
	}

	private static ImmutableSource immutable(AssetFileDescriptor fd, String name, long length) {
		try {
			long offset = fd.getStartOffset();
			// Linux F_GET_SEALS, and F_SEAL_SHRINK|F_SEAL_GROW|F_SEAL_WRITE.
			// A sealed descriptor's size and bytes can never change; pread is
			// independent from any shared open-file-description position.
			int seals = Os.fcntlInt(fd.getFileDescriptor(), 1034, 0);
			long size = Os.fstat(fd.getFileDescriptor()).st_size;
			if ((seals & 0x0e) == 0x0e && length >= 0 && offset >= 0 && offset <= size && length <= size - offset)
				return new ImmutableSource(fd, name, offset, length);
		} catch (Exception unsupported) { /* Mutable file, pipe or unsupported kernel. */ }
		return null;
	}

	static final class Prepared implements AutoCloseable {
		private final File file;
		private final ImmutableSource immutable;
		final String name;
		Prepared(File file, ImmutableSource immutable, String name) { this.file = file; this.immutable = immutable; this.name = name; }
		void send(String target, SendCancellation cancel, Progress progress) throws Exception {
			if (immutable != null) immutable.send(target, cancel, progress);
			else Stage.send(target, file, name, cancel, progress);
		}
		@Override public void close() {
			if (file != null) discard(file);
			if (immutable != null) immutable.close();
		}
	}

	// A null result means the daemon acknowledged the direct stream. Never
	// replay after the first body byte, including when a reply is lost.
	// Probe the *same* provider handle for immutability, so a one-shot stream
	// still stages correctly rather than requiring a second open.
	static Prepared prepare(Context ctx, Uri uri, File dir, String target,
			SendCancellation cancel, Progress progress) throws Exception {
		cancel.check();
		if ("file".equals(uri.getScheme())) {
			File shared = cacheImage(ctx, uri);
			if (shared == null) throw new SecurityException();
			retain(shared);
			return new Prepared(shared, null, zipLeaf(shared.getName()));
		}
		return ProviderWork.run(cancel, pulse -> {
			Object budget = new Object();
			if (!SendQueue.SHARED.reserveAux(budget, 1024 * 1024))
				throw new IOException("preparation budget exhausted");
			try {
				Progress guarded = new Progress() {
					@Override public void preparing(String n, long done, long total) {
						pulse.run(); progress.preparing(n, done, total);
					}
					@Override public void sending(String n, long done, long total) {
						pulse.run(); progress.sending(n, done, total);
					}
				};
				return prepareProvider(ctx, uri, dir, target, cancel, guarded);
			} finally { SendQueue.SHARED.releaseAux(budget); }
		}, Prepared::close);
	}

	private static Prepared prepareProvider(Context ctx, Uri uri, File dir, String target,
			SendCancellation cancel, Progress progress) throws Exception {
		CancellationSignal signal = new CancellationSignal();
		try (SendCancellation.Registration operation = cancel.onCancel(signal::cancel)) {
			if (DocumentsContract.isTreeUri(uri) && uri.getPathSegments().size() == 2)
				return folder(ctx, uri, dir, signal, cancel, progress);
			String name = displayName(ctx, uri, signal);
			progress.preparing(name, 0, -1);
			cancel.check();
			ContentResolver resolver = ctx.getContentResolver();
			File file = null;
			boolean complete = false, retained = false;
			AssetFileDescriptor fd = resolver.openAssetFileDescriptor(uri, "r", signal);
			if (fd == null) throw new IOException();
			try {
				long length = fd.getLength();
				android.system.StructStat before = stat(fd);
				{
					ImmutableSource source = immutable(fd, name, length);
					if (source != null) {
						cancel.check();
						retained = true;
						return new Prepared(null, source, name);
					}
				}
				try (InputStream input = fd.createInputStream()) {
					if (target != null && length >= 0 && before == null) {
						stream(target, name, length, input, cancel, progress);
						return null;
					}
					try (SendCancellation.Registration reading = cancel.onCancel(() -> quietlyClose(input))) {
						progress.preparing(name, 0, length);
						Counter counter = new Counter(n -> progress.preparing(name, n, length));
						if (!dir.mkdirs() && !dir.isDirectory()) throw new IOException();
						file = File.createTempFile("stage-", ".part", dir);
						retain(file);
						try (OutputStream out = limited(file, diskLimit(dir))) {
							copy(input, out, length, new byte[COPY_BUFFER_SIZE], cancel, counter);
							unchanged(fd, before);
						}
						counter.finish();
					}
				}
				cancel.check();
				complete = true;
				return new Prepared(file, null, name);
			} finally {
				if (!retained) try { fd.close(); } catch (IOException ignored) {}
				if (!complete && file != null) discard(file);
			}
		} catch (Exception e) {
			if (cancel.requested() && !(e instanceof SendCancellation.Cancelled) && !(e instanceof Unconfirmed)) throw new SendCancellation.Cancelled(false);
			throw e;
		}
	}

	private static File cacheImage(Context ctx, Uri uri) throws IOException {
		if (!"file".equals(uri.getScheme())) return null;
		if (uri.getPath() == null) return null;
		File shared = new File(uri.getPath()).getCanonicalFile();
		return shared.getName().startsWith("Clipboard-") && shared.getName().endsWith(".png") && shared.isFile()
				&& new File(ctx.getCacheDir(), "share").getCanonicalFile().equals(shared.getParentFile()) ? shared : null;
	}

	static void discardInput(Context ctx, Uri uri) {
		try {
			File file = cacheImage(ctx, uri);
			if (file != null && busy(file)) discard(file);
		} catch (IOException ignored) {}
	}

	static void copy(InputStream in, OutputStream out, long left, byte[] buf,
			SendCancellation cancel, LongConsumer copied) throws Exception {
		while (left != 0) {
			cancel.check();
			int n = in.read(buf, 0, left < 0 ? buf.length : (int) Math.min(left, buf.length));
			if (n == 0) throw new IOException("provider returned no data");
			if (n < 0) {
				if (left > 0) throw new java.io.EOFException();
				break;
			}
			cancel.check();
			out.write(buf, 0, n);
			if (copied != null) copied.accept(n);
			if (left > 0) left -= n;
		}
	}

	static void send(String target, File file, String name, SendCancellation cancel, Progress progress) throws Exception {
		cancel.check();
		try (InputStream input = new java.io.FileInputStream(file)) {
			stream(target, name, file.length(), input, cancel, progress);
		}
	}

	private static void stream(String target, String name, long length, InputStream input,
			SendCancellation cancel, Progress progress) throws Exception {
		if (!ClipRequest.validTarget(target)) throw new IOException("invalid file header");
		zipLeaf(name);
		cancel.check();
		String id = java.util.UUID.randomUUID().toString().replace("-", "");
		Process channel = Root.channel(Root.Channel.file);
		java.util.concurrent.ScheduledFuture<?> timeout = Root.after(Api.SEND_LIMIT_MS, () -> Root.destroyLater(channel));
		boolean headerSent = false;
		try (SendCancellation.Registration operation = cancel.onCancel(() -> {
			try { Root.cancelTransfer(Root.channel(Root.Channel.cancel), "file", id); }
			catch (Exception ignored) {}
			finally { channel.destroy(); quietlyClose(input); }
		}); OutputStream out = channel.getOutputStream();
				BufferedReader reply = new BufferedReader(new InputStreamReader(channel.getInputStream(), StandardCharsets.US_ASCII))) {
			cancel.check();
			progress.sending(name, 0, length);
			String header = id + " " + target + " " + length + " " + name + "\n";
			headerSent = true;
			out.write(header.getBytes(StandardCharsets.UTF_8));
			out.flush();
			String ready = reply.readLine();
			if ("cancelled".equals(ready)) throw new SendCancellation.Cancelled(false);
			if ("rejected".equals(ready)) throw new IOException("file rejected");
			if (!"ready".equals(ready)) throw new Unconfirmed();
			AtomicReference<String> terminal = new AtomicReference<>();
			Thread receiver = new Thread(() -> {
				long latest = -1;
				try {
					String line;
					while ((line = reply.readLine()) != null) {
						if (line.startsWith("progress ")) {
							long sent = Long.parseLong(line.substring(9));
							if (sent >= 0 && sent <= length && sent > latest) {
								latest = sent;
								progress.sending(name, sent, length);
							}
							continue;
						}
						terminal.set(line);
						break;
					}
				} catch (Exception ignored) {
				} finally {
					if (!"ok".equals(terminal.get())) {
						channel.destroy();
						quietlyClose(input);
					}
				}
			}, "tailnova-file-progress");
			receiver.setDaemon(true);
			receiver.start();
			try {
				copy(input, out, length, new byte[COPY_BUFFER_SIZE], cancel, null);
				out.flush();
			} catch (Exception error) {
				if (!cancel.requested()) channel.destroy();
			}
			receiver.join();
			if ("ok".equals(terminal.get())) return;
			if (cancel.requested() || "cancelled".equals(terminal.get()))
				throw new SendCancellation.Cancelled(true);
			throw new Unconfirmed();
		} catch (Exception e) {
			if (cancel.requested() && !(e instanceof SendCancellation.Cancelled))
				throw new SendCancellation.Cancelled(headerSent);
			throw e;
		} finally {
			timeout.cancel(false);
			channel.destroy();
		}
	}

	private static String queryDisplayName(ContentResolver resolver, Uri uri, String[] projection, CancellationSignal signal) {
		try (android.database.Cursor c = resolver.query(uri, projection, null, null, null, signal)) {
			if (c != null && c.moveToFirst()) {
				int i = c.getColumnIndex(android.provider.OpenableColumns.DISPLAY_NAME);
				if (i >= 0) return c.getString(i);
			}
		}
		return null;
	}

	private static String displayName(Context ctx, Uri uri, CancellationSignal signal) throws IOException {
		String name = null;
		ContentResolver resolver = ctx.getContentResolver();
		try {
			name = queryDisplayName(resolver, uri, new String[]{android.provider.OpenableColumns.DISPLAY_NAME}, signal);
		} catch (Exception projectionUnsupported) {
			// Some OEM document providers reject a projection. Preserve the
			// actual file name with their default metadata query in that case.
			try { name = queryDisplayName(resolver, uri, null, signal); }
			catch (Exception ignored) { /* fall through to path */ }
		}
		if (name == null || name.isEmpty()) {
			name = uri.getLastPathSegment();
		}
		if (name == null || name.isEmpty()) {
			name = "shared-" + System.currentTimeMillis();
		}
		return zipLeaf(name);
	}

}
