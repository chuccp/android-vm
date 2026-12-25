package android.view;

import android.graphics.Path;
import android.graphics.Point;
import android.graphics.Rect;
import android.os.Parcel;
import android.os.Parcelable;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import java.util.concurrent.Executor;
import java.util.function.Consumer;

/**
 * 显示器（AOSP android.view.Display；§31.7 C 档 lib 骨架——度量面）。
 */
public class Display {
    public static final int DEFAULT_DISPLAY = 0;
    public static final int INVALID_DISPLAY = -1;
    public static final int FLAG_SUPPORTS_PROTECTED_BUFFERS = 1;
    public static final int FLAG_SECURE = 2;
    public static final int FLAG_PRIVATE = 4;
    public static final int FLAG_PRESENTATION = 8;
    public static final int FLAG_ROUND = 16;
    public static final int STATE_UNKNOWN = 0;
    public static final int STATE_OFF = 1;
    public static final int STATE_ON = 2;
    public static final int STATE_DOZE = 3;
    public static final int STATE_DOZE_SUSPEND = 4;
    public static final int STATE_VR = 5;
    public static final int STATE_ON_SUSPEND = 6;
    public static final int FRAME_RATE_CATEGORY_NORMAL = 0;
    public static final int FRAME_RATE_CATEGORY_HIGH = 1;
    public static final int ROTATION_0 = 0;
    public static final int ROTATION_90 = 1;
    public static final int ROTATION_180 = 2;
    public static final int ROTATION_270 = 3;

    private final int mWidth;
    private final int mHeight;
    private final ArrayList<Consumer<Display>> hdrListeners =
            new ArrayList<Consumer<Display>>();

    public Display(int width, int height) {
        this.mWidth = width;
        this.mHeight = height;
    }

    /** AOSP Display.getType()：内置物理/虚拟显示返回 TYPE_UNKNOWN(0) 为默认投影面。 */
    public int getType() {
        return 0;
    }

    /** 当前 guest 窗口宽度（随横竖屏切换实时变化）；构造参数仅作无窗口时的兜底。 */
    private int widthPx() {
        int w = android.content.VmContext.widthPixels();
        return w > 0 ? w : this.mWidth;
    }

    private int heightPx() {
        int h = android.content.VmContext.heightPixels();
        return h > 0 ? h : this.mHeight;
    }

    public int getWidth() {
        return widthPx();
    }

    public int getHeight() {
        return heightPx();
    }

    public void getMetrics(android.util.DisplayMetrics outMetrics) {
        if (outMetrics != null) {
            outMetrics.widthPixels = widthPx();
            outMetrics.heightPixels = heightPx();
            float d = android.content.VmContext.density();
            if (d <= 0f) d = 2.0f;
            int dpi = android.content.VmContext.densityDpi();
            if (dpi <= 0) dpi = 320;
            float sd = android.content.VmContext.scaledDensity();
            float xdpi = android.content.VmContext.xdpi();
            float ydpi = android.content.VmContext.ydpi();
            outMetrics.density = d;
            outMetrics.scaledDensity = sd > 0f ? sd : d;
            outMetrics.densityDpi = dpi;
            outMetrics.xdpi = xdpi > 0f ? xdpi : dpi;
            outMetrics.ydpi = ydpi > 0f ? ydpi : dpi;
        }
    }

    public void getSize(android.graphics.Point outSize) {
        if (outSize != null) {
            outSize.x = widthPx();
            outSize.y = heightPx();
        }
    }

    public void getRealSize(android.graphics.Point outSize) {
        getSize(outSize);
    }

    public void getRealMetrics(android.util.DisplayMetrics outMetrics) {
        getMetrics(outMetrics);
    }

    public int getRotation() {
        return widthPx() > heightPx() ? ROTATION_90 : ROTATION_0;
    }

    public float getRefreshRate() {
        return 60.0f;
    }

    float getResourcesDensity() {
        float d = android.content.VmContext.density();
        return d > 0f ? d : 2.0f;
    }

    public int getDisplayId() {
        return DEFAULT_DISPLAY;
    }

    public String getName() {
        return "display0";
    }

    public long getAppVsyncOffsetNanos() {
        return Math.round(1_000_000_000d / getRefreshRate());
    }
    public long getPresentationDeadlineNanos() {
        return getAppVsyncOffsetNanos() - 1_000_000L;
    }
    public void getCurrentSizeRange(Point smallest, Point largest) {
        int w = widthPx(), h = heightPx();
        if (smallest != null) smallest.set(w, h);
        if (largest != null) largest.set(w, h);
    }
    public void getRectSize(Rect out) {
        if (out != null) out.set(0, 0, widthPx(), heightPx());
    }
    public int getPixelFormat() { return 1; }
    public int getState() { return STATE_ON; }
    public int getFlags() { return FLAG_SUPPORTS_PROTECTED_BUFFERS; }
    public int getOrientation() { return getRotation(); }
    public boolean isValid() { return widthPx() > 0 && heightPx() > 0; }
    public boolean isInternal() { return true; }
    public boolean isWideColorGamut() { return true; }
    public boolean isHdr() { return false; }
    public boolean isHdrSdrRatioAvailable() { return false; }
    public float getHdrSdrRatio() { return 1f; }
    public float getHighestHdrSdrRatio() { return 1f; }
    public boolean isMinimalPostProcessingSupported() { return false; }
    public boolean hasArrSupport() { return false; }
    public android.graphics.ColorSpace getPreferredWideGamutColorSpace() { return null; }
    public android.hardware.display.DeviceProductInfo getDeviceProductInfo() { return null; }
    public android.hardware.OverlayProperties getOverlaySupport() { return null; }
    public DisplayCutout getCutout() { return null; }
    public android.view.DisplayShape getShape() {
        Path path = new Path();
        path.addRect(0f, 0f, widthPx(), heightPx(), Path.Direction.CW);
        return new DisplayShape(path);
    }
    public RoundedCorner getRoundedCorner(int position) { return null; }
    public float[] getSupportedRefreshRates() { return new float[] {getRefreshRate()}; }
    public float getSuggestedFrameRate(int category) { return getRefreshRate(); }
    public List<FrameRateVelocityPoint> getFrameRateVelocityMapping() {
        return Collections.emptyList();
    }
    public Mode getMode() { return new Mode(1, widthPx(), heightPx(), getRefreshRate()); }
    public Mode[] getSupportedModes() { return new Mode[] {getMode()}; }
    public HdrCapabilities getHdrCapabilities() { return HdrCapabilities.EMPTY; }
    public void registerHdrSdrRatioChangedListener(Executor executor,
                                                   Consumer<Display> listener) {
        if (executor == null || listener == null) return;
        if (!hdrListeners.contains(listener)) hdrListeners.add(listener);
    }
    public void unregisterHdrSdrRatioChangedListener(Consumer<Display> listener) {
        hdrListeners.remove(listener);
    }

    public static final class Mode implements Parcelable {
        private final int id;
        private final int width;
        private final int height;
        private final float refreshRate;
        private final float[] alternativeRefreshRates;
        private final int[] supportedHdrTypes;

        Mode(int id, int width, int height, float refreshRate) {
            this(id, width, height, refreshRate, new float[0], new int[0]);
        }
        private Mode(Parcel in) {
            id = in.readInt();
            width = in.readInt();
            height = in.readInt();
            refreshRate = in.readFloat();
            alternativeRefreshRates = in.createFloatArray();
            supportedHdrTypes = in.createIntArray();
        }
        private Mode(int id, int width, int height, float refreshRate,
                     float[] alternatives, int[] hdrTypes) {
            this.id = id;
            this.width = width;
            this.height = height;
            this.refreshRate = refreshRate;
            this.alternativeRefreshRates = alternatives == null ? new float[0] : alternatives;
            this.supportedHdrTypes = hdrTypes == null ? new int[0] : hdrTypes;
        }
        public int getModeId() { return id; }
        public int getPhysicalWidth() { return width; }
        public int getPhysicalHeight() { return height; }
        public float getRefreshRate() { return refreshRate; }
        public float[] getAlternativeRefreshRates() {
            return alternativeRefreshRates.clone();
        }
        public int[] getSupportedHdrTypes() { return supportedHdrTypes.clone(); }
        @Override public int describeContents() { return 0; }
        @Override public void writeToParcel(Parcel out, int flags) {
            out.writeInt(id);
            out.writeInt(width);
            out.writeInt(height);
            out.writeFloat(refreshRate);
            out.writeFloatArray(alternativeRefreshRates);
            out.writeIntArray(supportedHdrTypes);
        }
        @Override public boolean equals(Object other) {
            if (!(other instanceof Mode)) return false;
            Mode mode = (Mode) other;
            return id == mode.id && width == mode.width && height == mode.height
                    && Float.compare(refreshRate, mode.refreshRate) == 0;
        }
        @Override public int hashCode() {
            return 31 * (31 * (31 * id + width) + height)
                    + Float.floatToIntBits(refreshRate);
        }
        @Override public String toString() {
            return "Display.Mode{id=" + id + ", " + width + 'x' + height
                    + ", refreshRate=" + refreshRate + '}';
        }
        public static final Parcelable.Creator<Mode> CREATOR =
                new Parcelable.Creator<Mode>() {
                    @Override public Mode createFromParcel(Parcel in) { return new Mode(in); }
                    @Override public Mode[] newArray(int size) { return new Mode[size]; }
                };
    }

    public static final class HdrCapabilities implements Parcelable {
        public static final int HDR_TYPE_INVALID = -1;
        public static final int HDR_TYPE_DOLBY_VISION = 1;
        public static final int HDR_TYPE_HDR10 = 2;
        public static final int HDR_TYPE_HLG = 3;
        public static final int HDR_TYPE_HDR10_PLUS = 4;
        public static final int HDR_TYPE_HLG_PLUS = 5;
        public static final float INVALID_LUMINANCE = -1f;
        private static final HdrCapabilities EMPTY = new HdrCapabilities(
                new int[0], INVALID_LUMINANCE, INVALID_LUMINANCE, INVALID_LUMINANCE);
        private final int[] types;
        private final float maxAverage;
        private final float max;
        private final float min;

        private HdrCapabilities(int[] types, float maxAverage, float max, float min) {
            this.types = types == null ? new int[0] : types;
            this.maxAverage = maxAverage;
            this.max = max;
            this.min = min;
        }
        private HdrCapabilities(Parcel in) {
            types = in.createIntArray();
            maxAverage = in.readFloat();
            max = in.readFloat();
            min = in.readFloat();
        }
        public int[] getSupportedHdrTypes() { return types.clone(); }
        public float getDesiredMaxAverageLuminance() { return maxAverage; }
        public float getDesiredMaxLuminance() { return max; }
        public float getDesiredMinLuminance() { return min; }
        @Override public int describeContents() { return 0; }
        @Override public void writeToParcel(Parcel out, int flags) {
            out.writeIntArray(types);
            out.writeFloat(maxAverage);
            out.writeFloat(max);
            out.writeFloat(min);
        }
        @Override public boolean equals(Object other) {
            if (!(other instanceof HdrCapabilities)) return false;
            HdrCapabilities caps = (HdrCapabilities) other;
            return java.util.Arrays.equals(types, caps.types)
                    && Float.compare(maxAverage, caps.maxAverage) == 0
                    && Float.compare(max, caps.max) == 0
                    && Float.compare(min, caps.min) == 0;
        }
        @Override public int hashCode() {
            int result = java.util.Arrays.hashCode(types);
            result = 31 * result + Float.floatToIntBits(maxAverage);
            result = 31 * result + Float.floatToIntBits(max);
            return 31 * result + Float.floatToIntBits(min);
        }
        @Override public String toString() {
            return "HdrCapabilities{types=" + java.util.Arrays.toString(types) + '}';
        }
        public static final Parcelable.Creator<HdrCapabilities> CREATOR =
                new Parcelable.Creator<HdrCapabilities>() {
                    @Override public HdrCapabilities createFromParcel(Parcel in) {
                        return new HdrCapabilities(in);
                    }
                    @Override public HdrCapabilities[] newArray(int size) {
                        return new HdrCapabilities[size];
                    }
                };
    }

    @Override
    public String toString() {
        return "Display(" + widthPx() + "x" + heightPx() + ")";
    }
}
