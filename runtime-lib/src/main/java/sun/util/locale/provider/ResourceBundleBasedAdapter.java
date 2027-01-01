package sun.util.locale.provider;

public interface ResourceBundleBasedAdapter {
    LocaleResources getLocaleResources(java.util.Locale locale);
    LocaleData getLocaleData();
}
