package android.widget;

import android.os.Handler;
import android.os.Looper;

/** Asynchronous adapter filter with cancellation of stale result publication. */
public abstract class Filter {
    public static class FilterResults {
        public int count;
        public Object values;
    }

    public interface FilterListener {
        void onFilterComplete(int count);
    }

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Object sequenceLock = new Object();
    private int sequence;

    public Filter() { }

    public CharSequence convertResultToString(Object resultValue) {
        return resultValue == null ? null : resultValue.toString();
    }

    public final void filter(CharSequence constraint) {
        filter(constraint, null);
    }

    public final void filter(final CharSequence constraint, final FilterListener listener) {
        final int request;
        synchronized (sequenceLock) {
            request = ++sequence;
        }
        Thread worker = new Thread(new Runnable() {
            @Override
            public void run() {
                final FilterResults results = performFiltering(constraint);
                handler.post(new Runnable() {
                    @Override
                    public void run() {
                        synchronized (sequenceLock) {
                            if (request != sequence) return;
                        }
                        publishResults(constraint, results);
                        if (listener != null) {
                            listener.onFilterComplete(results == null ? 0 : results.count);
                        }
                    }
                });
            }
        }, "guest-filter");
        worker.setDaemon(true);
        worker.start();
    }

    protected abstract FilterResults performFiltering(CharSequence constraint);
    protected abstract void publishResults(CharSequence constraint, FilterResults results);
}
