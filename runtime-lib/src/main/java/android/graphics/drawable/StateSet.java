package android.graphics.drawable;

/**
 * 状态集（AOSP android.graphics.drawable.StateSet 辅助；§31.7 C 档 lib POJO）。
 */
public final class StateSet {
    public static final int[] WILD_CARD = new int[0];

    private StateSet() {
    }

    public static boolean isWildcard(int[] stateSetOrSpec) {
        return stateSetOrSpec == null || stateSetOrSpec.length == 0;
    }

    public static boolean stateMatches(int[] stateSpec, int[] stateSet) {
        if (isWildcard(stateSpec)) return true;
        if (stateSet == null) return false;
        final int stateSpecSize = stateSpec.length;
        final int stateSetSize = stateSet.length;
        for (int i = 0; i < stateSpecSize; i++) {
            int stateSpecState = stateSpec[i];
            if (stateSpecState == 0) {
                // AOSP：0 为状态表结尾哨兵。
                return true;
            }
            final boolean mustMatch;
            if (stateSpecState > 0) {
                mustMatch = true;
            } else {
                // AOSP 约定：负值表示该状态必须“不存在”
                // （selector 里 android:state_selected="false" 编译为 -state_selected）。
                stateSpecState = -stateSpecState;
                mustMatch = false;
            }
            boolean found = false;
            for (int j = 0; j < stateSetSize; j++) {
                final int state = stateSet[j];
                if (state == 0) break;
                if (state == stateSpecState) {
                    found = true;
                    break;
                }
            }
            if (mustMatch != found) return false;
        }
        return true;
    }
}
