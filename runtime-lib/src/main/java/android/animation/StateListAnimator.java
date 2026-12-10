package android.animation;

import java.util.ArrayList;

/**
 * Selects and starts an Animator for the first matching View state.
 */
public class StateListAnimator {
    private final ArrayList<int[]> mSpecs = new ArrayList<int[]>();
    private final ArrayList<Animator> mAnimators = new ArrayList<Animator>();
    private Animator mCurrent;
    private Object mTarget;

    public StateListAnimator() {
    }

    public void addState(int[] specs, Animator animator) {
        mSpecs.add(specs);
        mAnimators.add(animator);
    }

    public void setState(int[] state) {
        for (int i = 0; i < mSpecs.size(); i++) {
            if (!matches(mSpecs.get(i), state)) {
                continue;
            }
            Animator next = mAnimators.get(i);
            if (next == mCurrent) {
                return;
            }
            if (mCurrent != null) {
                mCurrent.cancel();
            }
            mCurrent = next;
            if (mCurrent != null) {
                if (mTarget != null) {
                    mCurrent.setTarget(mTarget);
                }
                mCurrent.start();
            }
            return;
        }
        if (mCurrent != null) {
            mCurrent.cancel();
            mCurrent = null;
        }
    }

    public void jumpToCurrentState() {
        if (mCurrent != null) {
            mCurrent.end();
        }
    }

    public void setTarget(Object target) {
        mTarget = target;
    }

    private static boolean matches(int[] specs, int[] state) {
        if (specs == null || specs.length == 0) {
            return true;
        }
        if (state == null) {
            return false;
        }
        for (int spec : specs) {
            boolean found = false;
            for (int current : state) {
                if (spec == current) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                return false;
            }
        }
        return true;
    }
}
