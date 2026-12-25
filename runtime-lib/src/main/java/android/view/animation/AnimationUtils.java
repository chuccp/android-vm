package android.view.animation;

import android.animation.AnimatorInflater;
import android.animation.TimeInterpolator;
import android.content.Context;
import android.content.VmContext;
import android.content.res.XmlResourceParser;
import android.os.SystemClock;

/** XML and programmatic loaders for guest tween animations. */
public class AnimationUtils {
    /** AOSP: monotonic time base for all Scroller/OverScroller animations. */
    public static long currentAnimationTimeMillis() {
        return SystemClock.uptimeMillis();
    }

    private static final int END_DOCUMENT = 1;
    private static final int START_TAG = 2;
    private static final int END_TAG = 3;

    public static Animation loadAnimation(Context context, int id) {
        if (context == null) throw new RuntimeException("context == null");
        XmlResourceParser parser = VmContext.openXml(context.getResources(), id);
        if (parser == null) throw new RuntimeException("animation resource missing");
        try {
            int event;
            while ((event = parser.next()) != END_DOCUMENT) {
                if (event == START_TAG) return parseAnimation(context, parser);
            }
        } finally {
            parser.close();
        }
        throw new RuntimeException("animation resource has no root element");
    }

    public static Interpolator loadInterpolator(Context context, int id) {
        TimeInterpolator interpolator = AnimatorInflater.loadInterpolator(context, id);
        if (interpolator instanceof Interpolator) return (Interpolator) interpolator;
        return new LinearInterpolator();
    }

    public static Animation makeInAnimation(Context context, boolean fromLeft) {
        AnimationSet set = new AnimationSet();
        set.setDuration(300L);
        AlphaAnimation alpha = new AlphaAnimation(0f, 1f);
        alpha.setDuration(300L);
        set.addAnimation(alpha);
        TranslateAnimation translate = new TranslateAnimation(
                fromLeft ? -240f : 240f, 0f, 0f, 0f);
        translate.setDuration(300L);
        set.addAnimation(translate);
        return set;
    }

    public static Animation makeOutAnimation(Context context, boolean toLeft) {
        AnimationSet set = new AnimationSet();
        set.setDuration(300L);
        AlphaAnimation alpha = new AlphaAnimation(1f, 0f);
        alpha.setDuration(300L);
        set.addAnimation(alpha);
        TranslateAnimation translate = new TranslateAnimation(
                0f, toLeft ? -240f : 240f, 0f, 0f);
        translate.setDuration(300L);
        set.addAnimation(translate);
        return set;
    }

    private static Animation parseAnimation(Context context, XmlResourceParser parser) {
        String tag = parser.getName();
        if ("set".equals(tag)) {
            AnimationSet set = new AnimationSet();
            applyCommon(context, parser, set);
            long duration = attrLong(parser, "duration", -1L);
            long maxChild = 0L;
            while (true) {
                int event = parser.next();
                if (event == START_TAG) {
                    Animation child = parseAnimation(context, parser);
                    set.addAnimation(child);
                    long childEnd = child.getStartOffset() + Math.max(0L, child.getDuration());
                    if (childEnd > maxChild) maxChild = childEnd;
                } else if (event == END_TAG || event == END_DOCUMENT) {
                    break;
                }
            }
            if (duration < 0L && maxChild > 0L) set.setDuration(maxChild);
            return set;
        }
        Animation animation;
        if ("alpha".equals(tag)) {
            animation = new AlphaAnimation(
                    attrFloat(parser, "fromAlpha", 1f),
                    attrFloat(parser, "toAlpha", 1f));
        } else if ("translate".equals(tag)) {
            animation = new TranslateAnimation(
                    attrFloat(parser, "fromXDelta", 0f),
                    attrFloat(parser, "toXDelta", 0f),
                    attrFloat(parser, "fromYDelta", 0f),
                    attrFloat(parser, "toYDelta", 0f));
        } else if ("rotate".equals(tag)) {
            float from = attrFloat(parser, "fromDegrees", 0f);
            float to = attrFloat(parser, "toDegrees", 0f);
            if (parser.getAttributeValue(null, "pivotX") != null
                    || parser.getAttributeValue(null, "pivotY") != null) {
                animation = new RotateAnimation(from, to,
                        attrFloat(parser, "pivotX", 0f),
                        attrFloat(parser, "pivotY", 0f));
            } else {
                animation = new RotateAnimation(from, to);
            }
        } else if ("scale".equals(tag)) {
            float fromX = attrFloat(parser, "fromXScale", 1f);
            float toX = attrFloat(parser, "toXScale", 1f);
            float fromY = attrFloat(parser, "fromYScale", 1f);
            float toY = attrFloat(parser, "toYScale", 1f);
            if (parser.getAttributeValue(null, "pivotX") != null
                    || parser.getAttributeValue(null, "pivotY") != null) {
                animation = new ScaleAnimation(fromX, toX, fromY, toY,
                        attrFloat(parser, "pivotX", 0f),
                        attrFloat(parser, "pivotY", 0f));
            } else {
                animation = new ScaleAnimation(fromX, toX, fromY, toY);
            }
        } else {
            animation = new AlphaAnimation(1f, 1f);
        }
        applyCommon(context, parser, animation);
        skipElement(parser);
        return animation;
    }

    private static void applyCommon(Context context, XmlResourceParser parser,
                                    Animation animation) {
        long duration = attrLong(parser, "duration", 300L);
        animation.setDuration(duration);
        animation.setStartOffset(attrLong(parser, "startOffset", 0L));
        animation.setFillAfter(attrBoolean(parser, "fillAfter", false));
        animation.setFillBefore(attrBoolean(parser, "fillBefore", true));
        animation.setFillEnabled(attrBoolean(parser, "fillEnabled", false));
        String repeat = attrString(parser, "repeatCount");
        if (repeat != null) {
            try {
                animation.setRepeatCount("infinite".equalsIgnoreCase(repeat)
                        ? Animation.INFINITE : Integer.parseInt(repeat));
            } catch (Throwable ignored) {
            }
        }
        String mode = attrString(parser, "repeatMode");
        if ("reverse".equalsIgnoreCase(mode)) {
            animation.setRepeatMode(Animation.REVERSE);
        } else if ("restart".equalsIgnoreCase(mode)) {
            animation.setRepeatMode(Animation.RESTART);
        }
        int interpolatorId = attrResource(parser, "interpolator", 0);
        if (interpolatorId != 0) {
            animation.setInterpolator(loadInterpolator(context, interpolatorId));
        }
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

    private static boolean attrBoolean(XmlResourceParser parser, String name,
                                       boolean fallback) {
        String value = attrString(parser, name);
        if (value == null) return fallback;
        if ("true".equalsIgnoreCase(value) || "1".equals(value)) return true;
        if ("false".equalsIgnoreCase(value) || "0".equals(value)) return false;
        return fallback;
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
