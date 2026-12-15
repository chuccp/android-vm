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
            return 0;
        }

        @Override
        public String getPositionDescription() {
            return "XmlBlock$Parser position " + mPos;
        }

        @Override
        public void close() {
        }
    }
}
