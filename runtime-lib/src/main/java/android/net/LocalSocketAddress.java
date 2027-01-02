package android.net;

/** android.net.LocalSocketAddress（AOSP 抽象/保留/文件系统命名空间）。 */
public class LocalSocketAddress {
    private final String mName;
    private final Namespace mNamespace;

    public LocalSocketAddress(String name, Namespace namespace) {
        if (name == null) throw new NullPointerException("name");
        if (namespace == null) throw new NullPointerException("namespace");
        this.mName = name;
        this.mNamespace = namespace;
    }

    public LocalSocketAddress(String name) {
        this(name, Namespace.ABSTRACT);
    }

    public String getName() {
        return mName;
    }

    public Namespace getNamespace() {
        return mNamespace;
    }

    public enum Namespace {
        ABSTRACT,
        RESERVED,
        FILESYSTEM
    }
}
