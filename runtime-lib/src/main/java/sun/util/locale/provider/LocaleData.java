package sun.util.locale.provider;

import java.util.Locale;
import java.util.ResourceBundle;

public class LocaleData {
    public ResourceBundle getDateFormatData(Locale locale) {
        return LocaleResources.dateFormatBundle(locale);
    }
}
