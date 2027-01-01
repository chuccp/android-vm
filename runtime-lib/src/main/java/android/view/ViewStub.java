package android.view;

import android.content.Context;
import android.graphics.Canvas;
import android.util.AttributeSet;

import java.lang.ref.WeakReference;

/**
 * AOSP 语义的 ViewStub：延迟 inflate 占位视图。
 *
 * <p>布局 XML 中 &lt;ViewStub android:layout="@layout/..."&gt; 在 AOSP 中会实例化
 * android.view.ViewStub；调用 inflate() 时用 LayoutInflater 展开目标布局，并在父
 * ViewGroup 中用展开结果替换自身，随后回调 OnInflateListener。此前 runtime-lib
 * 缺该类，inflater 对未知 tag 会退化成 LinearLayout，导致 DataBinding 的
 * ViewStubProxy 调用 setLayoutResource/inflate 时解析不到真实类而抛
 * NoClassDefFoundError（被反射包装为 InvocationTargetException）。
 */
public final class ViewStub extends View {
    public interface OnInflateListener {
        void onInflate(ViewStub stub, View inflated);
    }

    private int mLayoutResource = 0;
    private int mInflatedId = NO_ID;
    private WeakReference<View> mInflatedViewRef;
    private LayoutInflater mInflater;
    private OnInflateListener mInflateListener;

    public ViewStub(Context context) {
        this(context, null);
    }

    public ViewStub(Context context, int layoutResource) {
        this(context, null);
        mLayoutResource = layoutResource;
    }

    public ViewStub(Context context, AttributeSet attrs) {
        this(context, attrs, 0);
    }

    public ViewStub(Context context, AttributeSet attrs, int defStyleAttr) {
        this(context, attrs, defStyleAttr, 0);
    }

    public ViewStub(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
        setVisibility(GONE);
        setWillNotDraw(true);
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

    public void setLayoutInflater(LayoutInflater inflater) {
        mInflater = inflater;
    }

    public LayoutInflater getLayoutInflater() {
        return mInflater;
    }

    public void setOnInflateListener(OnInflateListener listener) {
        mInflateListener = listener;
    }

    @Override
    public void setVisibility(int visibility) {
        if (mInflatedViewRef != null) {
            View view = mInflatedViewRef.get();
            if (view != null) {
                view.setVisibility(visibility);
            } else {
                throw new IllegalStateException("setVisibility called on un-referenced view");
            }
        } else if (visibility == VISIBLE) {
            inflate();
        } else {
            super.setVisibility(visibility);
        }
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        setMeasuredDimension(0, 0);
    }

    @Override
    public void draw(Canvas canvas) {
        // 未展开前不绘制任何内容（AOSP 同形）。
    }

    @Override
    protected void dispatchDraw(Canvas canvas) {
        // 未展开前不绘制子项（AOSP 同形）。
    }

    public View inflate() {
        return inflate(null, false);
    }

    /**
     * 展开占位布局并在父容器中原位替换自己。
     * parent 参数仅为 AOSP 公开签名兼容，实际以当前 getParent() 为准。
     */
    public View inflate(View parent, boolean attach) {
        final ViewParent viewParent = getParent();
        if (viewParent == null || !(viewParent instanceof ViewGroup)) {
            throw new IllegalArgumentException("ViewStub must have a valid ViewGroup parent");
        }
        if (mLayoutResource == 0) {
            throw new IllegalArgumentException("Given a null ViewStub");
        }
        final ViewGroup parentViewGroup = (ViewGroup) viewParent;
        final LayoutInflater factory =
                mInflater != null ? mInflater : LayoutInflater.from(mContext);
        final View view = factory.inflate(mLayoutResource, parentViewGroup, false);
        if (mInflatedId != NO_ID) {
            view.setId(mInflatedId);
        }
        final int index = parentViewGroup.indexOfChild(this);
        parentViewGroup.removeViewInLayout(this);
        final ViewGroup.LayoutParams layoutParams = getLayoutParams();
        if (layoutParams != null) {
            parentViewGroup.addView(view, index, layoutParams);
        } else {
            parentViewGroup.addView(view, index);
        }
        mInflatedViewRef = new WeakReference<View>(view);
        if (mInflateListener != null) {
            mInflateListener.onInflate(this, view);
        }
        return view;
    }

    public View getInflatedView() {
        return mInflatedViewRef != null ? mInflatedViewRef.get() : null;
    }
}
