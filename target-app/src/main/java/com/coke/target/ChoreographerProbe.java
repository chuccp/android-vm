package com.coke.target;

import android.content.Context;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.Choreographer;
import android.view.View;

/** Device probe for the Guest Choreographer frame callback contract. */
final class ChoreographerProbe {
    private static final String TAG = "NestVmChoreographerProbe";
    private static final long DELAY_MS = 120L;

    private static boolean sReturned;
    private static boolean sFirstRan;
    private static boolean sSecondRan;
    private static boolean sRemovedRan;
    private static boolean sDelayedRan;
    private static boolean sViewAnimationRan;
    private static boolean sBackgroundAnimationRan;
    private static boolean sReported;
    private static int sFailures;
    private static long sFirstFrameTimeNanos;
    private static long sDelayedPostNanos;

    private ChoreographerProbe() { }

    static void run(Context context) {
        sReturned = false;
        sFirstRan = false;
        sSecondRan = false;
        sRemovedRan = false;
        sDelayedRan = false;
        sViewAnimationRan = false;
        sBackgroundAnimationRan = false;
        sReported = false;
        sFailures = 0;
        sFirstFrameTimeNanos = 0;
        sDelayedPostNanos = 0;

        try {
            final Choreographer choreographer = Choreographer.getInstance();
            if (Choreographer.getInstance() != choreographer) {
                fail("getInstance is not stable");
            }
            final long postedNanos = System.nanoTime();

            final Choreographer.FrameCallback delayed = new Choreographer.FrameCallback() {
                @Override
                public void doFrame(long frameTimeNanos) {
                    sDelayedRan = true;
                    if (System.nanoTime() - sDelayedPostNanos
                            < DELAY_MS * 1_000_000L) {
                        fail("postFrameCallbackDelayed ran too early");
                    }
                    if (frameTimeNanos < sFirstFrameTimeNanos) {
                        fail("frameTimeNanos went backwards");
                    }
                    maybeReport();
                }
            };

            final Choreographer.FrameCallback removed = new Choreographer.FrameCallback() {
                @Override
                public void doFrame(long frameTimeNanos) {
                    sRemovedRan = true;
                }
            };

            final Choreographer.FrameCallback first = new Choreographer.FrameCallback() {
                @Override
                public void doFrame(long frameTimeNanos) {
                    if (Looper.myLooper() != Looper.getMainLooper()) {
                        fail("frame callback did not run on the main Looper");
                    }
                    if (!sReturned) fail("frame callback ran synchronously");
                    if (frameTimeNanos < postedNanos) {
                        fail("frameTimeNanos predates registration");
                    }
                    sFirstRan = true;
                    sFirstFrameTimeNanos = frameTimeNanos;
                }
            };

            final Choreographer.FrameCallback second = new Choreographer.FrameCallback() {
                @Override
                public void doFrame(long frameTimeNanos) {
                    sSecondRan = true;
                    if (!sFirstRan) fail("frame callbacks ran out of order");
                    if (sRemovedRan) fail("removeFrameCallback did not cancel");
                    sDelayedPostNanos = System.nanoTime();
                    choreographer.postFrameCallbackDelayed(delayed, DELAY_MS);
                    View view = new View(context);
                    view.postOnAnimation(new Runnable() {
                        @Override
                        public void run() {
                            if (!sReturned) {
                                fail("View.postOnAnimation ran synchronously");
                            }
                            if (Looper.myLooper() != Looper.getMainLooper()) {
                                fail("View.postOnAnimation ran off the main Looper");
                            }
                            sViewAnimationRan = true;
                            maybeReport();
                        }
                    });
                    maybeReport();
                }
            };

            choreographer.postFrameCallback(first);
            choreographer.postFrameCallback(removed);
            choreographer.postFrameCallback(second);
            choreographer.removeFrameCallback(removed);

            new Thread(new Runnable() {
                @Override
                public void run() {
                    View view = new View(context);
                    view.postOnAnimation(new Runnable() {
                        @Override
                        public void run() {
                            if (Looper.myLooper() != Looper.getMainLooper()) {
                                fail("background View.postOnAnimation ran off the main Looper");
                            }
                            sBackgroundAnimationRan = true;
                            maybeReport();
                        }
                    });
                }
            }).start();

            new Handler(Looper.getMainLooper()).postDelayed(new Runnable() {
                @Override
                public void run() {
                    if (!sDelayedRan || !sSecondRan || !sViewAnimationRan
                            || !sBackgroundAnimationRan) {
                        fail("frame callbacks did not complete before timeout");
                        maybeReport();
                    }
                }
            }, 2000L);
        } catch (Throwable error) {
            fail("exception: " + error);
            maybeReport();
        }
        sReturned = true;
    }

    private static void maybeReport() {
        if (sReported) return;
        if (sFirstRan && sSecondRan && sDelayedRan && sViewAnimationRan
                && sBackgroundAnimationRan && !sRemovedRan) {
            sReported = true;
            if (sFailures == 0) {
                Log.i(TAG, "CHOREOGRAPHER PROBE PASS");
            } else {
                Log.e(TAG, "CHOREOGRAPHER PROBE FAIL checks=" + sFailures);
            }
        }
    }

    private static void fail(String message) {
        sFailures++;
        Log.e(TAG, "CHOREOGRAPHER PROBE CHECK FAILED: " + message);
    }
}
