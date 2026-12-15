package android.content.res;

/**
 * Minimal guest XML pull parser used by resource-driven animation loaders.
 *
 * <p>The VM materializes compiled Android resource XML (AXML) into an
 * {@link android.content.res.XmlBlock.Parser}. Only the event and attribute
 * surface needed by framework loaders is exposed here.
 */
public interface XmlResourceParser {
    int START_DOCUMENT = 0;
    int END_DOCUMENT = 1;
    int START_TAG = 2;
    int END_TAG = 3;
    int TEXT = 4;

    int next();

    int getEventType();

    String getName();

    int getAttributeCount();

    String getAttributeName(int index);

    String getAttributeValue(int index);

    String getAttributeValue(String namespace, String name);

    int getAttributeIntValue(int index, int defaultValue);

    int getAttributeIntValue(String namespace, String name, int defaultValue);

    boolean getAttributeBooleanValue(int index, boolean defaultValue);

    boolean getAttributeBooleanValue(String namespace, String name,
                                     boolean defaultValue);

    float getAttributeFloatValue(int index, float defaultValue);

    float getAttributeFloatValue(String namespace, String name, float defaultValue);

    int getAttributeResourceValue(int index, int defaultValue);

    int getAttributeResourceValue(String namespace, String name, int defaultValue);

    String getText();

    int getDepth();

    String getPositionDescription();

    void close();
}
