package java.security;

/** Minimal security-provider registry for APIs that only need bootstrap success. */
public final class Security {
    private Security() {
    }

    public static int insertProviderAt(Provider provider, int position) {
        return -1;
    }

    public static void addProvider(Provider provider) {
    }
}
