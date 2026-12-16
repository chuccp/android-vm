package android.util;

/** Framework state-set helpers (View state matching). */
public class StateSet {
    public static final int[] NOTHING = new int[] { 0 };
    public static final int[] WILD_CARD = new int[0];
    public static final int[] VIEW_STATE_IDS = new int[] {
        0x0101009c, 0, 0x0101009d, 1
    };

    public static boolean isWildCard(int[] stateSet) {
        return stateSet == null || stateSet.length == 0 || (stateSet.length == 1 && stateSet[0] == 0);
    }

    public static boolean stateSetMatches(int[] stateSpec, int[] stateSet) {
        if (stateSpec == null) return true;
        int specLen = stateSpec.length;
        for (int i = 0; i < specLen; i++) {
            int spec = stateSpec[i];
            if (spec == 0) return true;
            if (spec > 0) {
                if (!containsState(stateSet, spec)) return false;
            } else {
                if (containsState(stateSet, -spec)) return false;
            }
        }
        return true;
    }

    private static boolean containsState(int[] stateSet, int state) {
        if (stateSet == null) return false;
        for (int s : stateSet) if (s == state) return true;
        return false;
    }

    public static boolean stateSetMatches(int[] stateSpec, int state) {
        if (stateSpec == null) return true;
        for (int spec : stateSpec) {
            if (spec == 0) return true;
            if (spec == state) return spec > 0;
            if (spec == -state) return false;
        }
        return false;
    }

    public static int[] trimStateSet(int[] states, int newSize) {
        if (states.length == newSize) return states;
        int[] trimmed = new int[newSize];
        System.arraycopy(states, 0, trimmed, 0, newSize);
        return trimmed;
    }

    public static int[] addPositiveState(int[] stateSet, int stateToAdd) {
        if (stateSet == null) return new int[] { stateToAdd };
        for (int s : stateSet) if (s == stateToAdd) return stateSet;
        int[] out = new int[stateSet.length + 1];
        System.arraycopy(stateSet, 0, out, 0, stateSet.length);
        out[stateSet.length] = stateToAdd;
        return out;
    }

    public static String dump(int[] state) {
        if (state == null) return "null";
        StringBuilder sb = new StringBuilder(128);
        sb.append('[');
        for (int i = 0; i < state.length; i++) {
            if (i > 0) sb.append(',');
            sb.append(state[i]);
        }
        sb.append(']');
        return sb.toString();
    }
}
