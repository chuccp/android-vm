package android.view;

import android.content.Context;
import android.util.AttributeSet;

import org.xmlpull.v1.XmlPullParser;

/**
 * Minimal Android platform LayoutInflater surface for guest apps.
 * The platform implementation is VmLayoutInflater; resource XML inflation is
 * delegated to the VM layout engine via VmLayoutHost.
 */
public abstract class LayoutInflater {
    public interface Factory {
        View onCreateView(String name, Context context, AttributeSet attrs);
    }

    public interface Factory2 extends Factory {
        View onCreateView(View parent, String name, Context context, AttributeSet attrs);
    }

    public interface Filter {
        boolean onLoadClass(Class clazz);
    }

    protected final Context mContext;
    protected Factory mFactory;
    protected Factory2 mFactory2;
    private Filter mFilter;
    // AOSP 语义：cloneInContext 复制 mFactory/mFactory2，但不复制该标志，
    // 克隆出的 inflater 仍允许再安装一层 Factory（零权限等场景会二次 setFactory2）。
    private boolean mFactorySet;

    protected LayoutInflater(Context context) {
        mContext = context;
    }

    protected LayoutInflater(LayoutInflater original, Context newContext) {
        mContext = newContext;
        mFactory = original.mFactory;
        mFactory2 = original.mFactory2;
        mFilter = original.mFilter;
    }

    public static LayoutInflater from(Context context) {
        LayoutInflater inflater =
                (LayoutInflater) context.getSystemService(Context.LAYOUT_INFLATER_SERVICE);
        if (inflater == null) {
            throw new AssertionError("LayoutInflater not found.");
        }
        return inflater;
    }

    public abstract LayoutInflater cloneInContext(Context newContext);

    public Context getContext() {
        return mContext;
    }

    public final Factory getFactory() {
        return mFactory;
    }

    public final Factory2 getFactory2() {
        return mFactory2;
    }

    public void setFactory(Factory factory) {
        if (mFactorySet) {
            throw new IllegalStateException("A factory has already been set on this LayoutInflater");
        }
        if (factory == null) {
            throw new NullPointerException("Given factory can not be null");
        }
        mFactorySet = true;
        if (factory instanceof Factory2) {
            mFactory = factory;
            mFactory2 = (Factory2) factory;
        } else {
            mFactory = factory;
            mFactory2 = null;
        }
    }

    public void setFactory2(Factory2 factory) {
        if (mFactorySet) {
            throw new IllegalStateException("A factory has already been set on this LayoutInflater");
        }
        if (factory == null) {
            throw new NullPointerException("Given factory can not be null");
        }
        mFactorySet = true;
        if (mFactory == null) {
            mFactory = factory;
        }
        mFactory2 = factory;
    }

    public Filter getFilter() {
        return mFilter;
    }

    public void setFilter(Filter filter) {
        mFilter = filter;
    }

    public View inflate(int resource, ViewGroup root) {
        return inflate(resource, root, root != null);
    }

    public View inflate(XmlPullParser parser, ViewGroup root) {
        return inflate(parser, root, root != null);
    }

    public View inflate(int resource, ViewGroup root, boolean attachToRoot) {
        // AOSP：inflate 是 LayoutInflater 基类上的具体实现；自定义子类
        // （如异步 inflater）只覆写 cloneInContext/onCreateView，仍继承
        // 基类 inflate 并经由自身 Factory/onCreateView 链创建视图。
        return VmLayoutHost.inflate(this, resource, root, attachToRoot);
    }

    public View inflate(XmlPullParser parser, ViewGroup root, boolean attachToRoot) {
        throw new UnsupportedOperationException("LayoutInflater.inflate(XmlPullParser) not implemented");
    }

    public final View createView(String name, String prefix, AttributeSet attrs)
            throws ClassNotFoundException, InflateException {
        return onCreateView(name, attrs);
    }

    public final View createView(Context viewContext, String name, String prefix, AttributeSet attrs)
            throws ClassNotFoundException, InflateException {
        return onCreateView(viewContext, null, name, attrs);
    }

    protected View onCreateView(String name, AttributeSet attrs) throws ClassNotFoundException {
        return createView(name, "android.view.", attrs);
    }

    protected View onCreateView(View parent, String name, AttributeSet attrs)
            throws ClassNotFoundException {
        return onCreateView(name, attrs);
    }

    public View onCreateView(Context viewContext, View parent, String name, AttributeSet attrs)
            throws ClassNotFoundException {
        return onCreateView(parent, name, attrs);
    }
}
