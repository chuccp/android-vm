package android.animation;

import android.content.Context;
import android.content.VmContext;
import android.content.res.XmlResourceParser;
import android.view.animation.AccelerateDecelerateInterpolator;
import android.view.animation.AccelerateInterpolator;
import android.view.animation.AnticipateInterpolator;
import android.view.animation.BounceInterpolator;
import android.view.animation.CycleInterpolator;
import android.view.animation.DecelerateInterpolator;
import android.view.animation.LinearInterpolator;
import android.view.animation.OvershootInterpolator;
import android.view.animation.PathInterpolator;

/** Loads guest property Animator XML resources. */
public class AnimatorInflater {
    private static final int START_DOCUMENT = 0;
    private static final int END_DOCUMENT = 1;
    private static final int START_TAG = 2;
    private static final int END_TAG = 3;

    public static StateListAnimator loadStateListAnimator(Context context, int resId) {
        return new StateListAnimator();
    }

    public static Animator loadAnimator(Context context, int resId) {
        if (context == null) throw new RuntimeException("context == null");
        XmlResourceParser parser = VmContext.openXml(context.getResources(), resId);
        if (parser == null) throw new RuntimeException("animator resource missing");
        try {
            int event;
            while ((event = parser.next()) != END_DOCUMENT) {
                if (event == START_TAG) return parseAnimator(context, parser);
            }
        } finally {
            parser.close();
        }
        throw new RuntimeException("animator resource has no root element");
    }

    /**
     * Reflection-compatible interpolator loader (AnimatorInflater's framework
     * surface uses this to resolve @android:interpolator and @anim resources).
     */
    public static TimeInterpolator loadInterpolator(Context context, int resId) {
        if (context == null) throw new RuntimeException("context == null");
        XmlResourceParser parser = VmContext.openXml(context.getResources(), resId);
        if (parser == null) return new LinearInterpolator();
        try {
            int event;
            while ((event = parser.next()) != END_DOCUMENT) {
                if (event == START_TAG) {
                    String tag = parser.getName();
                    if ("pathInterpolator".equals(tag)) {
                        float x1 = attrFloat(parser, "controlX1", 0f);
                        float y1 = attrFloat(parser, "controlY1", 0f);
                        float x2 = attrFloat(parser, "controlX2", 1f);
                        float y2 = attrFloat(parser, "controlY2", 1f);
                        return new PathInterpolator(x1, y1, x2, y2);
                    }
                    if ("linearInterpolator".equals(tag)) return new LinearInterpolator();
                    if ("accelerateInterpolator".equals(tag)) {
                        return new AccelerateInterpolator(
                                attrFloat(parser, "factor", 1f));
                    }
                    if ("decelerateInterpolator".equals(tag)) {
                        return new DecelerateInterpolator(
                                attrFloat(parser, "factor", 1f));
                    }
                    if ("accelerateDecelerateInterpolator".equals(tag)) {
                        return new AccelerateDecelerateInterpolator();
                    }
                    if ("anticipateInterpolator".equals(tag)) {
                        return new AnticipateInterpolator(
                                attrFloat(parser, "tension", 2f));
                    }
                    if ("overshootInterpolator".equals(tag)) {
                        return new OvershootInterpolator(
                                attrFloat(parser, "tension", 2f));
                    }
                    if ("bounceInterpolator".equals(tag)) return new BounceInterpolator();
                    if ("cycleInterpolator".equals(tag)) {
                        return new CycleInterpolator(attrFloat(parser, "cycles", 1f));
                    }
                    return new LinearInterpolator();
                }
            }
        } finally {
            parser.close();
        }
        return new LinearInterpolator();
    }

    private static Animator parseAnimator(Context context, XmlResourceParser parser) {
        String tag = parser.getName();
        if ("set".equals(tag)) {
            AnimatorSet set = new AnimatorSet();
            boolean sequential = "sequentially".equals(attrString(parser, "ordering"));
            long duration = attrLong(parser, "duration", -1L);
            java.util.ArrayList<Animator> children = new java.util.ArrayList<Animator>();
            while (true) {
                int event = parser.next();
                if (event == START_TAG) {
                    children.add(parseAnimator(context, parser));
                } else if (event == END_TAG || event == END_DOCUMENT) {
                    break;
                }
            }
            if (sequential) {
                set.playSequentially(children.toArray(new Animator[children.size()]));
            } else {
                set.playTogether(children.toArray(new Animator[children.size()]));
            }
            if (duration >= 0L) {
                for (int i = 0; i < children.size(); i++) {
                    children.get(i).setDuration(duration);
                }
            }
            return set;
        }
        if ("objectAnimator".equals(tag)) {
            String property = attrString(parser, "propertyName");
            float from = attrFloat(parser, "valueFrom", 0f);
            float to = attrFloat(parser, "valueTo", 0f);
            ObjectAnimator animator = ObjectAnimator.ofFloat(null, property, from, to);
            applyCommonAttributes(parser, animator);
            TimeInterpolator interpolator = loadInlinePathInterpolator(parser);
            if (interpolator == null) {
                int interpolatorId = attrResource(parser, "interpolator", 0);
                if (interpolatorId != 0) {
                    interpolator = loadInterpolator(context, interpolatorId);
                }
            }
            if (interpolator != null) animator.setInterpolator(interpolator);
            skipElement(parser);
            return animator;
        }
        if ("animator".equals(tag)) {
            float from = attrFloat(parser, "valueFrom", 0f);
            float to = attrFloat(parser, "valueTo", 0f);
            ValueAnimator animator = ValueAnimator.ofFloat(from, to);
            applyCommonAttributes(parser, animator);
            TimeInterpolator interpolator = loadInlinePathInterpolator(parser);
            if (interpolator == null) {
                int interpolatorId = attrResource(parser, "interpolator", 0);
                if (interpolatorId != 0) {
                    interpolator = loadInterpolator(context, interpolatorId);
                }
            }
            if (interpolator != null) animator.setInterpolator(interpolator);
            skipElement(parser);
            return animator;
        }
        skipElement(parser);
        return new AnimatorSet();
    }

    private static void applyCommonAttributes(XmlResourceParser parser, Animator animator) {
        animator.setDuration(attrLong(parser, "duration", 300L));
        animator.setStartDelay(attrLong(parser, "startDelay", 0L));
        if (animator instanceof ValueAnimator) {
            ValueAnimator va = (ValueAnimator) animator;
            String repeat = attrString(parser, "repeatCount");
            if (repeat != null) {
                try {
                    va.setRepeatCount("infinite".equalsIgnoreCase(repeat)
                            ? ValueAnimator.INFINITE : Integer.parseInt(repeat));
                } catch (Throwable ignored) {
                }
            }
            String mode = attrString(parser, "repeatMode");
            if ("reverse".equalsIgnoreCase(mode)) {
                va.setRepeatMode(ValueAnimator.REVERSE);
            } else if ("restart".equalsIgnoreCase(mode)) {
                va.setRepeatMode(ValueAnimator.RESTART);
            }
        }
    }

    private static TimeInterpolator loadInlinePathInterpolator(XmlResourceParser parser) {
        String x1 = attrString(parser, "controlX1");
        if (x1 == null) return null;
        return new PathInterpolator(
                attrFloat(parser, "controlX1", 0f),
                attrFloat(parser, "controlY1", 0f),
                attrFloat(parser, "controlX2", 1f),
                attrFloat(parser, "controlY2", 1f));
    }

    private static void skipElement(XmlResourceParser parser) {
        int depth = 1;
        while (depth > 0) {
            int event = parser.next();
            if (event == START_TAG) {
                depth++;
            } else if (event == END_TAG) {
                depth--;
            } else if (event == END_DOCUMENT) {
                return;
            }
        }
    }

    private static String attrString(XmlResourceParser parser, String name) {
        return parser.getAttributeValue(null, name);
    }

    private static float attrFloat(XmlResourceParser parser, String name, float fallback) {
        String value = attrString(parser, name);
        if (value == null) return fallback;
        try {
            return Float.parseFloat(value);
        } catch (Throwable ignored) {
            return fallback;
        }
    }

    private static long attrLong(XmlResourceParser parser, String name, long fallback) {
        String value = attrString(parser, name);
        if (value == null) return fallback;
        try {
            return Long.parseLong(value);
        } catch (Throwable ignored) {
            return fallback;
        }
    }

    private static int attrResource(XmlResourceParser parser, String name,
                                    int fallback) {
        String value = attrString(parser, name);
        if (value == null) return fallback;
        try {
            String text = value.trim();
            if (text.startsWith("0x") || text.startsWith("0X")) {
                return (int) Long.parseLong(text.substring(2), 16);
            }
            return Integer.parseInt(text);
        } catch (Throwable ignored) {
            return fallback;
        }
    }
}
