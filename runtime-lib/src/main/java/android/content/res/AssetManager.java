package android.content.res;

import java.io.ByteArrayInputStream;
import java.io.IOException;
import java.io.InputStream;

/**
 * 资产管理器（AOSP android.content.res.AssetManager 骨架；§31.7 C 档 lib）。
 * 资产读取经 VM 资源缝（session zip）由 Resources 路径承担；本骨架保持
 * 引用面可解析（open/list 后置到资源缝批）。
 */
public final class AssetManager {
    /**
     * OkHttp PublicSuffixDatabase 的空后缀表载荷：**原始 gzip 字节**（该库在
     * readTheList 内自行套 GZIPInputStream 解压——open() 不能再解压一层）。
     * 解压后为两个大端 int 长度（均为 0），即「公共后缀表为空、例外表为空」。
     *
     * 为什么不能直接抛 IOException：该库的 readTheListUninterruptibly 捕获
     * IOException 后既不置 publicSuffixListBytes 也不 countDown 读完闩；此后
     * findMatchingRule 会抛 IllegalStateException("Unable to load
     * okhttpsuffixes.bin resource ...")，且并发网络线程会在 readCompleteLatch
     * 上永久等待。返回合法空表让链路按「无后缀规则」降级（binarySearchBytes
     * 对空数组安全返回 null，findMatchingRule 落到 PREVAILING_RULE）。
     */
    private static final byte[] EMPTY_SUFFIX_LIST_GZIP = {
        (byte) 0x1f, (byte) 0x8b, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x02, (byte) 0xff, 0x63, 0x60, (byte) 0x80, 0x00, 0x00,
        0x69, (byte) 0xdf, 0x22, 0x65, 0x08, 0x00, 0x00, 0x00
    };

    private final java.util.ArrayList<String> mAssetPaths = new java.util.ArrayList<>();
    private int mNextCookie = 1;

    public AssetManager() {
    }

    /**
     * AOSP AssetManager.addAssetPath(String)：把 APK/资源包加入本 AssetManager。
     * 返回非 0 cookie 表示成功；split APK 资源需要可被后续 open() 读到。
     */
    public int addAssetPath(String path) {
        if (path == null || path.length() == 0) return 0;
        mAssetPaths.add(path);
        return mNextCookie++;
    }

    public int addAssetPathInternal(String path) {
        return addAssetPath(path);
    }

    public int addAssetPathAsSharedLibrary(String path) {
        return addAssetPath(path);
    }

    public String[] list(String path) throws IOException {
        java.util.ArrayList<String> names = new java.util.ArrayList<>();
        collectAssetNames(VmAssets.list(path), names);
        for (int i = 0; i < mAssetPaths.size(); i++) {
            collectAssetNames(VmAssets.listInApk(mAssetPaths.get(i), path), names);
        }
        String[] result = new String[names.size()];
        for (int i = 0; i < result.length; i++) {
            result[i] = names.get(i);
        }
        return result;
    }

    private static void collectAssetNames(String[] source, java.util.ArrayList<String> out) {
        if (source == null) return;
        for (int i = 0; i < source.length; i++) {
            String name = source[i];
            if (name != null && !out.contains(name)) {
                out.add(name);
            }
        }
    }

    public InputStream open(String fileName) throws IOException {
        return open(fileName, 0);
    }

    public InputStream open(String fileName, int accessMode) throws IOException {
        if ("okhttpsuffixes.bin".equals(fileName)) {
            // 原始 gzip 字节；解压由调用方（readTheList 的 GZIPInputStream）完成。
            return new AssetInputStream(new ByteArrayInputStream(EMPTY_SUFFIX_LIST_GZIP));
        }
        // 真实资产：APK zip 的 assets/<name>（VM 资产缝；Tabbar_*.json /
        // appconfig / 证书等）。查无 = IOException（AOSP FileNotFoundException 同族）。
        byte[] data = VmAssets.open(fileName);
        if (data == null) {
            for (int i = 0; i < mAssetPaths.size(); i++) {
                data = VmAssets.openInApk(mAssetPaths.get(i), fileName);
                if (data != null) break;
            }
        }
        if (data != null) {
            return new AssetInputStream(new ByteArrayInputStream(data));
        }
        throw new IOException("AssetManager.open: asset not found: " + fileName);
    }

    public AssetFileDescriptor openFd(String fileName) throws java.io.FileNotFoundException {
        return openFd(fileName, 0);
    }

    public AssetFileDescriptor openFd(String fileName, int accessMode)
            throws java.io.FileNotFoundException {
        long[] info = VmAssets.openFd(fileName);
        if (info == null) {
            for (int i = 0; i < mAssetPaths.size(); i++) {
                // split APK 的 fd 面暂只支持 base（asset path 列表语义保留）。
                info = VmAssets.openFd(fileName);
                if (info != null) break;
            }
        }
        if (info == null || info.length < 3) {
            throw new java.io.FileNotFoundException("Asset not found: " + fileName);
        }
        try {
            android.os.ParcelFileDescriptor pfd =
                    android.os.ParcelFileDescriptor.fromFd((int) info[0]);
            return new AssetFileDescriptor(pfd, info[1], info[2]);
        } catch (java.io.IOException e) {
            java.io.FileNotFoundException fnf =
                    new java.io.FileNotFoundException("openFd failed: " + fileName);
            fnf.initCause(e);
            throw fnf;
        }
    }

    public XmlResourceParser openXmlResourceParser(String fileName) throws IOException {
        return openXmlResourceParser(0, fileName);
    }

    public XmlResourceParser openXmlResourceParser(int assetCookie, String fileName)
            throws IOException {
        if (fileName == null) {
            throw new IOException("openXmlResourceParser: null fileName");
        }
        String apk = null;
        if (assetCookie >= 1 && assetCookie <= mAssetPaths.size()) {
            apk = mAssetPaths.get(assetCookie - 1);
        }
        XmlResourceParser parser = VmAssets.openXmlResourceParser(apk, fileName);
        if (parser == null) {
            for (int i = 0; i < mAssetPaths.size(); i++) {
                parser = VmAssets.openXmlResourceParser(mAssetPaths.get(i), fileName);
                if (parser != null) break;
            }
        }
        if (parser == null) {
            throw new IOException("openXmlResourceParser: resource XML not found: " + fileName);
        }
        return parser;
    }

    public void close() {
    }

    /**
     * Stream returned for an asset opened from this manager.
     *
     * <p>The concrete type is part of Android's public framework API. Libraries
     * such as androidx.exifinterface use the type check to apply their asset
     * ownership rules, so returning a plain ByteArrayInputStream is not
     * equivalent even though the byte stream itself is the same.
     */
    public static final class AssetInputStream extends InputStream {
        private final InputStream delegate;

        AssetInputStream(InputStream delegate) {
            this.delegate = delegate;
        }

        @Override
        public int read() throws IOException {
            return delegate.read();
        }

        @Override
        public int read(byte[] b, int off, int len) throws IOException {
            return delegate.read(b, off, len);
        }

        @Override
        public long skip(long n) throws IOException {
            return delegate.skip(n);
        }

        @Override
        public int available() throws IOException {
            return delegate.available();
        }

        @Override
        public synchronized void mark(int readLimit) {
            delegate.mark(readLimit);
        }

        @Override
        public synchronized void reset() throws IOException {
            delegate.reset();
        }

        @Override
        public boolean markSupported() {
            return delegate.markSupported();
        }

        @Override
        public void close() throws IOException {
            delegate.close();
        }
    }
}
