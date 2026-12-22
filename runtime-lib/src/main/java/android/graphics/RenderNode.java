package android.graphics;

/**
 * Guest 侧 android.graphics.RenderNode（AOSP 公开面补齐）。
 *
 * <p>语义：每个 RenderNode 持有一份 VM 侧显示列表（native 录制 Canvas +
 * 命令流）。beginRecording() 返回绑定该显示列表的 RecordingCanvas，endRecording
 * 冻结命令，Canvas.drawRenderNode 按节点位置/位移/缩放/透明度/裁剪回放到上层
 * 画布命令流（与 AOSP HWUI 的 RenderNode 合成语义一致）。
 */
public final class RenderNode {

    private long mNativePtr;
    /** 显示列表录制/绘制属性（native 回放时按字段名读取）。 */
    private int mLeft;
    private int mTop;
    private int mRight;
    private int mBottom;
    private float mAlpha = 1.0f;
    private float mTranslationX;
    private float mTranslationY;
    private float mTranslationZ;
    private float mRotationX;
    private float mRotationY;
    private float mRotationZ;
    private float mScaleX = 1.0f;
    private float mScaleY = 1.0f;
    private float mPivotX;
    private float mPivotY;
    private boolean mPivotSet;
    private boolean mClipToBounds;
    private boolean mClipSet;
    private int mClipLeft;
    private int mClipTop;
    private int mClipRight;
    private int mClipBottom;
    private boolean mHasOverlappingRendering = true;
    private boolean mUseCompositingLayer;
    private boolean mClipToOutline;
    private boolean mForceDarkAllowed = true;
    private float mElevation;
    private float mCameraDistance;
    private int mSpotShadowColor;
    private int mAmbientShadowColor;
    private long mUniqueId;

    public RenderNode() {
        nativeInit();
    }

    public RenderNode(String name) {
        nativeInit();
    }

    private native void nativeInit();

    private native void nativeSyncState();

    public native RecordingCanvas beginRecording(int width, int height);

    public native RecordingCanvas beginRecording();

    public native void endRecording();

    public native void discardDisplayList();

    public native boolean hasDisplayList();

    public boolean hasIdentityMatrix() {
        return mTranslationX == 0.0f && mTranslationY == 0.0f && mRotationX == 0.0f
                && mRotationY == 0.0f && mRotationZ == 0.0f
                && mScaleX == 1.0f && mScaleY == 1.0f;
    }

    public void getMatrix(Matrix out) {
        // 显示列表回放由宿主按节点属性处理；矩阵查询保持恒等（不伪造投影）。
    }

    public void getInverseMatrix(Matrix out) {
    }

    public boolean setUseCompositingLayer(boolean use, Paint paint) {
        boolean changed = mUseCompositingLayer != use;
        mUseCompositingLayer = use;
        return changed;
    }

    public boolean getUseCompositingLayer() {
        return mUseCompositingLayer;
    }

    public boolean setClipRect(Rect rect) {
        if (rect == null) {
            boolean changed = mClipSet;
            mClipSet = false;
            nativeSyncState();
            return changed;
        }
        boolean changed = !mClipSet || mClipLeft != rect.left || mClipTop != rect.top
                || mClipRight != rect.right || mClipBottom != rect.bottom;
        mClipSet = true;
        mClipLeft = rect.left;
        mClipTop = rect.top;
        mClipRight = rect.right;
        mClipBottom = rect.bottom;
        nativeSyncState();
        return changed;
    }

    public boolean setClipToBounds(boolean clip) {
        boolean changed = mClipToBounds != clip;
        mClipToBounds = clip;
        nativeSyncState();
        return changed;
    }

    public boolean getClipToBounds() {
        return mClipToBounds;
    }

    public boolean setProjectBackwards(boolean shouldProject) {
        return false;
    }

    public boolean setProjectionReceiver(boolean shouldReceive) {
        return false;
    }

    public boolean setOutline(Outline outline) {
        return true;
    }

    public boolean hasShadow() {
        return false;
    }

    public boolean setSpotShadowColor(int color) {
        boolean changed = mSpotShadowColor != color;
        mSpotShadowColor = color;
        return changed;
    }

    public int getSpotShadowColor() {
        return mSpotShadowColor;
    }

    public boolean setAmbientShadowColor(int color) {
        boolean changed = mAmbientShadowColor != color;
        mAmbientShadowColor = color;
        return changed;
    }

    public int getAmbientShadowColor() {
        return mAmbientShadowColor;
    }

    public boolean setClipToOutline(boolean clip) {
        boolean changed = mClipToOutline != clip;
        mClipToOutline = clip;
        return changed;
    }

    public boolean getClipToOutline() {
        return mClipToOutline;
    }

    public boolean setAlpha(float alpha) {
        float clamped = alpha < 0.0f ? 0.0f : (alpha > 1.0f ? 1.0f : alpha);
        boolean changed = mAlpha != clamped;
        mAlpha = clamped;
        nativeSyncState();
        return changed;
    }

    public boolean setRenderEffect(RenderEffect effect) {
        return false;
    }

    public float getAlpha() {
        return mAlpha;
    }

    public boolean setHasOverlappingRendering(boolean hasOverlapping) {
        boolean changed = mHasOverlappingRendering != hasOverlapping;
        mHasOverlappingRendering = hasOverlapping;
        return changed;
    }

    public boolean hasOverlappingRendering() {
        return mHasOverlappingRendering;
    }

    public boolean setElevation(float lift) {
        boolean changed = mElevation != lift;
        mElevation = lift;
        return changed;
    }

    public float getElevation() {
        return mElevation;
    }

    public boolean setTranslationX(float translationX) {
        boolean changed = mTranslationX != translationX;
        mTranslationX = translationX;
        nativeSyncState();
        return changed;
    }

    public float getTranslationX() {
        return mTranslationX;
    }

    public boolean setTranslationY(float translationY) {
        boolean changed = mTranslationY != translationY;
        mTranslationY = translationY;
        nativeSyncState();
        return changed;
    }

    public float getTranslationY() {
        return mTranslationY;
    }

    public boolean setTranslationZ(float translationZ) {
        boolean changed = mTranslationZ != translationZ;
        mTranslationZ = translationZ;
        return changed;
    }

    public float getTranslationZ() {
        return mTranslationZ;
    }

    public boolean setRotationZ(float rotation) {
        boolean changed = mRotationZ != rotation;
        mRotationZ = rotation;
        nativeSyncState();
        return changed;
    }

    public float getRotationZ() {
        return mRotationZ;
    }

    public boolean setRotationX(float rotationX) {
        boolean changed = mRotationX != rotationX;
        mRotationX = rotationX;
        return changed;
    }

    public float getRotationX() {
        return mRotationX;
    }

    public boolean setRotationY(float rotationY) {
        boolean changed = mRotationY != rotationY;
        mRotationY = rotationY;
        return changed;
    }

    public float getRotationY() {
        return mRotationY;
    }

    public boolean setScaleX(float scaleX) {
        boolean changed = mScaleX != scaleX;
        mScaleX = scaleX;
        nativeSyncState();
        return changed;
    }

    public float getScaleX() {
        return mScaleX;
    }

    public boolean setScaleY(float scaleY) {
        boolean changed = mScaleY != scaleY;
        mScaleY = scaleY;
        nativeSyncState();
        return changed;
    }

    public float getScaleY() {
        return mScaleY;
    }

    public boolean setPivotX(float pivotX) {
        boolean changed = !mPivotSet || mPivotX != pivotX;
        mPivotX = pivotX;
        mPivotSet = true;
        nativeSyncState();
        return changed;
    }

    public float getPivotX() {
        return mPivotX;
    }

    public boolean setPivotY(float pivotY) {
        boolean changed = !mPivotSet || mPivotY != pivotY;
        mPivotY = pivotY;
        mPivotSet = true;
        nativeSyncState();
        return changed;
    }

    public float getPivotY() {
        return mPivotY;
    }

    public boolean isPivotExplicitlySet() {
        return mPivotSet;
    }

    public boolean resetPivot() {
        boolean changed = mPivotSet || mPivotX != 0.0f || mPivotY != 0.0f;
        mPivotSet = false;
        mPivotX = 0.0f;
        mPivotY = 0.0f;
        nativeSyncState();
        return changed;
    }

    public boolean setCameraDistance(float distance) {
        boolean changed = mCameraDistance != distance;
        mCameraDistance = distance;
        return changed;
    }

    public float getCameraDistance() {
        return mCameraDistance;
    }

    public int getLeft() {
        return mLeft;
    }

    public int getTop() {
        return mTop;
    }

    public int getRight() {
        return mRight;
    }

    public int getBottom() {
        return mBottom;
    }

    public int getWidth() {
        return mRight - mLeft;
    }

    public int getHeight() {
        return mBottom - mTop;
    }

    public boolean setPosition(int left, int top, int right, int bottom) {
        boolean changed = mLeft != left || mTop != top || mRight != right || mBottom != bottom;
        mLeft = left;
        mTop = top;
        mRight = right;
        mBottom = bottom;
        nativeSyncState();
        return changed;
    }

    public boolean setPosition(Rect rect) {
        if (rect == null) return false;
        return setPosition(rect.left, rect.top, rect.right, rect.bottom);
    }

    public boolean offsetLeftAndRight(int offset) {
        mLeft += offset;
        mRight += offset;
        nativeSyncState();
        return true;
    }

    public boolean offsetTopAndBottom(int offset) {
        mTop += offset;
        mBottom += offset;
        nativeSyncState();
        return true;
    }

    public long computeApproximateMemoryUsage() {
        return 0L;
    }

    public boolean setForceDarkAllowed(boolean allowed) {
        boolean changed = mForceDarkAllowed != allowed;
        mForceDarkAllowed = allowed;
        return changed;
    }

    public boolean isForceDarkAllowed() {
        return mForceDarkAllowed;
    }

    public long getUniqueId() {
        return mUniqueId;
    }
}