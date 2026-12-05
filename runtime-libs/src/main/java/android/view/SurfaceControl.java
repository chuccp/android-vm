package android.view;

import android.graphics.Rect;
import android.graphics.Region;
import android.hardware.DisplayLuts;
import android.hardware.HardwareBuffer;
import android.hardware.SyncFence;
import android.os.Parcel;
import android.os.Parcelable;
import android.os.SystemClock;

import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.Executor;
import java.util.function.Consumer;

/** In-process compositor layer with transactional geometry and visibility state. */
public final class SurfaceControl implements Parcelable {
    public static final int BUFFER_TRANSFORM_IDENTITY = 0x00;
    public static final int BUFFER_TRANSFORM_MIRROR_HORIZONTAL = 0x01;
    public static final int BUFFER_TRANSFORM_MIRROR_VERTICAL = 0x02;
    public static final int BUFFER_TRANSFORM_ROTATE_90 = 0x04;
    public static final int BUFFER_TRANSFORM_ROTATE_180 = 0x03;
    public static final int BUFFER_TRANSFORM_ROTATE_270 = 0x07;
    public static final int BUFFER_TRANSFORM_MIRROR_HORIZONTAL_ROTATE_90 = 0x05;
    public static final int BUFFER_TRANSFORM_MIRROR_VERTICAL_ROTATE_90 = 0x06;
    public static final int JANK_NONE = 0;
    public static final int JANK_COMPOSER = 1;
    public static final int JANK_APPLICATION = 2;
    public static final int JANK_OTHER = 4;

    private static int sNextId = 1;
    private final int id;
    private String name;
    private int width;
    private int height;
    private int format;
    private boolean opaque;
    private boolean hidden;
    private SurfaceControl parent;
    private boolean valid = true;
    private float x;
    private float y;
    private float scaleX = 1f;
    private float scaleY = 1f;
    private float alpha = 1f;
    private int layer;
    private int transform = BUFFER_TRANSFORM_IDENTITY;
    private Rect crop;
    private HardwareBuffer buffer;

    private SurfaceControl(Builder builder) {
        synchronized (SurfaceControl.class) { id = sNextId++; }
        name = builder.name;
        width = builder.width;
        height = builder.height;
        format = builder.format;
        opaque = builder.opaque;
        hidden = builder.hidden;
        parent = builder.parent;
    }

    private SurfaceControl(Parcel in) {
        id = in.readInt();
        name = in.readString();
        width = in.readInt();
        height = in.readInt();
        format = in.readInt();
        opaque = in.readInt() != 0;
        hidden = in.readInt() != 0;
        valid = in.readInt() != 0;
    }

    public boolean isValid() { return valid; }
    public int getWidth() { return width; }
    public int getHeight() { return height; }
    public String getName() { return name; }
    public SurfaceControl getParent() { return parent; }
    public float getX() { return x; }
    public float getY() { return y; }
    public float getAlpha() { return alpha; }
    public boolean isHidden() { return hidden; }
    public void release() {
        valid = false;
        buffer = null;
    }
    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel out, int flags) {
        out.writeInt(id);
        out.writeString(name);
        out.writeInt(width);
        out.writeInt(height);
        out.writeInt(format);
        out.writeInt(opaque ? 1 : 0);
        out.writeInt(hidden ? 1 : 0);
        out.writeInt(valid ? 1 : 0);
    }
    public void readFromParcel(Parcel in) {
        name = in.readString();
        width = in.readInt();
        height = in.readInt();
        format = in.readInt();
        opaque = in.readInt() != 0;
        hidden = in.readInt() != 0;
        valid = in.readInt() != 0;
    }
    @Override public String toString() {
        return "SurfaceControl{id=" + id + ", name='" + name + "', " + width + 'x'
                + height + ", valid=" + valid + '}';
    }

    public static class Builder {
        private String name = "SurfaceControl";
        private int width;
        private int height;
        private int format = 1;
        private boolean opaque = true;
        private boolean hidden;
        private SurfaceControl parent;

        public Builder setName(String value) { name = value; return this; }
        public Builder setBufferSize(int valueWidth, int valueHeight) {
            if (valueWidth < 0 || valueHeight < 0) {
                throw new IllegalArgumentException("Buffer dimensions must be non-negative");
            }
            width = valueWidth;
            height = valueHeight;
            return this;
        }
        public Builder setFormat(int value) { format = value; return this; }
        public Builder setOpaque(boolean value) { opaque = value; return this; }
        public Builder setHidden(boolean value) { hidden = value; return this; }
        public Builder setParent(SurfaceControl value) { parent = value; return this; }
        public SurfaceControl build() {
            if (width < 0 || height < 0) throw new IllegalStateException("Invalid buffer size");
            return new SurfaceControl(this);
        }
    }

    public static class Transaction implements java.io.Closeable, Parcelable {
        private final ArrayList<Runnable> actions = new ArrayList<Runnable>();
        private final ArrayList<TransactionCommittedListener> committedListeners =
                new ArrayList<TransactionCommittedListener>();
        private final ArrayList<Executor> committedExecutors = new ArrayList<Executor>();
        private final ArrayList<Consumer<TransactionStats>> completedCallbacks =
                new ArrayList<Consumer<TransactionStats>>();
        private final ArrayList<Executor> completedExecutors = new ArrayList<Executor>();
        private long desiredPresentTimeNanos;
        private long frameTimeline;

        public Transaction() { }

        public Transaction setPosition(final SurfaceControl sc, final float x, final float y) {
            return add(new Runnable() {
                @Override public void run() { sc.x = x; sc.y = y; }
            });
        }
        public Transaction setScale(final SurfaceControl sc, final float sx, final float sy) {
            return add(new Runnable() {
                @Override public void run() { sc.scaleX = sx; sc.scaleY = sy; }
            });
        }
        public Transaction setAlpha(final SurfaceControl sc, final float value) {
            return add(new Runnable() {
                @Override public void run() { sc.alpha = Math.max(0f, Math.min(1f, value)); }
            });
        }
        public Transaction setLayer(final SurfaceControl sc, final int z) {
            return add(new Runnable() {
                @Override public void run() { sc.layer = z; }
            });
        }
        public Transaction setVisibility(final SurfaceControl sc, final boolean visible) {
            return add(new Runnable() {
                @Override public void run() { sc.hidden = !visible; }
            });
        }
        public Transaction setOpaque(final SurfaceControl sc, final boolean value) {
            return add(new Runnable() {
                @Override public void run() { sc.opaque = value; }
            });
        }
        public Transaction reparent(final SurfaceControl sc, final SurfaceControl parent) {
            return add(new Runnable() {
                @Override public void run() { sc.parent = parent; }
            });
        }
        public Transaction setBufferSize(final SurfaceControl sc, final int width,
                                         final int height) {
            return add(new Runnable() {
                @Override public void run() { sc.width = width; sc.height = height; }
            });
        }
        public Transaction setBufferTransform(final SurfaceControl sc, final int value) {
            return add(new Runnable() {
                @Override public void run() { sc.transform = value; }
            });
        }
        public Transaction setCrop(final SurfaceControl sc, final Rect value) {
            return add(new Runnable() {
                @Override public void run() { sc.crop = value == null ? null : new Rect(value); }
            });
        }
        public Transaction setDamageRegion(SurfaceControl sc, Region region) {
            return this;
        }
        public Transaction setDataSpace(SurfaceControl sc, int dataSpace) { return this; }
        public Transaction setDesiredHdrHeadroom(SurfaceControl sc, float headroom) { return this; }
        public Transaction setExtendedRangeBrightness(SurfaceControl sc, float current,
                                                      float target) { return this; }
        public Transaction setContentPriority(SurfaceControl sc, int priority) { return this; }
        public Transaction setFrameRate(SurfaceControl sc, float frameRate, int compatibility) {
            return this;
        }
        public Transaction setFrameRate(SurfaceControl sc, float frameRate, int compatibility,
                                        int strategy) { return this; }
        public Transaction clearFrameRate(SurfaceControl sc) { return this; }
        public Transaction setGeometry(final SurfaceControl sc, final Rect source,
                                       final Rect destination, final int orientation) {
            return add(new Runnable() {
                @Override public void run() {
                    sc.crop = source == null ? null : new Rect(source);
                    sc.transform = orientation;
                }
            });
        }
        public Transaction setBuffer(final SurfaceControl sc, final HardwareBuffer buffer) {
            return add(new Runnable() {
                @Override public void run() { sc.buffer = buffer; }
            });
        }
        public Transaction setBuffer(SurfaceControl sc, HardwareBuffer buffer,
                                     SyncFence fence) {
            return setBuffer(sc, buffer);
        }
        public Transaction setBuffer(SurfaceControl sc, HardwareBuffer buffer,
                                     SyncFence fence, Consumer<SyncFence> callback) {
            return setBuffer(sc, buffer);
        }
        public Transaction setLuts(SurfaceControl sc, DisplayLuts luts) { return this; }
        public Transaction setTrustedPresentationCallback(SurfaceControl sc,
                TrustedPresentationThresholds thresholds, Executor executor,
                Consumer<Boolean> listener) { return this; }
        public Transaction clearTrustedPresentationCallback(SurfaceControl sc) { return this; }
        public Transaction setDesiredPresentTimeNanos(long timeNanos) {
            desiredPresentTimeNanos = timeNanos;
            return this;
        }
        public Transaction setFrameTimeline(long timeline) {
            frameTimeline = timeline;
            return this;
        }
        public Transaction addTransactionCommittedListener(Executor executor,
                                                           TransactionCommittedListener listener) {
            if (executor != null && listener != null) {
                committedExecutors.add(executor);
                committedListeners.add(listener);
            }
            return this;
        }
        public Transaction addTransactionCompletedListener(Executor executor,
                Consumer<TransactionStats> listener) {
            if (executor != null && listener != null) {
                completedExecutors.add(executor);
                completedCallbacks.add(listener);
            }
            return this;
        }
        public Transaction merge(Transaction other) {
            if (other != null) actions.addAll(other.actions);
            return this;
        }
        public void apply() {
            for (Runnable action : actions) action.run();
            actions.clear();
            final TransactionStats stats =
                    new TransactionStats(SystemClock.uptimeMillis() * 1_000_000L, null);
            for (int i = 0; i < committedListeners.size(); i++) {
                final TransactionCommittedListener listener = committedListeners.get(i);
                committedExecutors.get(i).execute(new Runnable() {
                    @Override public void run() { listener.onTransactionCommitted(); }
                });
            }
            for (int i = 0; i < completedCallbacks.size(); i++) {
                final Consumer<TransactionStats> callback = completedCallbacks.get(i);
                completedExecutors.get(i).execute(new Runnable() {
                    @Override public void run() { callback.accept(stats); }
                });
            }
            committedListeners.clear();
            committedExecutors.clear();
            completedCallbacks.clear();
            completedExecutors.clear();
        }
        public void close() {
            actions.clear();
            committedListeners.clear();
            committedExecutors.clear();
            completedCallbacks.clear();
            completedExecutors.clear();
        }
        private Transaction add(Runnable action) {
            actions.add(action);
            return this;
        }
        @Override public int describeContents() { return 0; }
        @Override public void writeToParcel(Parcel out, int flags) {
            out.writeInt(actions.size());
            out.writeLong(desiredPresentTimeNanos);
            out.writeLong(frameTimeline);
        }
        public static final Parcelable.Creator<Transaction> CREATOR =
                new Parcelable.Creator<Transaction>() {
                    @Override public Transaction createFromParcel(Parcel in) {
                        Transaction transaction = new Transaction();
                        in.readInt();
                        transaction.desiredPresentTimeNanos = in.readLong();
                        transaction.frameTimeline = in.readLong();
                        return transaction;
                    }
                    @Override public Transaction[] newArray(int size) {
                        return new Transaction[size];
                    }
                };
    }

    public static final class TransactionStats {
        private final long latchTimeNanos;
        private final SyncFence presentFence;
        TransactionStats(long latchTimeNanos, SyncFence presentFence) {
            this.latchTimeNanos = latchTimeNanos;
            this.presentFence = presentFence;
        }
        public long getLatchTimeNanos() { return latchTimeNanos; }
        public SyncFence getPresentFence() { return presentFence; }
    }

    public static class JankData {
        private final long vsyncId;
        private final long scheduledAppFrameTimeNanos;
        private final long actualAppFrameTimeNanos;
        private final int jankType;
        JankData(long vsyncId, long scheduled, long actual, int jankType) {
            this.vsyncId = vsyncId;
            this.scheduledAppFrameTimeNanos = scheduled;
            this.actualAppFrameTimeNanos = actual;
            this.jankType = jankType;
        }
        public long getVsyncId() { return vsyncId; }
        public long getScheduledAppFrameTimeNanos() { return scheduledAppFrameTimeNanos; }
        public long getActualAppFrameTimeNanos() { return actualAppFrameTimeNanos; }
        public int getJankType() { return jankType; }
        @Override public String toString() {
            return "JankData{vsyncId=" + vsyncId + ", jankType=" + jankType + '}';
        }
    }

    public interface OnJankDataListener {
        void onJankDataAvailable(List<JankData> jankData);
    }

    public interface TransactionCommittedListener {
        void onTransactionCommitted();
    }

    public static class OnJankDataListenerRegistration {
        private boolean active = true;
        public void flush() {
            active = false;
            active = true;
        }
        public void removeAfter(long delayNanos) {
            active = delayNanos >= 0;
        }
    }

    public static final class TrustedPresentationThresholds {
        private final float minAlpha;
        private final float minFractionRendered;
        private final int minVisibleFrames;
        public TrustedPresentationThresholds(float minAlpha, float minFractionRendered,
                                             int minVisibleFrames) {
            if (minAlpha < 0f || minAlpha > 1f || minFractionRendered < 0f
                    || minFractionRendered > 1f || minVisibleFrames < 0) {
                throw new IllegalArgumentException("Invalid trusted presentation threshold");
            }
            this.minAlpha = minAlpha;
            this.minFractionRendered = minFractionRendered;
            this.minVisibleFrames = minVisibleFrames;
        }
    }

    public static final Parcelable.Creator<SurfaceControl> CREATOR =
            new Parcelable.Creator<SurfaceControl>() {
                @Override public SurfaceControl createFromParcel(Parcel in) {
                    return new SurfaceControl(in);
                }
                @Override public SurfaceControl[] newArray(int size) {
                    return new SurfaceControl[size];
                }
            };
}
