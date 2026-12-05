package android.view;

import android.content.Context;
import android.util.AttributeSet;
import android.util.Log;
import android.view.LayoutInflater;

/**
 * android.view.ViewStub（AOSP 公开面）。
 *
 * <p>懒加载占位 View；真实 inflate 由布局桥接/宿主物化负责。当前保留
 * 构造、layout/inflatedId 与 inflate 接口，避免 material 控件构造期
 * NoClassDefFound（ZHFloatAdFloatView 等）。
 */
public final class ViewStub extends View {

    public interface OnInflateListener {
        void onInflate(ViewStub stub, View inflated);
    }

    private int mInflatedId = NO_ID;
    private int mLayoutResource;
    private OnInflateListener mInflateListener;
    private View mInflatedView;
    private boolean mInflated;

    public ViewStub(Context context) {
        super(context);
    }

    public ViewStub(Context context, int layoutResource) {
        super(context);
        mLayoutResource = layoutResource;
    }

    public ViewStub(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public ViewStub(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public int getInflatedId() {
        return mInflatedId;
    }

    public void setInflatedId(int inflatedId) {
        mInflatedId = inflatedId;
    }

    public int getLayoutResource() {
        return mLayoutResource;
    }

    public void setLayoutResource(int layoutResource) {
        mLayoutResource = layoutResource;
    }

    public void setOnInflateListener(OnInflateListener listener) {
        mInflateListener = listener;
    }

    @Override
    public void setVisibility(int visibility) {
        if (visibility == VISIBLE || visibility == INVISIBLE) {
            Log.i("DexVmViewStub", "setVisibility resource=" + mLayoutResource);
            setVisibility(inflate(), visibility);
            Log.i("DexVmViewStub", "setVisibility complete");
            return;
        }
        super.setVisibility(visibility);
    }

    public View inflate() {
        Log.i("DexVmViewStub", "inflate enter resource=" + mLayoutResource);
        if (mInflatedView != null) return mInflatedView;
        if (mLayoutResource == 0) {
            throw new IllegalArgumentException("ViewStub must have a valid layoutResource");
        }
        ViewParent parent = getParent();
        if (!(parent instanceof ViewGroup)) {
            throw new IllegalStateException("ViewStub must have a non-null ViewGroup viewParent");
        }
        ViewGroup group = (ViewGroup) parent;
        Log.i("DexVmViewStub", "inflate layout begin");
        View inflated = LayoutInflater.from(getContext())
                .inflate(mLayoutResource, group, false);
        Log.i("DexVmViewStub", "inflate layout complete");
        mInflated = true;
        mInflatedView = inflated;
        if (mInflatedId != NO_ID) inflated.setId(mInflatedId);
        int index = group.indexOfChild(this);
        group.removeViewInLayout(this);
        Log.i("DexVmViewStub", "inflate remove complete");
        group.addView(inflated, index);
        Log.i("DexVmViewStub", "inflate add complete");
        if (mInflateListener != null) mInflateListener.onInflate(this, inflated);
        return inflated;
    }

    private static void setVisibility(View view, int visibility) {
        view.setVisibility(visibility);
    }
}
