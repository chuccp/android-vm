package android.icu.text;

import java.text.AttributedCharacterIterator;
import java.text.AttributedString;
import java.util.HashMap;
import java.util.Map;

/** Shared helpers: remap java.text attribute keys onto ICU Field keys by identity. */
final class IcuFormatting {
    private IcuFormatting() {}

    static AttributedCharacterIterator remap(AttributedCharacterIterator src, Map<Object, Object> keyMap) {
        if (src == null) return null;
        int begin = src.getBeginIndex();
        int end = src.getEndIndex();
        StringBuilder sb = new StringBuilder();
        for (int i = begin; i < end; i++) {
            src.setIndex(i);
            sb.append(src.current());
        }
        AttributedString out = new AttributedString(sb.toString());
        int len = sb.length();
        int p = 0;
        while (p < len) {
            src.setIndex(begin + p);
            Map<AttributedCharacterIterator.Attribute, Object> attrs = src.getAttributes();
            Map<Object, Object> mapped = mapAttrs(attrs, keyMap);
            int q = p + 1;
            while (q < len) {
                src.setIndex(begin + q);
                Map<Object, Object> m2 = mapAttrs(src.getAttributes(), keyMap);
                if (!m2.equals(mapped)) break;
                q++;
            }
            for (Map.Entry<Object, Object> e : mapped.entrySet()) {
                if (e.getKey() instanceof AttributedCharacterIterator.Attribute) {
                    out.addAttribute((AttributedCharacterIterator.Attribute) e.getKey(), e.getValue(), p, q);
                }
            }
            p = q;
        }
        return out.getIterator();
    }

    private static Map<Object, Object> mapAttrs(Map<AttributedCharacterIterator.Attribute, Object> attrs, Map<Object, Object> keyMap) {
        Map<Object, Object> mapped = new HashMap<>();
        for (Map.Entry<AttributedCharacterIterator.Attribute, Object> e : attrs.entrySet()) {
            Object key = e.getKey();
            Object nk = keyMap != null && keyMap.containsKey(key) ? keyMap.get(key) : key;
            mapped.put(nk, e.getValue());
        }
        return mapped;
    }
}
