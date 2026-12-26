package java.util.regex;

public final class Matcher {
    private Pattern pattern;
    // RE2J matcher 延迟创建：宿主正则桥成功处理 matches/lookingAt/find/replace
    // 时无需构造/编译 RE2J 状态机。
    private com.google.re2j.Matcher implementation;
    private CharSequence input;
    private int regionStart = 0;
    private int regionEnd = -1;  // <0 = input.length()
    private int findFrom = -1;   // 下一次宿主 find() 的起点（绝对下标）
    private boolean fallbackFind = false;

    // 最近一次 match/find 走宿主正则桥的结果缓存；nativeActive=false 时
    // 所有查询继续委托 RE2J 实现。
    private boolean nativeActive;
    private boolean nativeMatched;
    private int nativeMode = -1;
    private int nativeGroupCount = -1;
    private String[] nativeGroups;
    private int[] nativeStarts;
    private int[] nativeEnds;

    Matcher(Pattern pattern, CharSequence input) {
        this.pattern = pattern;
        this.input = input;
    }

    private com.google.re2j.Matcher impl() {
        com.google.re2j.Matcher m = implementation;
        if (m != null) return m;
        CharSequence window;
        if (input == null) {
            window = "";
        } else if (regionEnd >= 0) {
            window = input.subSequence(regionStart, regionEnd);
        } else {
            window = input;
        }
        m = pattern.implementation().matcher(window);
        implementation = m;
        return m;
    }

    private void dropImplementation() {
        implementation = null;
    }

    private void clearNative() {
        nativeActive = false;
        nativeMatched = false;
        nativeMode = -1;
        nativeGroupCount = -1;
        nativeGroups = null;
        nativeStarts = null;
        nativeEnds = null;
    }

    private int inputLength() {
        return input == null ? 0 : input.length();
    }

    /**
     * 宿主桥匹配。返回是否匹配；nativeActive 表示桥调用成功（false 表示应回退
     * RE2J，包括无宿主/宿主异常/非常规 bounds 设置）。
     * mode=0/1 时 arg0/arg1 为 region；mode=2 时 arg0 为 find 起点，arg1 为上限。
     */
    private boolean nativeMatch(int mode, int arg0, int arg1) {
        clearNative();
        if (!anchoringBounds || transparentBounds) return false;
        String text = input == null ? "" : input.toString();
        Object[] result = VmRegex.match(
            pattern.pattern(), pattern.vmFlags(), text, mode, arg0, arg1);
        if (result == null || result.length < 4) return false;
        String[] groups = (String[]) result[0];
        int[] starts = (int[]) result[1];
        int[] ends = (int[]) result[2];
        int[] meta = (int[]) result[3];
        if (meta == null || meta.length < 1) return false;
        nativeActive = true;
        nativeMatched = groups != null;
        nativeMode = mode;
        nativeGroupCount = meta[0];
        nativeGroups = groups;
        nativeStarts = starts;
        nativeEnds = ends;
        dropImplementation();
        return nativeMatched;
    }

    /** 在使用 RE2J 的 group(name)/替换等 API 前，把最近一次宿主匹配状态回放到
     *  RE2J，保持后续 find/group 语义连贯（低频路径，允许重新跑一次 RE2J）。 */
    private void syncImplementation() {
        if (!nativeActive) return;
        int mode = nativeMode;
        int matchStart = nativeStarts != null && nativeStarts.length > 0
            ? nativeStarts[0] : -1;
        clearNative();
        if (mode == 0) {
            impl().matches();
        } else if (mode == 1) {
            impl().lookingAt();
        } else if (mode == 2) {
            dropImplementation();
            if (matchStart >= 0) {
                com.google.re2j.Matcher m = impl();
                while (m.find()) {
                    int start = m.start() + regionStart;
                    if (start >= matchStart) break;
                }
            }
        }
    }

    public Pattern pattern() {
        return pattern;
    }

    public Matcher reset() {
        clearNative();
        dropImplementation();
        findFrom = -1;
        fallbackFind = false;
        regionStart = 0;
        regionEnd = -1;
        return this;
    }

    public Matcher reset(CharSequence input) {
        clearNative();
        dropImplementation();
        findFrom = -1;
        fallbackFind = false;
        this.input = input;
        regionStart = 0;
        regionEnd = -1;
        return this;
    }

    public boolean matches() {
        boolean matched = nativeMatch(0, regionStart, regionEnd());
        if (nativeActive) return matched;
        clearNative();
        return impl().matches();
    }

    public boolean find() {
        // 先前的 matches()/lookingAt() 走宿主桥时，回放到 RE2J 后沿用既有 find 语义。
        if (nativeActive && nativeMode != 2) {
            syncImplementation();
            fallbackFind = true;
            return impl().find();
        }
        if (!fallbackFind && regionStart == 0 && regionEnd() == inputLength() &&
            anchoringBounds && !transparentBounds) {
            int limit = inputLength();
            int from = findFrom < 0 ? 0 : findFrom;
            if (from > limit) {
                // 保留上一次失败 find 的 groupCount 语义，但清掉 matched 状态。
                if (nativeActive) {
                    nativeMatched = false;
                    nativeGroups = null;
                    nativeStarts = null;
                    nativeEnds = null;
                }
                return false;
            }
            boolean matched = nativeMatch(2, from, limit);
            if (nativeActive) {
                if (matched) {
                    int s = nativeStarts[0];
                    int e = nativeEnds[0];
                    findFrom = (s >= 0 && e == s) ? e + 1 : e;
                } else {
                    findFrom = limit + 1;
                }
                return matched;
            }
        }
        fallbackFind = true;
        clearNative();
        findFrom = -1;
        return impl().find();
    }

    public boolean find(int start) {
        if (regionStart == 0 && regionEnd() == inputLength() &&
            anchoringBounds && !transparentBounds) {
            int limit = inputLength();
            if (start < 0 || start > limit) {
                throw new IndexOutOfBoundsException("start=" + start + ", length=" + limit);
            }
            boolean matched = nativeMatch(2, start, limit);
            if (nativeActive) {
                if (matched) {
                    int s = nativeStarts[0];
                    int e = nativeEnds[0];
                    findFrom = (s >= 0 && e == s) ? e + 1 : e;
                } else {
                    findFrom = limit + 1;
                }
                fallbackFind = false;
                return matched;
            }
        }
        region(start, regionEnd());
        fallbackFind = true;
        return impl().find();
    }

    public boolean lookingAt() {
        boolean matched = nativeMatch(1, regionStart, regionEnd());
        if (nativeActive) return matched;
        clearNative();
        return impl().lookingAt();
    }

    public boolean hitEnd() {
        return false;
    }

    public int groupCount() {
        if (nativeActive && nativeGroupCount >= 0) return nativeGroupCount;
        return impl().groupCount();
    }

    public String group() {
        return group(0);
    }

    public String group(int group) {
        if (nativeActive) {
            if (!nativeMatched) throw new IllegalStateException("No match found");
            if (group < 0 || group > nativeGroupCount) {
                throw new IndexOutOfBoundsException("No group " + group);
            }
            return nativeGroups[group];
        }
        return impl().group(group);
    }

    public String group(String name) {
        syncImplementation();
        return impl().group(name);
    }

    public int start() {
        return start(0);
    }

    public int start(int group) {
        if (nativeActive) {
            if (!nativeMatched) throw new IllegalStateException("No match found");
            if (group < 0 || group > nativeGroupCount) {
                throw new IndexOutOfBoundsException("No group " + group);
            }
            return nativeStarts[group];
        }
        return absolute(impl().start(group));
    }

    public int start(String name) {
        syncImplementation();
        return absolute(impl().start(name));
    }

    public int end() {
        return end(0);
    }

    public int end(int group) {
        if (nativeActive) {
            if (!nativeMatched) throw new IllegalStateException("No match found");
            if (group < 0 || group > nativeGroupCount) {
                throw new IndexOutOfBoundsException("No group " + group);
            }
            return nativeEnds[group];
        }
        return absolute(impl().end(group));
    }

    public int end(String name) {
        syncImplementation();
        return absolute(impl().end(name));
    }

    public String replaceAll(String replacement) {
        String text = input == null ? "" : input.toString();
        String result = VmRegex.replace(
            pattern.pattern(), pattern.vmFlags(), text, replacement, true);
        if (result != null) {
            clearNative();
            dropImplementation();
            findFrom = -1;
            fallbackFind = false;
            regionStart = 0;
            regionEnd = -1;
            return result;
        }
        clearNative();
        dropImplementation();
        return impl().replaceAll(replacement);
    }

    public String replaceFirst(String replacement) {
        String text = input == null ? "" : input.toString();
        String result = VmRegex.replace(
            pattern.pattern(), pattern.vmFlags(), text, replacement, false);
        if (result != null) {
            clearNative();
            dropImplementation();
            findFrom = -1;
            fallbackFind = false;
            regionStart = 0;
            regionEnd = -1;
            return result;
        }
        clearNative();
        dropImplementation();
        return impl().replaceFirst(replacement);
    }

    public static String quoteReplacement(String value) {
        return com.google.re2j.Matcher.quoteReplacement(value);
    }

    public Matcher appendReplacement(
            StringBuffer target,
            String replacement) {
        syncImplementation();
        impl().appendReplacement(target, replacement);
        return this;
    }

    public Matcher appendReplacement(
            StringBuilder target,
            String replacement) {
        syncImplementation();
        impl().appendReplacement(target, replacement);
        return this;
    }

    public StringBuffer appendTail(StringBuffer target) {
        syncImplementation();
        return impl().appendTail(target);
    }

    public StringBuilder appendTail(StringBuilder target) {
        syncImplementation();
        return impl().appendTail(target);
    }

    @Override
    public String toString() {
        return "java.util.regex.Matcher[pattern=" +
            pattern.pattern() + " region=0," + inputLength() + "]";
    }

    // ---- overlay：region/usePattern/requireEnd/toMatchResult API 补全 ----
    private boolean requireEndFlag = false;
    private boolean anchoringBounds = true;
    private boolean transparentBounds = false;

    /**
     * region 语义（OpenJDK）：把匹配窗口限制在 [start, end)。旧实现直接
     * reset 整个输入，导致 OkHttp MediaType 的参数解析（region + lookingAt）
     * 恒失败——"Parameter is not formatted correctly: ; charset=UTF-8"。
     *
     * RE2/J 无 region API，这里用子序列实现并把 start/end 的返回值换算回
     * 绝对下标（group 文本不受影响）。
     */
    public Matcher region(int start, int end) {
        clearNative();
        dropImplementation();
        findFrom = -1;
        fallbackFind = false;
        if (input == null) {
            regionStart = 0;
            regionEnd = 0;
            return this;
        }
        if (start < 0 || start > input.length()) {
            throw new IndexOutOfBoundsException("start=" + start + ", length=" + input.length());
        }
        if (end < start || end > input.length()) {
            throw new IndexOutOfBoundsException("end=" + end + ", length=" + input.length());
        }
        regionStart = start;
        regionEnd = end;
        return this;
    }

    public int regionStart() {
        return regionStart;
    }

    public int regionEnd() {
        return regionEnd < 0 ? inputLength() : regionEnd;
    }

    private int absolute(int relative) {
        return relative < 0 ? relative : relative + regionStart;
    }

    /**
     * usePattern 语义（OpenJDK）：只换模式，保留 input 与 region 窗口。
     * 旧实现重建 matcher，把 region 窗口丢回整个输入——OkHttp Cookie.parseExpires
     * 的 TIME_PATTERN/DAY_OF_MONTH_PATTERN/MONTH_PATTERN/YEAR_PATTERN 逐段
     * region + usePattern + matches 全部失配，日期字段恒 -1，最后抛出无消息
     * IllegalArgumentException（"OkHttp internal error" 的直接原因）。
     *
     * RE2/J 1.8 的 Matcher 没有 usePattern，这里按「当前 region 窗口的子序列」
     * 重建底层 matcher（窗口语义不变，start/end 仍经 absolute 换算）。
     */
    public Matcher usePattern(Pattern newPattern) {
        if (newPattern == null) {
            throw new IllegalArgumentException("newPattern is null");
        }
        clearNative();
        dropImplementation();
        findFrom = -1;
        fallbackFind = false;
        this.pattern = newPattern;
        return this;
    }

    public Matcher useAnchoringBounds(boolean b) {
        anchoringBounds = b;
        return this;
    }

    public Matcher useTransparentBounds(boolean b) {
        transparentBounds = b;
        return this;
    }

    public boolean hasAnchoringBounds() {
        return anchoringBounds;
    }

    public boolean hasTransparentBounds() {
        return transparentBounds;
    }

    public boolean requireEnd() {
        return requireEndFlag;
    }

    public MatchResult toMatchResult() {
        return new MatchResult() {
            @Override public int start() { return Matcher.this.start(); }
            @Override public int start(int group) { return Matcher.this.start(group); }
            @Override public int end() { return Matcher.this.end(); }
            @Override public int end(int group) { return Matcher.this.end(group); }
            @Override public String group() { return Matcher.this.group(); }
            @Override public String group(int group) { return Matcher.this.group(group); }
            @Override public int groupCount() { return Matcher.this.groupCount(); }
        };
    }

}
