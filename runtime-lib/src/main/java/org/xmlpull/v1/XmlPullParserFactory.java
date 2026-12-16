package org.xmlpull.v1;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.Map;

/** Minimal guest XmlPullParserFactory backed by the bundled KXml parser/serializer. */
public class XmlPullParserFactory {

    public static final String PROPERTY_NAME = "org.xmlpull.v1.XmlPullParserFactory";
    protected ArrayList parserClasses;
    protected ArrayList serializerClasses;
    protected String classNamesLocation = null;
    protected HashMap<String, Boolean> features = new HashMap<String, Boolean>();

    protected XmlPullParserFactory() {
        parserClasses = new ArrayList();
        serializerClasses = new ArrayList();
        parserClasses.add("com.android.org.kxml2.io.KXmlParser");
        serializerClasses.add("com.android.org.kxml2.io.KXmlSerializer");
    }

    public void setFeature(String name, boolean state) throws XmlPullParserException {
        features.put(name, Boolean.valueOf(state));
    }

    public boolean getFeature(String name) {
        Boolean value = features.get(name);
        return value != null && value.booleanValue();
    }

    public void setNamespaceAware(boolean awareness) {
        features.put(XmlPullParser.FEATURE_PROCESS_NAMESPACES, Boolean.valueOf(awareness));
    }

    public boolean isNamespaceAware() {
        return getFeature(XmlPullParser.FEATURE_PROCESS_NAMESPACES);
    }

    public void setValidating(boolean validating) {
        features.put(XmlPullParser.FEATURE_VALIDATION, Boolean.valueOf(validating));
    }

    public boolean isValidating() {
        return getFeature(XmlPullParser.FEATURE_VALIDATION);
    }

    public XmlPullParser newPullParser() throws XmlPullParserException {
        XmlPullParser pp = new com.android.org.kxml2.io.KXmlParser();
        for (Map.Entry<String, Boolean> entry : features.entrySet()) {
            if (entry.getValue() != null && entry.getValue().booleanValue()) {
                pp.setFeature(entry.getKey(), true);
            }
        }
        return pp;
    }

    public XmlSerializer newSerializer() throws XmlPullParserException {
        return new com.android.org.kxml2.io.KXmlSerializer();
    }

    public static XmlPullParserFactory newInstance() throws XmlPullParserException {
        return new XmlPullParserFactory();
    }

    public static XmlPullParserFactory newInstance(String classNames, Class clazz)
            throws XmlPullParserException {
        return new XmlPullParserFactory();
    }
}
