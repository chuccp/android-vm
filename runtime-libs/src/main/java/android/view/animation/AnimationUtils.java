package android.view.animation;

import android.content.Context;
import android.content.res.XmlResourceParser;
import android.os.SystemClock;
import org.xmlpull.v1.XmlPullParser;

public class AnimationUtils {
    public static long currentAnimationTimeMillis() {
        return SystemClock.uptimeMillis();
    }

    public static Animation loadAnimation(Context context, int id) {
        XmlResourceParser parser = null;
        try {
            parser = context.getResources().getXml(id);
            int event = parser.next();
            while (event != XmlPullParser.END_DOCUMENT) {
                if (event == XmlPullParser.START_TAG) {
                    return inflateAnimation(context, parser);
                }
                event = parser.next();
            }
        } catch (Throwable error) {
            throw new RuntimeException("AnimationUtils.loadAnimation: " + error);
        } finally {
            if (parser != null) parser.close();
        }
        return null;
    }

    public static Interpolator loadInterpolator(Context context, int id) {
        XmlResourceParser parser = null;
        try {
            parser = context.getResources().getXml(id);
            int event = parser.next();
            while (event != XmlPullParser.END_DOCUMENT) {
                if (event == XmlPullParser.START_TAG) {
                    return interpolatorForTag(parser.getName());
                }
                event = parser.next();
            }
        } catch (Throwable ignored) {
        } finally {
            if (parser != null) parser.close();
        }
        return new LinearInterpolator();
    }

    public static LayoutAnimationController loadLayoutAnimation(Context context, int id) {
        XmlResourceParser parser = null;
        try {
            parser = context.getResources().getXml(id);
            int event = parser.next();
            while (event != XmlPullParser.END_DOCUMENT) {
                if (event == XmlPullParser.START_TAG) {
                    int animationId = parseInt(attr(parser, "animation"), 0);
                    Animation animation =
                            animationId != 0 ? loadAnimation(context, animationId) : null;
                    LayoutAnimationController controller =
                            new LayoutAnimationController(animation);
                    controller.setDelay(parseFloat(attr(parser, "delay"), 0.5f));
                    controller.setOrder(order(attr(parser, "animationOrder")));
                    return controller;
                }
                event = parser.next();
            }
        } catch (Throwable error) {
            throw new RuntimeException("AnimationUtils.loadLayoutAnimation: " + error);
        } finally {
            if (parser != null) parser.close();
        }
        return null;
    }

    public static Animation makeInAnimation(Context c, boolean fromLeft) {
        AnimationSet set = new AnimationSet(true);
        set.addAnimation(new AlphaAnimation(0f, 1f));
        set.addAnimation(new TranslateAnimation(fromLeft ? -120f : 120f, 0f, 0f, 0f));
        set.setDuration(300L);
        return set;
    }

    public static Animation makeOutAnimation(Context c, boolean toRight) {
        AnimationSet set = new AnimationSet(true);
        set.addAnimation(new AlphaAnimation(1f, 0f));
        set.addAnimation(new TranslateAnimation(0f, toRight ? 120f : -120f, 0f, 0f));
        set.setDuration(300L);
        return set;
    }

    public static Animation makeInChildBottomAnimation(Context c) {
        AnimationSet set = new AnimationSet(true);
        set.addAnimation(new AlphaAnimation(0f, 1f));
        set.addAnimation(new TranslateAnimation(0f, 0f, 80f, 0f));
        set.setDuration(300L);
        return set;
    }

    private static Animation inflateAnimation(Context context, XmlResourceParser parser)
            throws Exception {
        String tag = parser.getName();
        Animation animation;
        if ("set".equals(tag)) {
            AnimationSet set = new AnimationSet(true);
            configure(set, parser);
            int event = parser.next();
            while (event != XmlPullParser.END_DOCUMENT) {
                if (event == XmlPullParser.START_TAG) {
                    set.addAnimation(inflateAnimation(context, parser));
                } else if (event == XmlPullParser.END_TAG) {
                    break;
                }
                event = parser.next();
            }
            animation = set;
            return animation;
        } else if ("alpha".equals(tag)) {
            animation = new AlphaAnimation(
                    parseFloat(attr(parser, "fromAlpha"), 1f),
                    parseFloat(attr(parser, "toAlpha"), 0f));
        } else if ("scale".equals(tag)) {
            animation = new ScaleAnimation(
                    parseFloat(attr(parser, "fromXScale"), 1f),
                    parseFloat(attr(parser, "toXScale"), 1f),
                    parseFloat(attr(parser, "fromYScale"), 1f),
                    parseFloat(attr(parser, "toYScale"), 1f),
                    relation(attr(parser, "pivotXType"), 0.5f,
                            parseFloat(attr(parser, "pivotX"), 0f)),
                    relation(attr(parser, "pivotYType"), 0.5f,
                            parseFloat(attr(parser, "pivotY"), 0f)));
        } else if ("rotate".equals(tag)) {
            animation = new RotateAnimation(
                    parseFloat(attr(parser, "fromDegrees"), 0f),
                    parseFloat(attr(parser, "toDegrees"), 360f),
                    relation(attr(parser, "pivotXType"), 0.5f,
                            parseFloat(attr(parser, "pivotX"), 0f)),
                    relation(attr(parser, "pivotYType"), 0.5f,
                            parseFloat(attr(parser, "pivotY"), 0f)));
        } else {
            animation = new TranslateAnimation(
                    parseFloat(attr(parser, "fromXDelta"), 0f),
                    parseFloat(attr(parser, "toXDelta"), 0f),
                    parseFloat(attr(parser, "fromYDelta"), 0f),
                    parseFloat(attr(parser, "toYDelta"), 0f));
        }
        configure(animation, parser);
        consumeEndTag(parser);
        return animation;
    }

    private static void configure(Animation animation, XmlResourceParser parser) {
        animation.setDuration(parseLong(attr(parser, "duration"), 300L));
        animation.setStartOffset(parseLong(attr(parser, "startOffset"), 0L));
        animation.setFillAfter("true".equals(attr(parser, "fillAfter")));
        animation.setFillBefore(!"false".equals(attr(parser, "fillBefore")));
        animation.setRepeatMode("reverse".equals(attr(parser, "repeatMode"))
                ? Animation.REVERSE : Animation.RESTART);
        String repeat = attr(parser, "repeatCount");
        animation.setRepeatCount("infinite".equals(repeat)
                ? Animation.INFINITE : parseInt(repeat, 0));
        animation.setInterpolator(interpolator(attr(parser, "interpolator")));
    }

    private static void consumeEndTag(XmlResourceParser parser) throws Exception {
        int depth = 1;
        while (depth > 0) {
            int event = parser.next();
            if (event == XmlPullParser.START_TAG) depth++;
            else if (event == XmlPullParser.END_TAG) depth--;
            else if (event == XmlPullParser.END_DOCUMENT) return;
        }
    }

    private static String attr(XmlResourceParser parser, String name) {
        String value = parser.getAttributeValue(null, name);
        return value != null ? value : parser.getAttributeValue(null, "android:" + name);
    }

    private static float relation(String type, float fraction, float absolute) {
        return "absolute".equals(type) ? absolute : fraction;
    }

    private static Interpolator interpolator(String value) {
        if ("accelerate".equals(value)) return new AccelerateInterpolator();
        if ("decelerate".equals(value)) return new DecelerateInterpolator();
        if ("accelerateDecelerate".equals(value)) {
            return new AccelerateDecelerateInterpolator();
        }
        if ("overshoot".equals(value)) return new OvershootInterpolator();
        return new LinearInterpolator();
    }

    private static Interpolator interpolatorForTag(String tag) {
        if (tag == null) return new LinearInterpolator();
        if (tag.indexOf("accelerateDecelerate") >= 0) {
            return new AccelerateDecelerateInterpolator();
        }
        if (tag.indexOf("accelerate") >= 0) return new AccelerateInterpolator();
        if (tag.indexOf("decelerate") >= 0) return new DecelerateInterpolator();
        if (tag.indexOf("overshoot") >= 0) return new OvershootInterpolator();
        return new LinearInterpolator();
    }

    private static int order(String value) {
        if ("reverse".equals(value)) return LayoutAnimationController.ORDER_REVERSE;
        if ("random".equals(value)) return LayoutAnimationController.ORDER_RANDOM;
        return LayoutAnimationController.ORDER_NORMAL;
    }

    private static int parseInt(String value, int fallback) {
        try { return value == null ? fallback : Integer.parseInt(value); }
        catch (Throwable ignored) { return fallback; }
    }

    private static long parseLong(String value, long fallback) {
        try { return value == null ? fallback : Long.parseLong(value); }
        catch (Throwable ignored) { return fallback; }
    }

    private static float parseFloat(String value, float fallback) {
        try { return value == null ? fallback : Float.parseFloat(value); }
        catch (Throwable ignored) { return fallback; }
    }
}
