package sun.text.spi;

import java.util.Locale;
import java.util.spi.LocaleServiceProvider;

public abstract class JavaTimeDateTimePatternProvider extends LocaleServiceProvider {
    protected JavaTimeDateTimePatternProvider() {}
    public abstract String getJavaTimeDateTimePattern(int timeStyle, int dateStyle,
                                                      String calendarType, Locale locale);
}
