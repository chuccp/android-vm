package android.graphics;

/**
 * Guest 侧 android.graphics.RenderNode（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class RenderNode {

    public RenderNode() {
    }

    public RenderNode(java.lang.String a0) {
    }

    public android.graphics.RecordingCanvas beginRecording(int a0, int a1) {
        return null;
    }

    public android.graphics.RecordingCanvas beginRecording() {
        return null;
    }

    public void endRecording() {
    }

    public void discardDisplayList() {
    }

    public boolean hasDisplayList() {
        return false;
    }

    public boolean hasIdentityMatrix() {
        return false;
    }

    public void getMatrix(android.graphics.Matrix a0) {
    }

    public void getInverseMatrix(android.graphics.Matrix a0) {
    }

    public boolean setUseCompositingLayer(boolean a0, android.graphics.Paint a1) {
        return false;
    }

    public boolean getUseCompositingLayer() {
        return false;
    }

    public boolean setClipRect(android.graphics.Rect a0) {
        return false;
    }

    public boolean setClipToBounds(boolean a0) {
        return false;
    }

    public boolean getClipToBounds() {
        return false;
    }

    public boolean setProjectBackwards(boolean a0) {
        return false;
    }

    public boolean setProjectionReceiver(boolean a0) {
        return false;
    }

    public boolean setOutline(android.graphics.Outline a0) {
        return false;
    }

    public boolean hasShadow() {
        return false;
    }

    public boolean setSpotShadowColor(int a0) {
        return false;
    }

    public int getSpotShadowColor() {
        return 0;
    }

    public boolean setAmbientShadowColor(int a0) {
        return false;
    }

    public int getAmbientShadowColor() {
        return 0;
    }

    public boolean setClipToOutline(boolean a0) {
        return false;
    }

    public boolean getClipToOutline() {
        return false;
    }

    public boolean setAlpha(float a0) {
        return false;
    }

    public boolean setRenderEffect(android.graphics.RenderEffect a0) {
        return false;
    }

    public float getAlpha() {
        return 0.0f;
    }

    public boolean setHasOverlappingRendering(boolean a0) {
        return false;
    }

    public boolean hasOverlappingRendering() {
        return false;
    }

    public boolean setElevation(float a0) {
        return false;
    }

    public float getElevation() {
        return 0.0f;
    }

    public boolean setTranslationX(float a0) {
        return false;
    }

    public float getTranslationX() {
        return 0.0f;
    }

    public boolean setTranslationY(float a0) {
        return false;
    }

    public float getTranslationY() {
        return 0.0f;
    }

    public boolean setTranslationZ(float a0) {
        return false;
    }

    public float getTranslationZ() {
        return 0.0f;
    }

    public boolean setRotationZ(float a0) {
        return false;
    }

    public float getRotationZ() {
        return 0.0f;
    }

    public boolean setRotationX(float a0) {
        return false;
    }

    public float getRotationX() {
        return 0.0f;
    }

    public boolean setRotationY(float a0) {
        return false;
    }

    public float getRotationY() {
        return 0.0f;
    }

    public boolean setScaleX(float a0) {
        return false;
    }

    public float getScaleX() {
        return 0.0f;
    }

    public boolean setScaleY(float a0) {
        return false;
    }

    public float getScaleY() {
        return 0.0f;
    }

    public boolean setPivotX(float a0) {
        return false;
    }

    public float getPivotX() {
        return 0.0f;
    }

    public boolean setPivotY(float a0) {
        return false;
    }

    public float getPivotY() {
        return 0.0f;
    }

    public boolean isPivotExplicitlySet() {
        return false;
    }

    public boolean resetPivot() {
        return false;
    }

    public boolean setCameraDistance(float a0) {
        return false;
    }

    public float getCameraDistance() {
        return 0.0f;
    }

    public int getLeft() {
        return 0;
    }

    public int getTop() {
        return 0;
    }

    public int getRight() {
        return 0;
    }

    public int getBottom() {
        return 0;
    }

    public int getWidth() {
        return 0;
    }

    public int getHeight() {
        return 0;
    }

    public boolean setPosition(int a0, int a1, int a2, int a3) {
        return false;
    }

    public boolean setPosition(android.graphics.Rect a0) {
        return false;
    }

    public boolean offsetLeftAndRight(int a0) {
        return false;
    }

    public boolean offsetTopAndBottom(int a0) {
        return false;
    }

    public long computeApproximateMemoryUsage() {
        return 0L;
    }

    public boolean setForceDarkAllowed(boolean a0) {
        return false;
    }

    public boolean isForceDarkAllowed() {
        return false;
    }

    public long getUniqueId() {
        return 0L;
    }
}
