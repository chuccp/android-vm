package java.nio.file;

import java.io.BufferedReader;
import java.io.BufferedWriter;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.io.OutputStreamWriter;
import java.io.RandomAccessFile;
import java.io.Reader;
import java.io.UncheckedIOException;
import java.io.Writer;
import java.nio.channels.FileChannel;
import java.nio.channels.SeekableByteChannel;
import java.nio.charset.Charset;
import java.nio.charset.StandardCharsets;
import java.nio.file.attribute.BasicFileAttributes;
import java.nio.file.attribute.FileAttribute;
import java.nio.file.attribute.FileAttributeView;
import java.nio.file.attribute.FileTime;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashSet;
import java.util.Iterator;
import java.util.List;
import java.util.Set;
import java.util.NoSuchElementException;
import java.util.Spliterator;
import java.util.Spliterators;
import java.util.stream.Stream;
import java.util.stream.StreamSupport;

/**
 * Guest side java.nio.file.Files backed by the VM file system seam (java.io.File
 * and streams). Provides the common AOSP/OpenJDK static helpers used by apps.
 */
public final class Files {
    private Files() {
    }

    private static File file(Path path) {
        if (path == null) throw new NullPointerException("path");
        return path.toAbsolutePath().toFile();
    }

    private static void requireNonNull(Object o, String msg) {
        if (o == null) throw new NullPointerException(msg);
    }

    public static boolean exists(Path path, LinkOption... options) {
        return file(path).exists();
    }

    public static boolean notExists(Path path, LinkOption... options) {
        return !file(path).exists();
    }

    public static boolean isDirectory(Path path, LinkOption... options) {
        return file(path).isDirectory();
    }

    public static boolean isRegularFile(Path path, LinkOption... options) {
        File f = file(path);
        return f.exists() && !f.isDirectory();
    }

    public static boolean isSymbolicLink(Path path) {
        return false;
    }

    public static boolean isReadable(Path path) {
        File f = file(path);
        return f.exists() && f.canRead();
    }

    public static boolean isWritable(Path path) {
        File f = file(path);
        return f.exists() && f.canWrite();
    }

    public static boolean isExecutable(Path path) {
        return file(path).canExecute();
    }

    public static boolean isHidden(Path path) throws IOException {
        return file(path).getName().startsWith(".");
    }

    public static long size(Path path) throws IOException {
        File f = file(path);
        if (!f.exists()) throw new NoSuchFileException(path.toString());
        return f.length();
    }

    public static boolean isSameFile(Path path, Path path2) throws IOException {
        return file(path).getCanonicalPath().equals(file(path2).getCanonicalPath());
    }

    public static boolean isSameFile(Path path, Path path2, LinkOption... options) throws IOException {
        return isSameFile(path, path2);
    }

    public static boolean mismatch(Path path, Path path2) throws IOException {
        return !isSameFile(path, path2);
    }

    public static Path createFile(Path path, FileAttribute<?>... attrs) throws IOException {
        File f = file(path);
        if (f.exists()) throw new FileAlreadyExistsException(path.toString());
        if (!f.createNewFile()) throw new IOException("createFile failed: " + path);
        return path;
    }

    public static Path createDirectory(Path dir, FileAttribute<?>... attrs) throws IOException {
        File f = file(dir);
        if (f.exists()) throw new FileAlreadyExistsException(dir.toString());
        if (!f.mkdir()) {
            if (!f.exists()) throw new IOException("createDirectory failed: " + dir);
        }
        return dir;
    }

    public static Path createDirectories(Path dir, FileAttribute<?>... attrs) throws IOException {
        File f = file(dir);
        if (f.isDirectory()) return dir;
        if (f.exists()) throw new FileAlreadyExistsException(dir.toString());
        if (!f.mkdirs() && !f.isDirectory()) throw new IOException("createDirectories failed: " + dir);
        return dir;
    }

    public static Path createTempFile(Path dir, String prefix, String suffix, FileAttribute<?>... attrs)
            throws IOException {
        File d = dir == null ? null : file(dir);
        File f = File.createTempFile(prefix, suffix, d);
        return f.toPath();
    }

    public static Path createTempFile(String prefix, String suffix, FileAttribute<?>... attrs)
            throws IOException {
        return createTempFile(null, prefix, suffix, attrs);
    }

    public static Path createTempDirectory(Path dir, String prefix, FileAttribute<?>... attrs)
            throws IOException {
        File d = dir == null ? null : file(dir);
        File f = File.createTempFile(prefix, ".tmp", d);
        if (!f.delete() || !f.mkdir()) throw new IOException("createTempDirectory failed");
        return f.toPath();
    }

    public static Path createTempDirectory(String prefix, FileAttribute<?>... attrs) throws IOException {
        return createTempDirectory(null, prefix, attrs);
    }

    public static void delete(Path path) throws IOException {
        File f = file(path);
        if (!f.exists()) throw new NoSuchFileException(path.toString());
        if (f.isDirectory()) {
            String[] children = f.list();
            if (children != null && children.length > 0) throw new DirectoryNotEmptyException(path.toString());
        }
        if (!f.delete()) throw new IOException("delete failed: " + path);
    }

    public static boolean deleteIfExists(Path path) throws IOException {
        File f = file(path);
        if (!f.exists()) return false;
        return f.delete();
    }

    public static SeekableByteChannel newByteChannel(Path path, OpenOption... options)
            throws IOException {
        Set<OpenOption> set = new HashSet<OpenOption>();
        if (options != null) {
            for (OpenOption o : options) if (o != null) set.add(o);
        }
        return newByteChannel(path, set);
    }

    public static SeekableByteChannel newByteChannel(Path path,
            Set<? extends OpenOption> options, FileAttribute<?>... attrs)
            throws IOException {
        if (options == null) options = new HashSet<OpenOption>();
        boolean read = false, write = false, append = false, create = false,
                createNew = false, truncate = false;
        for (OpenOption o : options) {
            if (o == StandardOpenOption.READ) read = true;
            else if (o == StandardOpenOption.WRITE) write = true;
            else if (o == StandardOpenOption.APPEND) { append = true; write = true; }
            else if (o == StandardOpenOption.CREATE) create = true;
            else if (o == StandardOpenOption.CREATE_NEW) { create = true; createNew = true; }
            else if (o == StandardOpenOption.TRUNCATE_EXISTING) truncate = true;
        }
        if (!read && !write && !append) read = true;
        File f = file(path);
        boolean exists = f.exists();
        if (createNew && exists) throw new FileAlreadyExistsException(path.toString());
        if (!exists) {
            if (!create) throw new NoSuchFileException(path.toString());
            File parent = f.getParentFile();
            if (parent != null && !parent.exists()) parent.mkdirs();
            if (!f.createNewFile() && !f.exists()) throw new IOException("create failed: " + path);
        } else if (truncate && (write || append)) {
            if (!f.delete() && f.exists()) throw new IOException("truncate failed: " + path);
            if (!f.createNewFile() && !f.exists()) throw new IOException("recreate failed: " + path);
        }
        String mode = (read && !write) ? "r" : "rw";
        RandomAccessFile raf = new RandomAccessFile(f, mode);
        if (append) raf.seek(raf.length());
        return new FileChannel(raf);
    }

    public static <A extends BasicFileAttributes> A readAttributes(
            Path path, Class<A> type, LinkOption... options) throws IOException {
        if (type == null) throw new NullPointerException("type");
        File f = file(path);
        if (!f.exists()) throw new NoSuchFileException(path.toString());
        if (type != BasicFileAttributes.class) {
            throw new UnsupportedOperationException("readAttributes:" + type.getName());
        }
        final long modified = f.lastModified();
        final boolean regular = f.isFile();
        final boolean directory = f.isDirectory();
        final long length = f.length();
        final String key = path.toString();
        BasicFileAttributes attrs = new BasicFileAttributes() {
            @Override public FileTime lastModifiedTime() { return FileTime.fromMillis(modified); }
            @Override public FileTime lastAccessTime() { return FileTime.fromMillis(modified); }
            @Override public FileTime creationTime() { return FileTime.fromMillis(modified); }
            @Override public boolean isRegularFile() { return regular; }
            @Override public boolean isDirectory() { return directory; }
            @Override public boolean isSymbolicLink() { return false; }
            @Override public boolean isOther() { return !regular && !directory; }
            @Override public long size() { return length; }
            @Override public Object fileKey() { return key; }
        };
        return type.cast(attrs);
    }

    public static long copy(InputStream in, Path target, CopyOption... options)
            throws IOException {
        if (in == null) throw new NullPointerException("in");
        File t = file(target);
        boolean replace = false;
        if (options != null) {
            for (CopyOption o : options) if (o == StandardCopyOption.REPLACE_EXISTING) replace = true;
        }
        if (t.exists() && !replace) throw new FileAlreadyExistsException(target.toString());
        OutputStream out = new FileOutputStream(t, false);
        long total = 0;
        try {
            byte[] buf = new byte[8192];
            int n;
            while ((n = in.read(buf)) != -1) {
                if (n > 0) { out.write(buf, 0, n); total += n; }
            }
        } finally {
            out.close();
        }
        return total;
    }

    public static Path copy(Path source, Path target, CopyOption... options) throws IOException {
        File s = file(source);
        File t = file(target);
        boolean replace = false;
        for (CopyOption o : options) if (o == StandardCopyOption.REPLACE_EXISTING) replace = true;
        if (t.exists() && !replace) throw new FileAlreadyExistsException(target.toString());
        if (s.isDirectory()) {
            if (!t.exists() && !t.mkdirs()) throw new IOException("copy mkdir failed");
            return target;
        }
        InputStream in = new FileInputStream(s);
        try {
            FileOutputStream out = new FileOutputStream(t, false);
            try {
                byte[] buf = new byte[8192];
                int n;
                while ((n = in.read(buf)) != -1) if (n > 0) out.write(buf, 0, n);
            } finally {
                out.close();
            }
        } finally {
            in.close();
        }
        return target;
    }

    public static Path move(Path source, Path target, CopyOption... options) throws IOException {
        File s = file(source);
        File t = file(target);
        boolean replace = false;
        for (CopyOption o : options) if (o == StandardCopyOption.REPLACE_EXISTING) replace = true;
        if (t.exists() && !replace) throw new FileAlreadyExistsException(target.toString());
        if (t.exists() && replace && !t.delete()) throw new IOException("move replace failed");
        if (s.renameTo(t)) return target;
        copy(source, target, options);
        delete(source);
        return target;
    }

    public static InputStream newInputStream(Path path, OpenOption... options) throws IOException {
        File f = file(path);
        if (!f.exists()) throw new NoSuchFileException(path.toString());
        return new FileInputStream(f);
    }

    public static java.io.OutputStream newOutputStream(Path path, OpenOption... options) throws IOException {
        boolean append = false;
        for (OpenOption o : options) if (o == StandardOpenOption.APPEND) append = true;
        File f = file(path);
        File parent = f.getParentFile();
        if (parent != null && !parent.exists()) parent.mkdirs();
        return new FileOutputStream(f, append);
    }

    public static BufferedReader newBufferedReader(Path path) throws IOException {
        return newBufferedReader(path, StandardCharsets.UTF_8);
    }

    public static BufferedReader newBufferedReader(Path path, Charset cs) throws IOException {
        return new BufferedReader(new InputStreamReader(newInputStream(path), cs));
    }

    public static BufferedWriter newBufferedWriter(Path path, Charset cs, OpenOption... options)
            throws IOException {
        return new BufferedWriter(new OutputStreamWriter(newOutputStream(path, options), cs));
    }

    public static BufferedWriter newBufferedWriter(Path path, OpenOption... options) throws IOException {
        return newBufferedWriter(path, StandardCharsets.UTF_8, options);
    }

    public static byte[] readAllBytes(Path path) throws IOException {
        InputStream in = newInputStream(path);
        try {
            ByteArrayOutputStream bos = new ByteArrayOutputStream();
            byte[] buf = new byte[8192];
            int n;
            while ((n = in.read(buf)) != -1) if (n > 0) bos.write(buf, 0, n);
            return bos.toByteArray();
        } finally {
            in.close();
        }
    }

    public static List<String> readAllLines(Path path) throws IOException {
        return readAllLines(path, StandardCharsets.UTF_8);
    }

    public static List<String> readAllLines(Path path, Charset cs) throws IOException {
        BufferedReader r = newBufferedReader(path, cs);
        try {
            List<String> out = new ArrayList<String>();
            String line;
            while ((line = r.readLine()) != null) out.add(line);
            return out;
        } finally {
            r.close();
        }
    }

    public static String readString(Path path) throws IOException {
        return new String(readAllBytes(path), StandardCharsets.UTF_8);
    }

    public static String readString(Path path, Charset cs) throws IOException {
        return new String(readAllBytes(path), cs);
    }

    public static Path write(Path path, byte[] bytes, OpenOption... options) throws IOException {
        java.io.OutputStream out = newOutputStream(path, options);
        try {
            out.write(bytes);
        } finally {
            out.close();
        }
        return path;
    }

    public static Path write(Path path, Iterable<? extends CharSequence> lines, Charset cs,
                             OpenOption... options) throws IOException {
        BufferedWriter w = newBufferedWriter(path, cs, options);
        try {
            for (CharSequence line : lines) {
                w.write(line.toString());
                w.newLine();
            }
        } finally {
            w.close();
        }
        return path;
    }

    public static Path write(Path path, Iterable<? extends CharSequence> lines, OpenOption... options)
            throws IOException {
        return write(path, lines, StandardCharsets.UTF_8, options);
    }

    public static Path writeString(Path path, CharSequence csq, OpenOption... options) throws IOException {
        return write(path, csq.toString().getBytes(StandardCharsets.UTF_8), options);
    }

    public static Path writeString(Path path, CharSequence csq, Charset cs, OpenOption... options)
            throws IOException {
        return write(path, csq.toString().getBytes(cs), options);
    }

    public static Stream<String> lines(Path path) throws IOException {
        return lines(path, StandardCharsets.UTF_8);
    }

    public static Stream<String> lines(Path path, Charset cs) throws IOException {
        return newBufferedReader(path, cs).lines();
    }

    private static List<Path> listFiles(final Path dir) throws IOException {
        File d = file(dir);
        if (!d.exists()) throw new NoSuchFileException(dir.toString());
        if (!d.isDirectory()) throw new NotDirectoryException(dir.toString());
        String[] names = d.list();
        List<Path> out = new ArrayList<Path>();
        if (names != null) {
            Arrays.sort(names);
            for (String n : names) out.add(dir.resolve(n));
        }
        return out;
    }

    public static Stream<Path> list(Path dir) throws IOException {
        List<Path> items = listFiles(dir);
        return StreamSupport.stream(Spliterators.spliterator(items.iterator(), items.size(), 0), false);
    }

    private static void collect(File dir, final Path base, int depth, List<Path> out) {
        File[] children = dir.listFiles();
        if (children == null) return;
        Arrays.sort(children);
        for (File c : children) {
            Path p = base.resolve(c.getName());
            out.add(p);
            if (depth > 1 && c.isDirectory()) collect(c, p, depth - 1, out);
        }
    }

    public static Stream<Path> walk(Path start, int maxDepth, FileVisitOption... options) throws IOException {
        File f = file(start);
        if (!f.exists()) throw new NoSuchFileException(start.toString());
        List<Path> out = new ArrayList<Path>();
        out.add(start);
        if (maxDepth != 0 && f.isDirectory()) collect(f, start, maxDepth < 0 ? Integer.MAX_VALUE : maxDepth, out);
        return StreamSupport.stream(Spliterators.spliterator(out.iterator(), out.size(), 0), false);
    }

    public static Stream<Path> walk(Path start, FileVisitOption... options) throws IOException {
        return walk(start, Integer.MAX_VALUE, options);
    }

    public static DirectoryStream<Path> newDirectoryStream(Path dir) throws IOException {
        final List<Path> items = listFiles(dir);
        return new DirectoryStream<Path>() {
            @Override
            public Iterator<Path> iterator() {
                return items.iterator();
            }
            @Override
            public void close() {
            }
        };
    }

    public static Path createLink(Path link, Path existing) throws IOException {
        throw new UnsupportedOperationException("createLink");
    }

    public static Path createSymbolicLink(Path link, Path target, FileAttribute<?>... attrs)
            throws IOException {
        throw new UnsupportedOperationException("createSymbolicLink");
    }

    public static Path readSymbolicLink(Path link) throws IOException {
        throw new UnsupportedOperationException("readSymbolicLink");
    }

    public static String probeContentType(Path path) throws IOException {
        String name = path.getFileName() == null ? "" : path.getFileName().toString();
        int dot = name.lastIndexOf('.');
        String ext = dot >= 0 ? name.substring(dot + 1).toLowerCase() : "";
        if (ext.equals("txt") || ext.equals("json") || ext.equals("log")) return "text/plain";
        if (ext.equals("html")) return "text/html";
        if (ext.equals("png")) return "image/png";
        if (ext.equals("jpg") || ext.equals("jpeg")) return "image/jpeg";
        return null;
    }

    public static <V extends FileAttributeView> V getFileAttributeView(Path path, Class<V> type,
                                                                       LinkOption... options) {
        return null;
    }

    public static java.nio.file.attribute.UserPrincipal getOwner(Path path, LinkOption... options)
            throws IOException {
        throw new UnsupportedOperationException("getOwner");
    }

    public static Object getAttribute(Path path, String attribute, LinkOption... options) throws IOException {
        throw new UnsupportedOperationException("getAttribute");
    }

    public static Path setAttribute(Path path, String attribute, Object value, LinkOption... options)
            throws IOException {
        throw new UnsupportedOperationException("setAttribute");
    }
}
