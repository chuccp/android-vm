package android.content.res;

import android.util.AttributeSet;

import org.xmlpull.v1.XmlPullParser;

/** Android resource XML parser contract backed by the lib AXML event table. */
public interface XmlResourceParser extends XmlPullParser, AttributeSet, AutoCloseable {
    String getAttributeNamespace(int index);

    @Override
    void close();
}
