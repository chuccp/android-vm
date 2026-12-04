package android.os;

import java.util.concurrent.Executor;

/**
 * Minimal AOSP AsyncTask compatibility surface. TVClaw's legacy helper classes
 * derive from this type; missing superclass prevented their dex definitions from
 * linking and stopped the guest message pump.
 */
public abstract class AsyncTask<Params, Progress, Result> {
    public enum Status {
        PENDING,
        RUNNING,
        FINISHED
    }

    private volatile boolean cancelled;
    private volatile Status status = Status.PENDING;
    private volatile Result result;
    private volatile RuntimeException failure;

    protected void onPreExecute() {
    }

    protected abstract Result doInBackground(Params... params);

    protected void onPostExecute(Result result) {
    }

    protected void onProgressUpdate(Progress... values) {
    }

    protected void onCancelled(Result result) {
    }

    protected void onCancelled() {
    }

    @SafeVarargs
    public final AsyncTask<Params, Progress, Result> execute(Params... params) {
        return executeOnExecutor(null, params);
    }

    @SafeVarargs
    public final AsyncTask<Params, Progress, Result> executeOnExecutor(
            Executor executor, final Params... params) {
        status = Status.RUNNING;
        onPreExecute();
        Runnable work = () -> {
            try {
                result = doInBackground(params);
                if (cancelled) {
                    status = Status.FINISHED;
                    onCancelled(result);
                } else {
                    onPostExecute(result);
                    status = Status.FINISHED;
                }
            } catch (RuntimeException e) {
                failure = e;
                status = Status.FINISHED;
            }
        };
        if (executor != null) {
            executor.execute(work);
        } else {
            new Thread(work, "AsyncTask").start();
        }
        return this;
    }

    public final boolean cancel(boolean mayInterruptIfRunning) {
        cancelled = true;
        return true;
    }

    public final boolean isCancelled() {
        return cancelled;
    }

    public final Status getStatus() {
        return status;
    }

    protected final void publishProgress(Progress... values) {
        onProgressUpdate(values);
    }

    public final Result get() {
        if (failure != null) throw failure;
        return result;
    }
}
