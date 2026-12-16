package android.content.res;

import android.util.AttributeSet;
import org.xmlpull.v1.XmlPullParser;

/**
 * Guest resource XML parser: Android's XmlResourceParser is an XmlPullParser
 * and AttributeSet over compiled AXML.
 */
public interface XmlResourceParser extends XmlPullParser, AttributeSet, AutoCloseable {
    String getAttributeNamespace(int index);

    @Override
    int next();

    @Override
    int nextToken();

    @Override
    int nextTag();

    @Override
    String nextText();

    @Override
    void require(int type, String namespace, String name);

    @Override
    int getEventType();

    @Override
    boolean isWhitespace();

    @Override
    boolean isEmptyElementTag();

    @Override
    void close();
}
