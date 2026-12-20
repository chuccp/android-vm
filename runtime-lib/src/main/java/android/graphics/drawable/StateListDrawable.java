package android.graphics.drawable;

import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Rect;

/**
 * Guest 侧 android.graphics.drawable.StateListDrawable（lib owner）。
 *
 * <p>按状态集选择子 drawable：条目按加入顺序匹配，第一条命中的生效（AOSP 语义），
 * {@code new int[0]} 是通配条目。{@code View.setBackground} 会对 stateful 的
 * drawable 调 {@code setState(getDrawableState())}，因此 view 的 selected/pressed
 * 变化会真实反映到 {@link #getCurrent()}。
 *
 * <p>绘制仍交给当前子 drawable；本类不落像素。
 */
public class StateListDrawable extends Drawable {

    private int[][] mStateSpecs = new int[10][];
    private Drawable[] mDrawables = new Drawable[10];
    private int mNumStates;
    private int mCurrentIndex = -1;

    public StateListDrawable() {
    }

    /** AOSP 同形：追加一条“状态集 -> drawable”映射。 */
    public void addState(int[] stateSet, Drawable drawable) {
        if (drawable == null) return;
        ensureCapacity(mNumStates + 1);
        mStateSpecs[mNumStates] = stateSet == null ? StateSet.WILD_CARD : stateSet;
        mDrawables[mNumStates] = drawable;
        mNumStates++;
        mCurrentIndex = -1;
        drawable.setCallback(getCallback());
        drawable.setVisible(isVisible(), true);
    }

    private void ensureCapacity(int size) {
        if (size <= mStateSpecs.length) return;
        int capacity = Math.max(size, mStateSpecs.length * 2);
        int[][] specs = new int[capacity][];
        Drawable[] drawables = new Drawable[capacity];
        System.arraycopy(mStateSpecs, 0, specs, 0, mNumStates);
        System.arraycopy(mDrawables, 0, drawables, 0, mNumStates);
        mStateSpecs = specs;
        mDrawables = drawables;
    }

    @Override
    public boolean isStateful() {
        if (mNumStates > 1) return true;
        for (int i = 0; i < mNumStates; i++) {
            Drawable drawable = mDrawables[i];
            if (drawable != null && drawable.isStateful()) return true;
        }
        return false;
    }

    @Override
    public boolean setState(int[] stateSet) {
        boolean changed = super.setState(stateSet);
        int previous = mCurrentIndex;
        mCurrentIndex = indexOfState(stateSet);
        return changed || previous != mCurrentIndex;
    }

    private int indexOfState(int[] stateSet) {
        for (int i = 0; i < mNumStates; i++) {
            if (StateSet.stateMatches(mStateSpecs[i], stateSet)) return i;
        }
        return -1;
    }

    /** AOSP 同形：当前命中的 drawable（无命中返回 null）。 */
    @Override
    public Drawable getCurrent() {
        if (mCurrentIndex < 0) mCurrentIndex = indexOfState(getState());
        return mCurrentIndex >= 0 ? mDrawables[mCurrentIndex] : null;
    }

    @Override
    public void draw(Canvas canvas) {
        Drawable current = getCurrent();
        if (current == null) return;
        current.setBounds(getBounds());
        current.draw(canvas);
    }

    @Override
    public void setAlpha(int alpha) {
        super.setAlpha(alpha);
        for (int i = 0; i < mNumStates; i++) {
            if (mDrawables[i] != null) mDrawables[i].setAlpha(alpha);
        }
    }

    @Override
    public void setColorFilter(ColorFilter colorFilter) {
        super.setColorFilter(colorFilter);
        for (int i = 0; i < mNumStates; i++) {
            if (mDrawables[i] != null) mDrawables[i].setColorFilter(colorFilter);
        }
    }

    @Override
    public int getIntrinsicWidth() {
        Drawable current = getCurrent();
        return current != null ? current.getIntrinsicWidth() : -1;
    }

    @Override
    public int getIntrinsicHeight() {
        Drawable current = getCurrent();
        return current != null ? current.getIntrinsicHeight() : -1;
    }

    @Override
    public int getMinimumWidth() {
        Drawable current = getCurrent();
        return current != null ? current.getMinimumWidth() : 0;
    }

    @Override
    public int getMinimumHeight() {
        Drawable current = getCurrent();
        return current != null ? current.getMinimumHeight() : 0;
    }

    @Override
    public int getOpacity() {
        Drawable current = getCurrent();
        return current != null ? current.getOpacity() : android.graphics.PixelFormat.TRANSLUCENT;
    }

    @Override
    protected void onBoundsChange(Rect bounds) {
        Drawable current = getCurrent();
        if (current != null) current.setBounds(bounds);
    }

    public int getStateCount() {
        return mNumStates;
    }

    public Drawable getStateDrawable(int index) {
        return index >= 0 && index < mNumStates ? mDrawables[index] : null;
    }

    public int getStateDrawableIndex(int[] stateSet) {
        return indexOfState(stateSet);
    }

    /** AOSP 同形：本类状态自持，mutate 返回自身。 */
    @Override
    public Drawable mutate() {
        return this;
    }

    /**
     * AOSP 同形：常量态面。本 VM 不做跨 drawable 的 ConstantState 复用，
     * 保持 null 语义（newDrawable 面不参与渲染）。
     */
    @Override
    public ConstantState getConstantState() {
        return null;
    }
}
