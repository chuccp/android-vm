package android.content.res;

/**
 * VM-backed compiled resource XML parser. C++ fills the parallel event arrays;
 * this class exposes the XmlPullParser-style read surface to guest loaders.
 */
public final class XmlBlock {
    private XmlBlock() {
    }

    public static final class Parser implements XmlResourceParser {
        // Field names and types are part of the VM materialization contract.
        private int[] mTypes;
        private String[] mNames;
        private String[] mAttrKeys;
        private String[] mAttrVals;
        private int[] mAttrResIds;
        private int[] mAttrTypes;
        private int[] mAttrDatas;
        private int[] mDepths;
        private int[] mSpan;
        private int mPos;

        private int currentIndex() {
            if (mTypes == null || mPos <= 0 || mPos - 1 >= mTypes.length) return -1;
            return mPos - 1;
        }

        private int attrStart() {
            int index = currentIndex();
            if (index < 0 || mSpan == null || index * 2 + 1 >= mSpan.length) return 0;
            return mSpan[index * 2];
        }

        private int attrCount() {
            int index = currentIndex();
            if (index < 0 || mSpan == null || index * 2 + 1 >= mSpan.length) return 0;
            int count = mSpan[index * 2 + 1];
            if (mAttrKeys == null || mAttrVals == null) return 0;
            return Math.min(count, Math.min(mAttrKeys.length, mAttrVals.length)
                    - attrStart());
        }

        @Override
        public int next() {
            if (mTypes == null) return END_DOCUMENT;
            if (mPos < mTypes.length) mPos++;
            return getEventType();
        }

        @Override
        public int getEventType() {
            if (mTypes == null) return END_DOCUMENT;
            if (mPos <= 0) return START_DOCUMENT;
            if (mPos > mTypes.length) return END_DOCUMENT;
            return mTypes[mPos - 1];
        }

        @Override
        public String getName() {
            int index = currentIndex();
            if (index < 0 || mNames == null || index >= mNames.length) return null;
            return mNames[index];
        }

        @Override
        public int getAttributeCount() {
            return attrCount();
        }

        @Override
        public String getAttributeName(int index) {
            if (index < 0 || index >= attrCount()) return null;
            int at = attrStart() + index;
            return at < mAttrKeys.length ? mAttrKeys[at] : null;
        }

        @Override
        public String getAttributeValue(int index) {
            if (index < 0 || index >= attrCount()) return null;
            int at = attrStart() + index;
            return at < mAttrVals.length ? mAttrVals[at] : null;
        }

        @Override
        public String getAttributeValue(String namespace, String name) {
            if (name == null) return null;
            int count = attrCount();
            int start = attrStart();
            for (int i = 0; i < count; i++) {
                int at = start + i;
                if (at < mAttrKeys.length && name.equals(mAttrKeys[at])) {
                    return at < mAttrVals.length ? mAttrVals[at] : null;
                }
            }
            return null;
        }

        private static Integer parseInt(String value) {
            if (value == null) return null;
            try {
                String text = value.trim();
                if (text.startsWith("0x") || text.startsWith("0X")) {
                    return (int) Long.parseLong(text.substring(2), 16);
                }
                return Integer.valueOf(text);
            } catch (Throwable ignored) {
                return null;
            }
        }

        private static Float parseFloat(String value) {
            if (value == null) return null;
            try {
                return Float.valueOf(value.trim());
            } catch (Throwable ignored) {
                return null;
            }
        }

        private static Boolean parseBoolean(String value) {
            if (value == null) return null;
            String text = value.trim();
            if ("true".equalsIgnoreCase(text) || "1".equals(text)) return Boolean.TRUE;
            if ("false".equalsIgnoreCase(text) || "0".equals(text)) return Boolean.FALSE;
            return null;
        }

        @Override
        public int getAttributeIntValue(int index, int defaultValue) {
            Integer value = parseInt(getAttributeValue(index));
            return value != null ? value : defaultValue;
        }

        @Override
        public int getAttributeIntValue(String namespace, String name, int defaultValue) {
            Integer value = parseInt(getAttributeValue(namespace, name));
            return value != null ? value : defaultValue;
        }

        @Override
        public boolean getAttributeBooleanValue(int index, boolean defaultValue) {
            Boolean value = parseBoolean(getAttributeValue(index));
            return value != null ? value : defaultValue;
        }

        @Override
        public boolean getAttributeBooleanValue(String namespace, String name,
                                                boolean defaultValue) {
            Boolean value = parseBoolean(getAttributeValue(namespace, name));
            return value != null ? value : defaultValue;
        }

        @Override
        public float getAttributeFloatValue(int index, float defaultValue) {
            Float value = parseFloat(getAttributeValue(index));
            return value != null ? value : defaultValue;
        }

        @Override
        public float getAttributeFloatValue(String namespace, String name,
                                            float defaultValue) {
            Float value = parseFloat(getAttributeValue(namespace, name));
            return value != null ? value : defaultValue;
        }

        @Override
        public int getAttributeResourceValue(int index, int defaultValue) {
            Integer value = parseInt(getAttributeValue(index));
            return value != null ? value : defaultValue;
        }

        @Override
        public int getAttributeResourceValue(String namespace, String name,
                                             int defaultValue) {
            Integer value = parseInt(getAttributeValue(namespace, name));
            return value != null ? value : defaultValue;
        }

        @Override
        public String getText() {
            return null;
        }

        @Override
        public int getDepth() {
            int index = currentIndex();
            if (index < 0 || mDepths == null || index >= mDepths.length) return 0;
            return mDepths[index];
        }

        @Override
        public String getPositionDescription() {
            return "XmlBlock$Parser position " + mPos;
        }

        @Override
        public void close() {
        }

        // ---- XmlPullParser full surface (minimal implementation over AXML arrays) ----
        @Override
        public void setFeature(String name, boolean state) throws org.xmlpull.v1.XmlPullParserException {
            throw new org.xmlpull.v1.XmlPullParserException("unsupported feature: " + name);
        }

        @Override
        public boolean getFeature(String name) {
            return false;
        }

        @Override
        public void setProperty(String name, Object value) throws org.xmlpull.v1.XmlPullParserException {
            throw new org.xmlpull.v1.XmlPullParserException("unsupported property: " + name);
        }

        @Override
        public Object getProperty(String name) {
            return null;
        }

        @Override
        public void setInput(java.io.Reader reader) throws org.xmlpull.v1.XmlPullParserException {
            throw new org.xmlpull.v1.XmlPullParserException("resource parser is not text-backed");
        }

        @Override
        public void setInput(java.io.InputStream input, String enc) throws org.xmlpull.v1.XmlPullParserException {
            throw new org.xmlpull.v1.XmlPullParserException("resource parser is not text-backed");
        }

        @Override
        public String getInputEncoding() {
            return "UTF-8";
        }

        @Override
        public void defineEntityReplacementText(String entity, String value) throws org.xmlpull.v1.XmlPullParserException {
        }

        @Override
        public int getNamespaceCount(int depth) throws org.xmlpull.v1.XmlPullParserException {
            return 0;
        }

        @Override
        public String getNamespacePrefix(int pos) throws org.xmlpull.v1.XmlPullParserException {
            return null;
        }

        @Override
        public String getNamespaceUri(int pos) throws org.xmlpull.v1.XmlPullParserException {
            return null;
        }

        @Override
        public String getNamespace(String prefix) {
            if ("android".equals(prefix)) return "http://schemas.android.com/apk/res/android";
            return null;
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
        public boolean isWhitespace() {
            String text = getText();
            return text == null || text.trim().length() == 0;
        }

        @Override
        public char[] getTextCharacters(int[] holderForStartAndLength) {
            String text = getText();
            if (text == null) {
                if (holderForStartAndLength != null) {
                    holderForStartAndLength[0] = 0;
                    holderForStartAndLength[1] = 0;
                }
                return null;
            }
            char[] chars = text.toCharArray();
            if (holderForStartAndLength != null) {
                holderForStartAndLength[0] = 0;
                holderForStartAndLength[1] = chars.length;
            }
            return chars;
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
        public boolean isEmptyElementTag() {
            return false;
        }

        @Override
        public String getAttributeNamespace(int index) {
            return null;
        }

        @Override
        public String getAttributePrefix(int index) {
            return null;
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
        public int nextToken() {
            return next();
        }

        @Override
        public void require(int type, String namespace, String name) {
            int event = getEventType();
            if (type != event) {
                throw new IllegalStateException("expected event " + type + " got " + event);
            }
            if (name != null && !name.equals(getName())) {
                throw new IllegalStateException("expected name " + name);
            }
        }

        @Override
        public String nextText() {
            if (getEventType() != START_TAG) {
                throw new IllegalStateException("parser must be on START_TAG");
            }
            int event = next();
            String result = "";
            if (event == TEXT) {
                String text = getText();
                result = text == null ? "" : text;
                event = next();
            }
            if (event != END_TAG) {
                throw new IllegalStateException("expected END_TAG after text");
            }
            return result;
        }

        @Override
        public int nextTag() {
            int event = next();
            while (event == TEXT || event == IGNORABLE_WHITESPACE || event == COMMENT
                    || event == PROCESSING_INSTRUCTION) {
                event = next();
            }
            if (event != START_TAG && event != END_TAG) {
                throw new IllegalStateException("expected START_TAG or END_TAG");
            }
            return event;
        }

        // ---- AttributeSet remaining surface ----
        @Override
        public int getAttributeNameResource(int index) {
            if (index < 0 || index >= attrCount() || mAttrResIds == null) return 0;
            int at = attrStart() + index;
            return at < mAttrResIds.length ? mAttrResIds[at] : 0;
        }

        @Override
        public int getAttributeListValue(String namespace, String attribute,
                                         String[] options, int defaultValue) {
            String value = getAttributeValue(namespace, attribute);
            if (value != null && options != null) {
                for (int i = 0; i < options.length; i++) {
                    if (value.equals(options[i])) return i;
                }
            }
            return defaultValue;
        }

        @Override
        public int getAttributeUnsignedIntValue(String namespace, String attribute,
                                                int defaultValue) {
            return getAttributeIntValue(namespace, attribute, defaultValue);
        }

        @Override
        public int getAttributeListValue(int index, String[] options, int defaultValue) {
            String value = getAttributeValue(index);
            if (value != null && options != null) {
                for (int i = 0; i < options.length; i++) {
                    if (value.equals(options[i])) return i;
                }
            }
            return defaultValue;
        }

        @Override
        public int getAttributeUnsignedIntValue(int index, int defaultValue) {
            return getAttributeIntValue(index, defaultValue);
        }

        public String getClassAttribute() {
            return getAttributeValue(null, "class");
        }

        public String getIdAttribute() {
            return getAttributeValue(null, "id");
        }

        public int getIdAttributeResourceValue(int defaultValue) {
            return getAttributeResourceValue(null, "id", defaultValue);
        }

        @Override
        public int getStyleAttribute() {
            return 0;
        }
    }
}
