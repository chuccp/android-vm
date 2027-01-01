package sun.util.locale.provider;

import java.util.Locale;

public final class LocaleServiceProviderPool {
    private LocaleServiceProviderPool() {}
    public static LocaleServiceProviderPool getPool(Class<?> providerClass) {
        return new LocaleServiceProviderPool();
    }
    public Locale[] getAvailableLocales() {
        return Locale.getAvailableLocales();
    }
}
