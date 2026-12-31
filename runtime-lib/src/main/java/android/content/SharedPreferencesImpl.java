package android.content;

import android.os.Handler;
import android.os.Looper;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.Map;
import java.util.Set;

/**
 * SharedPreferences 实现：per-name 静态单例（{@link #getInstance}）+ 内存
 * HashMap 缓存，持久化采用 AOSP 标准 shared_prefs XML 文件格式（兼容读取旧版
 * 紧凑线格式并在下一次写入时迁移）。
 * 语义要点（AOSP 公开面）：putString(key, null) 等价 remove；clear 先清库、
 * 后序 modified 生效（同键后写覆盖）；类型不符按泛型擦除运行时语义抛
 * ClassCastException；getStringSet/getStringSet 均取/存快照副本。
 * listener 通知：commit 同步、apply 后置（下次 commit/apply 前落下）。
 */
public final class SharedPreferencesImpl implements SharedPreferences {
    private static final HashMap<String, SharedPreferencesImpl> sInstances =
            new HashMap<>();

    /** 同名单例入口（VM Context.getSharedPreferences 薄钩子转调点）。 */
    public static SharedPreferences getInstance(String name) {
        String key = (name == null) ? "" : name;
        synchronized (sInstances) {
            SharedPreferencesImpl inst = sInstances.get(key);
            if (inst == null) {
                inst = new SharedPreferencesImpl(key);
                sInstances.put(key, inst);
            }
            return inst;
        }
    }

    /** 后台落盘队列：apply() 只入队并合并，由单个 daemon 线程顺序写盘。 */
    private static final Object sQueueLock = new Object();
    private static final Object sDiskLock = new Object();
    private static final ArrayList<SharedPreferencesImpl> sPending =
            new ArrayList<>();
    private static boolean sWriterStarted = false;

    private static void dbg(String s) {
        try { android.util.Log.i("NestVmPrefsDbg", s); } catch (Throwable ignored) {}
    }

    private final String mName;
    private final HashMap<String, Object> mMap = new HashMap<>();
    /** 内存版本号；每次提交修改递增，用于跳过被更新版本覆盖的旧落盘。 */
    private volatile long mVersion = 0;
    private long mWrittenVersion = 0;
    private boolean mInQueue = false;
    private final ArrayList<SharedPreferences$OnSharedPreferenceChangeListener> mListeners =
            new ArrayList<>();


    private SharedPreferencesImpl(String name) {
        mName = name;
        try { android.util.Log.i("NestVmPrefs", "open " + name); } catch (Throwable ignored) {}
        load();
    }

    /** 从 <guestDataRoot>/shared_prefs/<name>.xml 装载：标准 XML 优先，兼容旧线格式。 */
    private void load() {
        String raw;
        try {
            raw = VmPrefsStore.read(mName);
        } catch (Throwable t) {
            return;
        }
        if (raw == null || raw.isEmpty()) return;
        if (raw.indexOf("<map") >= 0 || raw.indexOf("<?xml") >= 0) {
            loadXml(raw);
        } else {
            loadLegacy(raw);
        }
    }

    private static String xmlDecode(String s) {
        int amp = s.indexOf('&');
        if (amp < 0) return s;
        StringBuilder sb = new StringBuilder(s.length());
        int i = 0;
        int n = s.length();
        while (i < n) {
            char c = s.charAt(i++);
            if (c != '&') {
                sb.append(c);
                continue;
            }
            int semi = s.indexOf(';', i);
            if (semi < 0 || semi - i > 12) {
                sb.append('&');
                continue;
            }
            String ent = s.substring(i, semi);
            i = semi + 1;
            if ("amp".equals(ent)) sb.append('&');
            else if ("lt".equals(ent)) sb.append('<');
            else if ("gt".equals(ent)) sb.append('>');
            else if ("quot".equals(ent)) sb.append('"');
            else if ("apos".equals(ent)) sb.append('\'');
            else if (ent.startsWith("#")) {
                try {
                    int cp = (ent.length() > 1 && (ent.charAt(1) == 'x' || ent.charAt(1) == 'X'))
                            ? Integer.parseInt(ent.substring(2), 16)
                            : Integer.parseInt(ent.substring(1), 10);
                    sb.appendCodePoint(cp);
                } catch (Throwable t) {
                    sb.append('&').append(ent).append(';');
                }
            } else {
                sb.append('&').append(ent).append(';');
            }
        }
        return sb.toString();
    }

    private static String xmlAttr(String tag, String attr) {
        int n = tag.length();
        int from = 0;
        while (from < n) {
            int at = tag.indexOf(attr, from);
            if (at < 0) return null;
            from = at + attr.length();
            boolean leftOk = at == 0 || Character.isWhitespace(tag.charAt(at - 1));
            boolean rightOk = from < n && (Character.isWhitespace(tag.charAt(from)) || tag.charAt(from) == '=');
            if (!leftOk || !rightOk) continue;
            int i = from;
            while (i < n && Character.isWhitespace(tag.charAt(i))) i++;
            if (i >= n || tag.charAt(i) != '=') continue;
            i++;
            while (i < n && Character.isWhitespace(tag.charAt(i))) i++;
            if (i >= n) return null;
            char q = tag.charAt(i++);
            if (q != '"' && q != '\'') continue;
            int end = tag.indexOf(q, i);
            if (end < 0) return null;
            return xmlDecode(tag.substring(i, end));
        }
        return null;
    }

    private static String xmlTagName(String tag) {
        int i = 0;
        int n = tag.length();
        while (i < n && Character.isWhitespace(tag.charAt(i))) i++;
        int start = i;
        while (i < n && !Character.isWhitespace(tag.charAt(i)) && tag.charAt(i) != '/') i++;
        return tag.substring(start, i);
    }

    private void putXmlTyped(String type, String key, String text) {
        try {
            if ("string".equals(type)) mMap.put(key, xmlDecode(text));
            else if ("int".equals(type)) mMap.put(key, Integer.valueOf(text.trim()));
            else if ("long".equals(type)) mMap.put(key, Long.valueOf(text.trim()));
            else if ("float".equals(type)) mMap.put(key, Float.valueOf(text.trim()));
            else if ("boolean".equals(type)) mMap.put(key, Boolean.valueOf(text.trim()));
        } catch (Throwable ignored) {
        }
    }

    /** 解析标准 Android SharedPreferences XML（<map><string name="...">...</string>...）。 */
    private void loadXml(String xml) {
        int pos = 0;
        int len = xml.length();
        synchronized (this) {
            while (pos < len) {
                int lt = xml.indexOf('<', pos);
                if (lt < 0) break;
                int gt = xml.indexOf('>', lt + 1);
                if (gt < 0) break;
                String tag = xml.substring(lt + 1, gt).trim();
                pos = gt + 1;
                if (tag.isEmpty() || tag.charAt(0) == '?' || tag.charAt(0) == '!'
                        || tag.charAt(0) == '/') {
                    continue;
                }
                boolean selfClosing = tag.charAt(tag.length() - 1) == '/';
                if (selfClosing) {
                    tag = tag.substring(0, tag.length() - 1).trim();
                }
                String name = xmlTagName(tag);
                if ("map".equals(name)) continue;
                String key = xmlAttr(tag, "name");
                if (key == null) continue;
                if ("null".equals(name)) continue;
                if ("set".equals(name)) {
                    if (selfClosing) {
                        mMap.put(key, new HashSet<String>());
                        continue;
                    }
                    int close = xml.indexOf("</set>", pos);
                    if (close < 0) break;
                    String inner = xml.substring(pos, close);
                    pos = close + 6;
                    Set<String> set = new HashSet<String>();
                    int p = 0;
                    while (true) {
                        int a = inner.indexOf("<string", p);
                        if (a < 0) break;
                        int b = inner.indexOf('>', a);
                        if (b < 0) break;
                        int e = inner.indexOf("</string>", b);
                        if (e < 0) break;
                        set.add(xmlDecode(inner.substring(b + 1, e)));
                        p = e + 9;
                    }
                    mMap.put(key, set);
                    continue;
                }
                if (!"string".equals(name) && !"int".equals(name) && !"long".equals(name)
                        && !"float".equals(name) && !"boolean".equals(name)) {
                    continue;
                }
                String valueAttr = xmlAttr(tag, "value");
                if (valueAttr != null) {
                    putXmlTyped(name, key, valueAttr);
                    continue;
                }
                if (selfClosing) {
                    if ("string".equals(name)) mMap.put(key, "");
                    continue;
                }
                int close = xml.indexOf("</" + name + ">", pos);
                if (close < 0) break;
                String text = xml.substring(pos, close);
                pos = close + name.length() + 3;
                putXmlTyped(name, key, text);
            }
        }
    }

    /** 兼容旧版紧凑线格式（v2/v1）。 */
    private void loadLegacy(String raw) {
        final boolean v2 = raw.startsWith("v2\n");
        final int len = raw.length();
        synchronized (this) {
            int lineStart = raw.indexOf('\n');
            lineStart = lineStart < 0 ? len : lineStart + 1;
            while (lineStart < len) {
                int nl = raw.indexOf('\n', lineStart);
                int lineEnd = nl < 0 ? len : nl;
                if (lineEnd > lineStart) {
                    int t1 = raw.indexOf('\t', lineStart);
                    if (t1 > lineStart && t1 < lineEnd) {
                        int t2 = raw.indexOf('\t', t1 + 1);
                        if (t2 > t1 && t2 < lineEnd) {
                            String type = raw.substring(lineStart, t1);
                            String key = v2 ? decodeV2(raw.substring(t1 + 1, t2))
                                    : decodeV1(raw.substring(t1 + 1, t2));
                            String val = raw.substring(t2 + 1, lineEnd);
                            try {
                                if ("s".equals(type)) {
                                    mMap.put(key, v2 ? decodeV2(val) : decodeV1(val));
                                } else if ("i".equals(type)) {
                                    mMap.put(key, Integer.valueOf(val));
                                } else if ("l".equals(type)) {
                                    mMap.put(key, Long.valueOf(val));
                                } else if ("f".equals(type)) {
                                    mMap.put(key, Float.valueOf(val));
                                } else if ("b".equals(type)) {
                                    mMap.put(key, Boolean.valueOf("1".equals(val)));
                                } else if ("S".equals(type)) {
                                    Set<String> set = new HashSet<String>();
                                    if (!val.isEmpty()) {
                                        if (v2) {
                                            int start = 0;
                                            int vlen = val.length();
                                            for (int pos = 0; pos <= vlen; ++pos) {
                                                if (pos == vlen || val.charAt(pos) == ',') {
                                                    if (pos > start) {
                                                        set.add(decodeV2(val.substring(start, pos)));
                                                    }
                                                    start = pos + 1;
                                                } else if (val.charAt(pos) == '\\') {
                                                    ++pos;
                                                }
                                            }
                                        } else {
                                            int start = 0;
                                            int vlen = val.length();
                                            while (start <= vlen) {
                                                int comma = val.indexOf(',', start);
                                                int end = comma < 0 ? vlen : comma;
                                                if (end > start) {
                                                    set.add(decodeV1(val.substring(start, end)));
                                                }
                                                if (comma < 0) break;
                                                start = comma + 1;
                                            }
                                        }
                                    }
                                    mMap.put(key, set);
                                }
                            } catch (Throwable ignored) {
                            }
                        }
                    }
                }
                if (nl < 0) break;
                lineStart = nl + 1;
            }
        }
    }

    /** 后台顺序落盘：按版本号避免旧快照覆盖新提交。 */
    private void writeSnapshot() {
        long version;
        HashMap<String, Object> snapshot;
        synchronized (this) {
            version = mVersion;
            snapshot = new HashMap<String, Object>(mMap);
        }
        synchronized (sDiskLock) {
            synchronized (this) {
                if (version <= mWrittenVersion) return;
            }
            String content = serialize(snapshot);
            try {
                VmPrefsStore.write(mName, content);
            } catch (Throwable ignored) {
            }
            synchronized (this) {
                if (version > mWrittenVersion) mWrittenVersion = version;
            }
        }
    }

    /** apply() 入队：同一实例多次更新合并成一次最新快照写盘。 */
    private void requestPersist() {
        synchronized (sQueueLock) {
            if (!mInQueue) {
                mInQueue = true;
                sPending.add(this);
            }
            if (!sWriterStarted) {
                sWriterStarted = true;
                Thread writer = new Thread(new PrefsWriter());
                writer.setName("NestVmPrefsWriter");
                writer.setDaemon(true);
                writer.start();
            }
            sQueueLock.notifyAll();
        }
    }

    private static final class PrefsWriter implements Runnable {
        @Override
        public void run() {
            ArrayList<SharedPreferencesImpl> batch = new ArrayList<>();
            for (;;) {
                batch.clear();
                synchronized (sQueueLock) {
                    while (sPending.isEmpty()) {
                        try {
                            // 无超时等待：apply() 在 sQueueLock 下 notifyAll，不会漏唤醒；
                            // 避免超时轮询在 guest wait 语义下空转抢占 UI 单核。
                            sQueueLock.wait();
                        } catch (InterruptedException ignored) {
                        }
                    }
                }
                // 合并窗口：启动期 apply 往往成串到达；在锁外真正睡眠一小段，
                // 让 notifyAll 无法立即打断，窗口内多次 apply 合并为一次最新快照。
                try {
                    Thread.sleep(120);
                } catch (InterruptedException ignored) {
                }
                synchronized (sQueueLock) {
                    // 一次取走当前所有脏实例，连续 apply 合并为每实例一次最新快照。
                    for (int i = 0; i < sPending.size(); i++) {
                        SharedPreferencesImpl target = sPending.get(i);
                        target.mInQueue = false;
                        batch.add(target);
                    }
                    sPending.clear();
                }
                for (int i = 0; i < batch.size(); i++) {
                    try {
                        batch.get(i).writeSnapshot();
                    } catch (Throwable ignored) {
                    }
                }
            }
        }
    }

    private static void appendXmlEscaped(StringBuilder sb, String s, boolean attr) {
        if (s == null) return;
        int n = s.length();
        for (int i = 0; i < n; i++) {
            char c = s.charAt(i);
            switch (c) {
                case '&': sb.append("&amp;"); break;
                case '<': sb.append("&lt;"); break;
                case '>': sb.append("&gt;"); break;
                case '\r': sb.append("&#13;"); break;
                case '"': if (attr) sb.append("&quot;"); else sb.append('"'); break;
                case '\'': if (attr) sb.append("&apos;"); else sb.append('\''); break;
                default:
                    if (c < 0x20 && c != '\n' && c != '\t') {
                        sb.append("&#").append((int) c).append(';');
                    } else {
                        sb.append(c);
                    }
                    break;
            }
        }
    }

    /** 序列化为 AOSP 标准 SharedPreferences XML。 */
    private static String serialize(HashMap<String, Object> snapshot) {
        StringBuilder sb = new StringBuilder(1024);
        sb.append("<?xml version='1.0' encoding='utf-8' standalone='yes' ?>\n");
        sb.append("<map>\n");
        for (Map.Entry<String, Object> e : snapshot.entrySet()) {
            String key = e.getKey();
            Object v = e.getValue();
            if (key == null || v == null) continue;
            sb.append("    ");
            if (v instanceof String) {
                sb.append("<string name=\"");
                appendXmlEscaped(sb, key, true);
                sb.append("\">");
                appendXmlEscaped(sb, (String) v, false);
                sb.append("</string>\n");
            } else if (v instanceof Integer) {
                sb.append("<int name=\"");
                appendXmlEscaped(sb, key, true);
                sb.append("\" value=\"").append(v).append("\" />\n");
            } else if (v instanceof Long) {
                sb.append("<long name=\"");
                appendXmlEscaped(sb, key, true);
                sb.append("\" value=\"").append(v).append("\" />\n");
            } else if (v instanceof Float) {
                sb.append("<float name=\"");
                appendXmlEscaped(sb, key, true);
                sb.append("\" value=\"").append(v).append("\" />\n");
            } else if (v instanceof Boolean) {
                sb.append("<boolean name=\"");
                appendXmlEscaped(sb, key, true);
                sb.append("\" value=\"").append(((Boolean) v).booleanValue() ? "true" : "false")
                        .append("\" />\n");
            } else if (v instanceof Set) {
                sb.append("<set name=\"");
                appendXmlEscaped(sb, key, true);
                sb.append("\">\n");
                for (Object item : (Set<?>) v) {
                    sb.append("        <string>");
                    appendXmlEscaped(sb, String.valueOf(item), false);
                    sb.append("</string>\n");
                }
                sb.append("    </set>\n");
            } else {
                sb.setLength(sb.length() - 4);
                continue;
            }
        }
        sb.append("</map>\n");
        return sb.toString();
    }

    /** v2 编码：委托 native 单遍扫描（避开解释执行大字段替换循环）。 */
    private static String encodeV2(String s) {
        if (s == null) return "";
        return VmPrefsStore.encodeV2(s);
    }

    /** v2 解码：委托 native 单遍扫描。 */
    private static String decodeV2(String s) {
        return VmPrefsStore.decodeV2(s);
    }

    private static final char[] HEX = "0123456789abcdef".toCharArray();

    /** v1 十六进制编码（仅兼容读取旧文件）：native 单遍解码。 */
    private static String decodeV1(String s) {
        return VmPrefsStore.decodeV1(s);
    }

    @Override
    public Map<String, ?> getAll() {
        synchronized (this) {
            return new HashMap<String, Object>(mMap);
        }
    }

    @Override
    public String getString(String key, String defValue) {
        synchronized (this) {
            Object v = mMap.get(key);
            String r = (v == null) ? defValue : (String) v;
            if ("toolbox".equals(mName) || (key != null && key.indexOf("local_tool") >= 0)) {
                dbg("get " + mName + "." + key + " len=" + (r == null ? -1 : r.length()));
            }
            return r;
        }
    }

    @Override
    @SuppressWarnings("unchecked")
    public Set<String> getStringSet(String key, Set<String> defValues) {
        synchronized (this) {
            Object v = mMap.get(key);
            return (v == null) ? defValues : new HashSet<String>((Set<String>) v);
        }
    }

    @Override
    public int getInt(String key, int defValue) {
        synchronized (this) {
            Object v = mMap.get(key);
            return (v == null) ? defValue : ((Integer) v).intValue();
        }
    }

    @Override
    public long getLong(String key, long defValue) {
        synchronized (this) {
            Object v = mMap.get(key);
            return (v == null) ? defValue : ((Long) v).longValue();
        }
    }

    @Override
    public float getFloat(String key, float defValue) {
        synchronized (this) {
            Object v = mMap.get(key);
            return (v == null) ? defValue : ((Float) v).floatValue();
        }
    }

    @Override
    public boolean getBoolean(String key, boolean defValue) {
        synchronized (this) {
            Object v = mMap.get(key);
            return (v == null) ? defValue : ((Boolean) v).booleanValue();
        }
    }

    @Override
    public boolean contains(String key) {
        synchronized (this) {
            return mMap.containsKey(key);
        }
    }

    @Override
    public SharedPreferences$Editor edit() {
        return new EditorImpl();
    }

    @Override
    public void registerOnSharedPreferenceChangeListener(
            SharedPreferences$OnSharedPreferenceChangeListener listener) {
        synchronized (this) {
            if (listener != null && !mListeners.contains(listener)) {
                mListeners.add(listener);
            }
        }
    }

    @Override
    public void unregisterOnSharedPreferenceChangeListener(
            SharedPreferences$OnSharedPreferenceChangeListener listener) {
        synchronized (this) {
            mListeners.remove(listener);
        }
    }

    /**
     * listener 通知（AOSP 语义：主线程同步回调，其它线程 post 到主线程）。
     * 后台线程同步回调应用 listener 容易触发「保存 prefs -> listener 回写 prefs」的
     * 紧递归/风暴，且违背 Android 回调线程约定。
     */
    private void notifyListeners(final ArrayList<String> keys) {
        if (keys.isEmpty()) return;
        final ArrayList<SharedPreferences$OnSharedPreferenceChangeListener> ls;
        synchronized (this) {
            if (mListeners.isEmpty()) return;
            ls = new ArrayList<>(mListeners);
        }
        Runnable deliver = new Runnable() {
            @Override
            public void run() {
                for (int i = 0; i < keys.size(); i++) {
                    String key = keys.get(i);
                    for (int j = 0; j < ls.size(); j++) {
                        try {
                            ls.get(j).onSharedPreferenceChanged(SharedPreferencesImpl.this, key);
                        } catch (RuntimeException ignored) {
                            // 回调异常不扩散（骨架原则可执行不崩）
                        }
                    }
                }
            }
        };
        try {
            Looper main = Looper.getMainLooper();
            if (main == null || Looper.myLooper() == main) {
                deliver.run();
            } else {
                new Handler(main).post(deliver);
            }
        } catch (Throwable ignored) {
            // 主线程 Looper 尚未就绪时退化为同步投递，避免丢失通知。
            deliver.run();
        }
    }

    /** 编辑器（AOSP EditorImpl.mModified 同语义）。 */
    private final class EditorImpl implements SharedPreferences$Editor {
        private final HashMap<String, Object> mModified = new HashMap<>();
        private boolean mClear = false;

        private SharedPreferences$Editor record(String key, Object value) {
            // Editor 非线程安全（AOSP 语义）：单次 edit() 生命周期内只在调用线程使用。
            // 不再维护 mOrder + ArrayList.contains：大批量 put 时那是 O(n^2)。
            mModified.put(key, value);  // null = remove（AOSP 语义）
            if ("toolbox".equals(mName) || (key != null && key.indexOf("local_tool") >= 0)
                    || (key != null && key.indexOf("recommend") >= 0)
                    || (value != null && value.toString().indexOf("recommendTools") >= 0)) {
                dbg("put " + mName + "." + key + " len="
                        + (value == null ? -1 : value.toString().length()));
            }
            return this;
        }

        @Override
        public SharedPreferences$Editor putString(String key, String value) {
            return record(key, value);
        }

        @Override
        public SharedPreferences$Editor putStringSet(String key, Set<String> values) {
            return record(key, (values == null) ? null : new HashSet<>(values));
        }

        @Override
        public SharedPreferences$Editor putInt(String key, int value) {
            return record(key, Integer.valueOf(value));
        }

        @Override
        public SharedPreferences$Editor putLong(String key, long value) {
            return record(key, Long.valueOf(value));
        }

        @Override
        public SharedPreferences$Editor putFloat(String key, float value) {
            return record(key, Float.valueOf(value));
        }

        @Override
        public SharedPreferences$Editor putBoolean(String key, boolean value) {
            return record(key, Boolean.valueOf(value));
        }

        @Override
        public SharedPreferences$Editor remove(String key) {
            return record(key, null);
        }

        @Override
        public SharedPreferences$Editor clear() {
            mClear = true;
            return this;
        }

        /** 待提交 -> 内存 Map；返回受影响键（去重保序，通知序）。 */
        private ArrayList<String> commitToMemory() {
            ArrayList<String> changed = new ArrayList<>();
            HashSet<String> seen = new HashSet<>();
            synchronized (SharedPreferencesImpl.this) {
                final boolean modified = mClear || !mModified.isEmpty();
                if (mClear) {
                    for (String k : mMap.keySet()) {
                        if (seen.add(k)) {
                            changed.add(k);
                        }
                    }
                    mMap.clear();
                    mClear = false;
                }
                for (Map.Entry<String, Object> e : mModified.entrySet()) {
                    String k = e.getKey();
                    Object v = e.getValue();
                    if (v == null) {
                        if (mMap.containsKey(k)) {
                            mMap.remove(k);
                            if (seen.add(k)) {
                                changed.add(k);
                            }
                        }
                    } else {
                        mMap.put(k, v);
                        if (seen.add(k)) {
                            changed.add(k);
                        }
                    }
                }
                mModified.clear();
                if (modified) {
                    mVersion++;
                }
            }
            return changed;
        }

        @Override
        public boolean commit() {
            ArrayList<String> changed = commitToMemory();
            if ("toolbox".equals(mName)) dbg("commit toolbox changed=" + changed.size());
            if (!changed.isEmpty()) {
                writeSnapshot();
                notifyListeners(changed);
            }
            return true;
        }

        @Override
        public void apply() {
            if (!mClear && mModified.isEmpty()) return;
            ArrayList<String> changed = commitToMemory();
            if ("toolbox".equals(mName)) dbg("apply toolbox changed=" + changed.size());
            if (!changed.isEmpty()) {
                requestPersist();
                notifyListeners(changed);
            }
        }
    }
}
