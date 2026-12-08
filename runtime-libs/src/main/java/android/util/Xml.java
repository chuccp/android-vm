package android.util;

import org.kxml2.io.KXmlParser;
import org.kxml2.io.KXmlSerializer;
import org.xmlpull.v1.XmlPullParser;
import org.xmlpull.v1.XmlPullParserException;
import org.xmlpull.v1.XmlSerializer;

import java.io.UnsupportedEncodingException;

/** Factory methods for the KXML pull parser and serializer. */
public class Xml {
    public enum Encoding {
        UTF_8,
        UTF_16,
        ISO_8859_1,
        US_ASCII
    }

    public static XmlPullParser newPullParser() {
        XmlPullParser parser = new KXmlParser();
        try {
            parser.setFeature(XmlPullParser.FEATURE_PROCESS_NAMESPACES, true);
        } catch (XmlPullParserException impossible) {
            throw new AssertionError(impossible);
        }
        return parser;
    }

    public static XmlSerializer newSerializer() {
        return new KXmlSerializer();
    }

    public static Encoding findEncodingByName(String encoding)
            throws UnsupportedEncodingException {
        if (encoding == null || "UTF-8".equalsIgnoreCase(encoding)) {
            return Encoding.UTF_8;
        }
        if ("UTF-16".equalsIgnoreCase(encoding)) return Encoding.UTF_16;
        if ("ISO-8859-1".equalsIgnoreCase(encoding)) {
            return Encoding.ISO_8859_1;
        }
        if ("US-ASCII".equalsIgnoreCase(encoding)) return Encoding.US_ASCII;
        throw new UnsupportedEncodingException(encoding);
    }
}
