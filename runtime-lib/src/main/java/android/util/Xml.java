package android.util;

import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.Reader;
import java.io.UnsupportedEncodingException;

import org.xml.sax.ContentHandler;
import org.xml.sax.InputSource;
import org.xml.sax.SAXException;
import org.xml.sax.helpers.AttributesImpl;
import org.xmlpull.v1.XmlPullParser;
import org.xmlpull.v1.XmlPullParserException;
import org.xmlpull.v1.XmlSerializer;

/** Guest android.util.Xml (pure Java KXml based). */
public class Xml {
    public static final String FEATURE_RELAXED =
            "http://xmlpull.org/v1/doc/features.html#relaxed";

    public enum Encoding {
        US_ASCII("US-ASCII"),
        UTF_8("UTF-8"),
        UTF_16("UTF-16"),
        ISO_8859_1("ISO-8859-1");

        final String javaName;

        Encoding(String name) {
            this.javaName = name;
        }
    }

    Xml() {
    }

    public static XmlPullParser newPullParser() {
        try {
            return new com.android.org.kxml2.io.KXmlParser();
        } catch (Throwable t) {
            return null;
        }
    }

    public static XmlSerializer newSerializer() {
        try {
            return new com.android.org.kxml2.io.KXmlSerializer();
        } catch (Throwable t) {
            return null;
        }
    }

    public static AttributeSet asAttributeSet(XmlPullParser parser) {
        if (parser == null) return null;
        if (parser instanceof AttributeSet) return (AttributeSet) parser;
        return new PullAttributes(parser);
    }

    public static Encoding findEncodingByName(String encodingName)
            throws UnsupportedEncodingException {
        if (encodingName == null) throw new UnsupportedEncodingException();
        if ("US-ASCII".equalsIgnoreCase(encodingName) || "ASCII".equalsIgnoreCase(encodingName)) {
            return Encoding.US_ASCII;
        }
        if ("UTF-8".equalsIgnoreCase(encodingName) || "UTF8".equalsIgnoreCase(encodingName)) {
            return Encoding.UTF_8;
        }
        if ("UTF-16".equalsIgnoreCase(encodingName) || "UTF16".equalsIgnoreCase(encodingName)) {
            return Encoding.UTF_16;
        }
        if ("ISO-8859-1".equalsIgnoreCase(encodingName)) return Encoding.ISO_8859_1;
        throw new UnsupportedEncodingException(encodingName);
    }

    public static void parse(String xml, ContentHandler contentHandler) throws SAXException {
        try {
            XmlPullParser parser = newPullParser();
            parser.setInput(new java.io.StringReader(xml));
            dispatch(parser, contentHandler);
        } catch (XmlPullParserException e) {
            throw new SAXException(e);
        } catch (IOException e) {
            throw new SAXException(e);
        }
    }

    public static void parse(Reader in, ContentHandler contentHandler)
            throws IOException, SAXException {
        try {
            XmlPullParser parser = newPullParser();
            parser.setInput(in);
            dispatch(parser, contentHandler);
        } catch (XmlPullParserException e) {
            throw new SAXException(e);
        }
    }

    public static void parse(InputStream in, Encoding encoding, ContentHandler contentHandler)
            throws IOException, SAXException {
        Reader reader = encoding == null
                ? new InputStreamReader(in)
                : new InputStreamReader(in, encoding.javaName);
        parse(reader, contentHandler);
    }

    private static void dispatch(XmlPullParser parser, ContentHandler handler)
            throws XmlPullParserException, IOException, SAXException {
        if (handler == null) return;
        handler.setDocumentLocator(null);
        handler.startDocument();
        int event = parser.getEventType();
        while (event != XmlPullParser.END_DOCUMENT) {
            if (event == XmlPullParser.START_TAG) {
                AttributesImpl attrs = new AttributesImpl();
                int count = parser.getAttributeCount();
                for (int i = 0; i < count; i++) {
                    attrs.addAttribute(
                            nullToEmpty(parser.getAttributeNamespace(i)),
                            parser.getAttributeName(i),
                            parser.getAttributeName(i),
                            "CDATA",
                            parser.getAttributeValue(i));
                }
                handler.startElement(nullToEmpty(parser.getNamespace()),
                        parser.getName(), parser.getName(), attrs);
            } else if (event == XmlPullParser.END_TAG) {
                handler.endElement(nullToEmpty(parser.getNamespace()),
                        parser.getName(), parser.getName());
            } else if (event == XmlPullParser.TEXT || event == XmlPullParser.CDSECT
                    || event == XmlPullParser.ENTITY_REF) {
                String text = parser.getText();
                if (text != null && text.length() > 0) {
                    handler.characters(text.toCharArray(), 0, text.length());
                }
            } else if (event == XmlPullParser.PROCESSING_INSTRUCTION) {
                handler.processingInstruction(parser.getText(), null);
            }
            event = parser.next();
        }
        handler.endDocument();
    }

    private static String nullToEmpty(String s) {
        return s == null ? "" : s;
    }

    /** AttributeSet wrapper over a generic XmlPullParser (AOSP XmlPullAttributes). */
    private static final class PullAttributes implements AttributeSet {
        private final XmlPullParser mParser;

        PullAttributes(XmlPullParser parser) {
            mParser = parser;
        }

        public int getAttributeCount() {
            return mParser.getAttributeCount();
        }

        public String getAttributeNamespace(int index) {
            try {
                return mParser.getAttributeNamespace(index);
            } catch (Exception e) {
                return null;
            }
        }

        public String getAttributeName(int index) {
            return mParser.getAttributeName(index);
        }

        public String getAttributeValue(int index) {
            return mParser.getAttributeValue(index);
        }

        public String getAttributeValue(String namespace, String name) {
            return mParser.getAttributeValue(namespace, name);
        }

        public String getPositionDescription() {
            return mParser.getPositionDescription();
        }

        public int getAttributeNameResource(int index) {
            return 0;
        }

        public int getAttributeListValue(String namespace, String attribute,
                String[] options, int defaultValue) {
            String value = mParser.getAttributeValue(namespace, attribute);
            return findOption(value, options, defaultValue);
        }

        public boolean getAttributeBooleanValue(String namespace, String attribute,
                boolean defaultValue) {
            String value = mParser.getAttributeValue(namespace, attribute);
            return parseBoolean(value, defaultValue);
        }

        public int getAttributeResourceValue(String namespace, String attribute,
                int defaultValue) {
            return parseInt(mParser.getAttributeValue(namespace, attribute), defaultValue);
        }

        public int getAttributeIntValue(String namespace, String attribute,
                int defaultValue) {
            return parseInt(mParser.getAttributeValue(namespace, attribute), defaultValue);
        }

        public int getAttributeUnsignedIntValue(String namespace, String attribute,
                int defaultValue) {
            return parseInt(mParser.getAttributeValue(namespace, attribute), defaultValue);
        }

        public float getAttributeFloatValue(String namespace, String attribute,
                float defaultValue) {
            return parseFloat(mParser.getAttributeValue(namespace, attribute), defaultValue);
        }

        public int getAttributeListValue(int index, String[] options, int defaultValue) {
            return findOption(mParser.getAttributeValue(index), options, defaultValue);
        }

        public boolean getAttributeBooleanValue(int index, boolean defaultValue) {
            return parseBoolean(mParser.getAttributeValue(index), defaultValue);
        }

        public int getAttributeResourceValue(int index, int defaultValue) {
            return parseInt(mParser.getAttributeValue(index), defaultValue);
        }

        public int getAttributeIntValue(int index, int defaultValue) {
            return parseInt(mParser.getAttributeValue(index), defaultValue);
        }

        public int getAttributeUnsignedIntValue(int index, int defaultValue) {
            return parseInt(mParser.getAttributeValue(index), defaultValue);
        }

        public float getAttributeFloatValue(int index, float defaultValue) {
            return parseFloat(mParser.getAttributeValue(index), defaultValue);
        }

        public String getIdAttribute() {
            return null;
        }

        public String getClassAttribute() {
            return null;
        }

        public int getIdAttributeResourceValue(int defaultValue) {
            return defaultValue;
        }

        public int getStyleAttribute() {
            return 0;
        }

        private static int findOption(String value, String[] options, int defaultValue) {
            if (value == null || options == null) return defaultValue;
            for (int i = 0; i < options.length; i++) {
                if (value.equals(options[i])) return i;
            }
            return defaultValue;
        }

        private static boolean parseBoolean(String value, boolean def) {
            if (value == null) return def;
            String v = value.trim();
            if ("true".equalsIgnoreCase(v) || "1".equals(v)) return true;
            if ("false".equalsIgnoreCase(v) || "0".equals(v)) return false;
            return def;
        }

        private static int parseInt(String value, int def) {
            if (value == null) return def;
            try {
                String v = value.trim();
                if (v.startsWith("0x") || v.startsWith("0X")) {
                    return (int) Long.parseLong(v.substring(2), 16);
                }
                return Integer.parseInt(v);
            } catch (Throwable t) {
                return def;
            }
        }

        private static float parseFloat(String value, float def) {
            if (value == null) return def;
            try {
                return Float.parseFloat(value.trim());
            } catch (Throwable t) {
                return def;
            }
        }
    }
}
