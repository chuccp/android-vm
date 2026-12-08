package android.content.res;

import org.xmlpull.v1.XmlPullParserException;

import java.io.IOException;
import java.io.InputStream;
import java.io.Reader;

/** Resource XML block and its immutable-input event cursor. */
public final class XmlBlock implements AutoCloseable {
    private XmlBlock() {}

    @Override
    public void close() {}

    public static final class Parser implements XmlResourceParser {
        private int[] mTypes;
        private String[] mNames;
        private String[] mAttrKeys;
        private String[] mAttrVals;
        private int[] mSpan;
        private int mPos;

        public Parser() {}

        @Override
        public int next() {
            if (mTypes == null || mPos >= mTypes.length) return END_DOCUMENT;
            return mTypes[mPos++];
        }

        @Override
        public int nextToken() {
            return next();
        }

        @Override
        public int getEventType() {
            if (mTypes == null || mPos <= 0) return START_DOCUMENT;
            int index = mPos - 1;
            return index < mTypes.length ? mTypes[index] : END_DOCUMENT;
        }

        @Override
        public String getName() {
            int index = currentIndex();
            return index >= 0 && mNames != null && index < mNames.length
                    ? nonNull(mNames[index]) : "";
        }

        @Override
        public String getText() {
            return null;
        }

        @Override
        public char[] getTextCharacters(int[] holderForStartAndLength) {
            if (holderForStartAndLength != null) {
                holderForStartAndLength[0] = -1;
                holderForStartAndLength[1] = -1;
            }
            return null;
        }

        @Override
        public int getDepth() {
            int depth = 0;
            int end = Math.min(mPos, mTypes == null ? 0 : mTypes.length);
            for (int index = 0; index < end; index++) {
                if (mTypes[index] == START_TAG) depth++;
                else if (mTypes[index] == END_TAG) depth--;
            }
            return Math.max(0, depth);
        }

        @Override
        public String getPositionDescription() {
            return "<XmlBlock.Parser pos=" + mPos + ">";
        }

        @Override
        public int getLineNumber() {
            return -1;
        }

        @Override
        public int getColumnNumber() {
            return -1;
        }

        @Override
        public String getInputEncoding() {
            return "UTF-8";
        }

        @Override
        public String getNamespace() {
            return null;
        }

        @Override
        public String getPrefix() {
            return null;
        }

        @Override
        public String getNamespace(String prefix) {
            return null;
        }

        @Override
        public int getNamespaceCount(int depth) {
            return 0;
        }

        @Override
        public String getNamespacePrefix(int position) {
            return null;
        }

        @Override
        public String getNamespaceUri(int position) {
            return null;
        }

        @Override
        public int getAttributeCount() {
            int start = attributeStart();
            return start < 0 || mSpan == null ? 0 : mSpan[start + 1];
        }

        @Override
        public String getAttributeName(int index) {
            String value = attributeKey(index);
            if (value == null) return null;
            int colon = value.indexOf(':');
            return colon >= 0 ? value.substring(colon + 1) : value;
        }

        @Override
        public String getAttributeValue(int index) {
            int start = attributeStart();
            if (start < 0 || mAttrVals == null) return null;
            int position = mSpan[start] + index;
            if (index < 0 || index >= mSpan[start + 1]
                    || position < 0 || position >= mAttrVals.length) {
                return null;
            }
            return mAttrVals[position];
        }

        @Override
        public String getAttributeValue(String namespace, String name) {
            int start = attributeStart();
            if (start < 0 || name == null || mAttrKeys == null
                    || mAttrVals == null) return null;
            int first = mSpan[start];
            int count = mSpan[start + 1];
            for (int index = 0; index < count; index++) {
                int position = first + index;
                if (position >= mAttrKeys.length) break;
                if (name.equals(mAttrKeys[position])) {
                    return position < mAttrVals.length
                            ? mAttrVals[position] : null;
                }
            }
            return null;
        }

        @Override
        public String getAttributeNamespace(int index) {
            return null;
        }

        @Override
        public String getAttributePrefix(int index) {
            String value = attributeKey(index);
            if (value == null) return null;
            int colon = value.indexOf(':');
            return colon > 0 ? value.substring(0, colon) : null;
        }

        @Override
        public String getAttributeType(int index) {
            return "CDATA";
        }

        @Override
        public boolean isAttributeDefault(int index) {
            return false;
        }

        @Override
        public int getAttributeNameResource(int index) {
            return 0;
        }

        @Override
        public int getAttributeListValue(String namespace, String attribute,
                                         String[] options, int defaultValue) {
            return listValue(getAttributeValue(namespace, attribute), options,
                    defaultValue);
        }

        @Override
        public boolean getAttributeBooleanValue(String namespace,
                                                String attribute,
                                                boolean defaultValue) {
            return booleanValue(getAttributeValue(namespace, attribute),
                    defaultValue);
        }

        @Override
        public int getAttributeResourceValue(String namespace,
                                             String attribute,
                                             int defaultValue) {
            return intValue(getAttributeValue(namespace, attribute),
                    defaultValue);
        }

        @Override
        public int getAttributeIntValue(String namespace, String attribute,
                                        int defaultValue) {
            return intValue(getAttributeValue(namespace, attribute),
                    defaultValue);
        }

        @Override
        public int getAttributeUnsignedIntValue(String namespace,
                                                String attribute,
                                                int defaultValue) {
            return intValue(getAttributeValue(namespace, attribute),
                    defaultValue);
        }

        @Override
        public float getAttributeFloatValue(String namespace, String attribute,
                                            float defaultValue) {
            return floatValue(getAttributeValue(namespace, attribute),
                    defaultValue);
        }

        @Override
        public int getAttributeListValue(int index, String[] options,
                                         int defaultValue) {
            return listValue(getAttributeValue(index), options, defaultValue);
        }

        @Override
        public boolean getAttributeBooleanValue(int index,
                                                boolean defaultValue) {
            return booleanValue(getAttributeValue(index), defaultValue);
        }

        @Override
        public int getAttributeResourceValue(int index, int defaultValue) {
            return intValue(getAttributeValue(index), defaultValue);
        }

        @Override
        public int getAttributeIntValue(int index, int defaultValue) {
            return intValue(getAttributeValue(index), defaultValue);
        }

        @Override
        public int getAttributeUnsignedIntValue(int index, int defaultValue) {
            return intValue(getAttributeValue(index), defaultValue);
        }

        @Override
        public float getAttributeFloatValue(int index, float defaultValue) {
            return floatValue(getAttributeValue(index), defaultValue);
        }

        @Override
        public String getClassAttribute() {
            return getAttributeValue(null, "class");
        }

        @Override
        public int getStyleAttribute() {
            return intValue(getAttributeValue(null, "style"), 0);
        }

        @Override
        public void setFeature(String name, boolean state)
                throws XmlPullParserException {
            if (state) throw new XmlPullParserException(
                    "unsupported resource XML feature: " + name);
        }

        @Override
        public boolean getFeature(String name) {
            return false;
        }

        @Override
        public void setProperty(String name, Object value)
                throws XmlPullParserException {
            throw new XmlPullParserException(
                    "unsupported resource XML property: " + name);
        }

        @Override
        public Object getProperty(String name) {
            return null;
        }

        @Override
        public void setInput(Reader reader) throws XmlPullParserException {
            throw new XmlPullParserException(
                    "XmlBlock.Parser input is supplied by Resources");
        }

        @Override
        public void setInput(InputStream input, String encoding)
                throws XmlPullParserException {
            throw new XmlPullParserException(
                    "XmlBlock.Parser input is supplied by Resources");
        }

        @Override
        public void defineEntityReplacementText(String entityName,
                                                String replacementText)
                throws XmlPullParserException {
            throw new XmlPullParserException("entity replacement is not supported");
        }

        @Override
        public boolean isWhitespace() {
            String text = getText();
            return text != null && text.trim().length() == 0;
        }

        @Override
        public boolean isEmptyElementTag() {
            return false;
        }

        @Override
        public void require(int type, String namespace, String name)
                throws XmlPullParserException {
            if (getEventType() != type
                    || namespace != null && !namespace.equals(getNamespace())
                    || name != null && !name.equals(getName())) {
                throw new XmlPullParserException(
                        "expected " + type + " but found " + getEventType());
            }
        }

        @Override
        public String nextText() throws IOException {
            return "";
        }

        @Override
        public int nextTag() throws XmlPullParserException, IOException {
            int event = next();
            while (event == TEXT || event == IGNORABLE_WHITESPACE) {
                event = next();
            }
            if (event != START_TAG && event != END_TAG) {
                throw new XmlPullParserException(
                        "expected start or end tag, found " + event);
            }
            return event;
        }

        @Override
        public void close() {
            mTypes = null;
            mNames = null;
            mAttrKeys = null;
            mAttrVals = null;
            mSpan = null;
            mPos = 0;
        }

        private int currentIndex() {
            return mPos <= 0 ? -1 : mPos - 1;
        }

        private int attributeStart() {
            int index = currentIndex();
            if (index < 0 || mSpan == null || index * 2 + 1 >= mSpan.length) {
                return -1;
            }
            return index * 2;
        }

        private String attributeKey(int index) {
            int start = attributeStart();
            if (start < 0 || mAttrKeys == null) return null;
            int position = mSpan[start] + index;
            if (index < 0 || index >= mSpan[start + 1]
                    || position < 0 || position >= mAttrKeys.length) {
                return null;
            }
            return mAttrKeys[position];
        }

        private static String nonNull(String value) {
            return value == null ? "" : value;
        }

        private static int intValue(String value, int fallback) {
            if (value == null) return fallback;
            try {
                return Integer.decode(value);
            } catch (NumberFormatException ignored) {
                return fallback;
            }
        }

        private static boolean booleanValue(String value,
                                            boolean fallback) {
            if (value == null) return fallback;
            return "true".equalsIgnoreCase(value) || "1".equals(value);
        }

        private static float floatValue(String value, float fallback) {
            if (value == null) return fallback;
            try {
                return Float.parseFloat(value);
            } catch (NumberFormatException ignored) {
                return fallback;
            }
        }

        private static int listValue(String value, String[] options,
                                     int fallback) {
            if (value == null || options == null) return fallback;
            for (int index = 0; index < options.length; index++) {
                if (value.equals(options[index])) return index;
            }
            return fallback;
        }
    }
}
