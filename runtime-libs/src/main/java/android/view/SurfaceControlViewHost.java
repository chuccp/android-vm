package android.view;

import android.content.Context;
import android.content.res.Configuration;
import android.os.IBinder;
import android.os.Parcel;
import android.os.Parcelable;
import android.window.InputTransferToken;

/** Hosts a guest view hierarchy on its own virtual surface-control layer. */
public class SurfaceControlViewHost implements AttachedSurfaceControl {
    private final Context context;
    private final Display display;
    private final Object inputToken;
    private LayoutParams layoutParams;
    private View view;
    private SurfaceControl surfaceControl;
    private boolean released;

    public SurfaceControlViewHost(Context context, Display display, IBinder hostToken) {
        if (context == null) throw new NullPointerException("context");
        if (display == null) throw new NullPointerException("display");
        this.context = context;
        this.display = display;
        this.inputToken = hostToken;
        this.layoutParams = new LayoutParams(0, 0, false);
        this.surfaceControl = new SurfaceControl.Builder()
                .setName("SurfaceControlViewHost")
                .build();
    }

    public SurfaceControlViewHost(Context context, Display display,
                                  InputTransferToken inputTransferToken) {
        this(context, display, (IBinder) null);
    }

    public void setView(View view, int width, int height) {
        setView(view, new LayoutParams(width, height, view != null && view.isFocusable()));
    }

    public void setView(View value, LayoutParams params) {
        if (released) throw new IllegalStateException("Host has been released");
        if (value == null) throw new NullPointerException("view");
        if (params == null) throw new NullPointerException("attrs");
        view = value;
        layoutParams = new LayoutParams(params.width, params.height, params.focusable);
        layoutParams.setTitle(params.title);
        relayout(layoutParams);
    }

    public View getView() { return view; }
    public LayoutParams getLayoutParams() { return layoutParams; }

    public void relayout(LayoutParams params) {
        if (params == null) throw new NullPointerException("attrs");
        layoutParams = params;
        if (view != null) {
            int widthSpec = View.MeasureSpec.makeMeasureSpec(Math.max(0, params.width),
                    params.width == 0 ? View.MeasureSpec.UNSPECIFIED : View.MeasureSpec.EXACTLY);
            int heightSpec = View.MeasureSpec.makeMeasureSpec(Math.max(0, params.height),
                    params.height == 0 ? View.MeasureSpec.UNSPECIFIED : View.MeasureSpec.EXACTLY);
            view.measure(widthSpec, heightSpec);
            view.layout(0, 0, view.getMeasuredWidth(), view.getMeasuredHeight());
        }
    }

    public void relayout(int width, int height) {
        relayout(new LayoutParams(width, height, layoutParams.focusable));
    }

    public SurfacePackage getSurfacePackage() {
        if (released) return null;
        return new SurfacePackage(surfaceControl, inputToken);
    }

    public void release() {
        if (released) return;
        released = true;
        view = null;
        surfaceControl.release();
    }

    public boolean transferTouchGestureToHost() {
        return !released && view != null && view.isFocusable();
    }

    @Override public boolean applyTransactionOnDraw(SurfaceControl.Transaction transaction) {
        if (released || transaction == null) return false;
        transaction.apply();
        return true;
    }

    @Override public SurfaceControl.Transaction buildReparentTransaction(SurfaceControl child) {
        SurfaceControl.Transaction transaction = new SurfaceControl.Transaction();
        return transaction.reparent(child, surfaceControl);
    }

    public static class LayoutParams {
        private final int width;
        private final int height;
        private final boolean focusable;
        private String title = "";

        public LayoutParams(int width, int height, boolean focusable) {
            if (width < 0 || height < 0) {
                throw new IllegalArgumentException("Dimensions must be non-negative");
            }
            this.width = width;
            this.height = height;
            this.focusable = focusable;
        }
        public int getWidth() { return width; }
        public int getHeight() { return height; }
        public boolean isFocusable() { return focusable; }
        public String getTitle() { return title; }
        public void setTitle(String title) { this.title = title == null ? "" : title; }
    }

    public static final class SurfacePackage implements Parcelable {
        private SurfaceControl surfaceControl;
        private final Object inputToken;
        private boolean released;
        private Configuration configuration;
        private boolean detached;

        SurfacePackage(SurfaceControl surfaceControl, Object inputToken) {
            this.surfaceControl = surfaceControl;
            this.inputToken = inputToken;
        }

        public SurfacePackage(SurfacePackage other) {
            if (other == null) throw new NullPointerException("other");
            surfaceControl = other.surfaceControl;
            inputToken = other.inputToken;
        }

        private SurfacePackage(Parcel in) {
            surfaceControl = in.readParcelable(SurfaceControl.class.getClassLoader());
            inputToken = null;
            released = in.readInt() != 0;
        }

        public SurfaceControl getSurfaceControl() { return surfaceControl; }
        public InputTransferToken getInputTransferToken() { return null; }
        public void notifyConfigurationChanged(Configuration configuration) {
            this.configuration = configuration == null ? null
                    : new Configuration(configuration);
        }
        public void notifyDetachedFromWindow() {
            detached = true;
        }
        public void release() {
            if (!released && surfaceControl != null) surfaceControl.release();
            released = true;
        }
        @Override public int describeContents() { return 0; }
        @Override public void writeToParcel(Parcel out, int flags) {
            out.writeParcelable(surfaceControl, flags);
            out.writeInt(released ? 1 : 0);
        }
        @Override public String toString() {
            return "SurfacePackage{surfaceControl=" + surfaceControl
                    + ", released=" + released + '}';
        }
        public static final Parcelable.Creator<SurfacePackage> CREATOR =
                new Parcelable.Creator<SurfacePackage>() {
                    @Override public SurfacePackage createFromParcel(Parcel in) {
                        return new SurfacePackage(in);
                    }
                    @Override public SurfacePackage[] newArray(int size) {
                        return new SurfacePackage[size];
                    }
                };
    }
}
