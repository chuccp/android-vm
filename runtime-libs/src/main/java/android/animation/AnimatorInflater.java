package android.animation;

import android.content.Context;
import android.content.res.XmlResourceParser;
import android.graphics.PathParser;
import android.view.animation.AccelerateDecelerateInterpolator;
import android.view.animation.AccelerateInterpolator;
import android.view.animation.DecelerateInterpolator;
import android.view.animation.LinearInterpolator;
import android.view.animation.OvershootInterpolator;
import android.view.animation.PathInterpolator;
import org.xmlpull.v1.XmlPullParser;

import java.util.ArrayList;

/**
 * Minimal AXML animator inflation for objectAnimator, animator and set.
 */
public class AnimatorInflater {
    public AnimatorInflater() {
    }

    public static Animator loadAnimator(Context context, int id) {
        XmlResourceParser parser = null;
        try {
            parser = context.getResources().getXml(id);
            int event = parser.next();
            while (event != XmlPullParser.END_DOCUMENT) {
                if (event == XmlPullParser.START_TAG) {
                    return inflateElement(context, parser);
                }
                event = parser.next();
            }
        } catch (Throwable error) {
            throw new RuntimeException("AnimatorInflater: " + error);
        } finally {
            if (parser != null) parser.close();
        }
        return null;
    }

    public static StateListAnimator loadStateListAnimator(Context context, int id) {
        XmlResourceParser parser = null;
        try {
            parser = context.getResources().getXml(id);
            int event = parser.next();
            while (event != XmlPullParser.END_DOCUMENT) {
                if (event == XmlPullParser.START_TAG) {
                    return inflateStateList(context, parser);
                }
                event = parser.next();
            }
        } catch (Throwable error) {
            throw new RuntimeException("StateListAnimatorInflater: " + error);
        } finally {
            if (parser != null) parser.close();
        }
        return new StateListAnimator();
    }

    public static TimeInterpolator loadInterpolator(Context context, int id) {
        try {
            return loadInterpolatorResource(context, id);
        } catch (Throwable ignored) {
            return new LinearInterpolator();
        }
    }

    private static Animator inflateElement(Context context, XmlResourceParser parser)
            throws Exception {
        String tag = parser.getName();
        if ("set".equals(tag)) {
            AnimatorSet set = new AnimatorSet();
            String ordering = attr(parser, "ordering");
            set.setOrdering("sequentially".equals(ordering)
                    ? AnimatorSet.ORDERING_SEQUENTIALLY : AnimatorSet.ORDERING_TOGETHER);
            int event = parser.next();
            while (event != XmlPullParser.END_DOCUMENT) {
                if (event == XmlPullParser.START_TAG) {
                    set.addChild(inflateElement(context, parser));
                } else if (event == XmlPullParser.END_TAG) {
                    break;
                }
                event = parser.next();
            }
            return set;
        }

        Animator animator;
        if ("objectAnimator".equals(tag)) {
            String property = attr(parser, "propertyName");
            float from = attrFloat(parser, "valueFrom", 0f);
            float to = attrFloat(parser, "valueTo", 1f);
            ArrayList<PropertyValuesHolder> holders = new ArrayList<PropertyValuesHolder>();
            int event = parser.next();
            while (event != XmlPullParser.END_DOCUMENT) {
                if (event == XmlPullParser.START_TAG
                        && "propertyValuesHolder".equals(parser.getName())) {
                    holders.add(inflatePropertyValuesHolder(parser));
                } else if (event == XmlPullParser.END_TAG) {
                    break;
                }
                event = parser.next();
            }
            if (holders.size() > 0) {
                PropertyValuesHolder[] values =
                        holders.toArray(new PropertyValuesHolder[holders.size()]);
                animator = ObjectAnimator.ofPropertyValuesHolder(null, values);
            } else {
                animator = ObjectAnimator.ofFloat(null,
                        property != null ? property : "alpha", from, to);
            }
        } else {
            float from = attrFloat(parser, "valueFrom", 0f);
            float to = attrFloat(parser, "valueTo", 1f);
            animator = ValueAnimator.ofFloat(from, to);
            consumeEndTag(parser);
        }
        TimeInterpolator resolvedInterpolator = resolveInterpolator(
                context, attr(parser, "interpolator"));
        if (resolvedInterpolator instanceof LinearInterpolator
                && attr(parser, "controlX1") != null) {
            resolvedInterpolator = new PathInterpolator(
                    attrFloat(parser, "controlX1", 0.5f),
                    attrFloat(parser, "controlY1", 0f),
                    attrFloat(parser, "controlX2", 0.5f),
                    attrFloat(parser, "controlY2", 1f));
        }
        animator.setInterpolator(resolvedInterpolator);
        animator.setDuration(attrLong(parser, "duration", 300L));
        animator.setStartDelay(attrLong(parser, "startOffset", 0L));
        if (animator instanceof ValueAnimator) {
            ValueAnimator valueAnimator = (ValueAnimator) animator;
            valueAnimator.setRepeatCount(attrRepeatCount(parser));
            String mode = attr(parser, "repeatMode");
            valueAnimator.setRepeatMode("reverse".equals(mode)
                    ? ValueAnimator.REVERSE : ValueAnimator.RESTART);
        }
        return animator;
    }

    private static PropertyValuesHolder inflatePropertyValuesHolder(
            XmlResourceParser parser) throws Exception {
        String property = attr(parser, "propertyName");
        ArrayList<Keyframe> frames = new ArrayList<Keyframe>();
        String valueType = attr(parser, "valueType");
        int event = parser.next();
        while (event != XmlPullParser.END_DOCUMENT) {
            if (event == XmlPullParser.START_TAG && "keyframe".equals(parser.getName())) {
                float fraction = attrFloat(parser, "fraction", 0f);
                if ("intType".equals(valueType)) {
                    frames.add(Keyframe.ofInt(fraction,
                            (int) attrFloat(parser, "value", 0f)));
                } else {
                    frames.add(Keyframe.ofFloat(fraction,
                            attrFloat(parser, "value", 0f)));
                }
                consumeEndTag(parser);
            } else if (event == XmlPullParser.END_TAG) {
                break;
            }
            event = parser.next();
        }
        return PropertyValuesHolder.ofKeyframe(
                property != null ? property : "alpha",
                frames.toArray(new Keyframe[frames.size()]));
    }

    private static StateListAnimator inflateStateList(Context context,
                                                      XmlResourceParser parser)
            throws Exception {
        StateListAnimator states = new StateListAnimator();
        int event = parser.next();
        while (event != XmlPullParser.END_DOCUMENT) {
            if (event == XmlPullParser.START_TAG && "item".equals(parser.getName())) {
                int[] specs = readStateSpecs(parser);
                int childEvent = parser.next();
                while (childEvent != XmlPullParser.END_DOCUMENT
                        && childEvent != XmlPullParser.START_TAG) {
                    if (childEvent == XmlPullParser.END_TAG) return states;
                    childEvent = parser.next();
                }
                if (childEvent == XmlPullParser.START_TAG) {
                    states.addState(specs, inflateElement(context, parser));
                }
            } else if (event == XmlPullParser.END_TAG) {
                break;
            }
            event = parser.next();
        }
        return states;
    }

    private static int[] readStateSpecs(XmlResourceParser parser) {
        int pressed = attrBool(parser, "state_pressed") ? android.R.attr.state_pressed : 0;
        int enabled = attrBool(parser, "state_enabled") ? android.R.attr.state_enabled : 0;
        int selected = attrBool(parser, "state_selected") ? android.R.attr.state_selected : 0;
        int focused = attrBool(parser, "state_focused") ? android.R.attr.state_focused : 0;
        int checked = attrBool(parser, "state_checked") ? android.R.attr.state_checked : 0;
        int count = (pressed != 0 ? 1 : 0) + (enabled != 0 ? 1 : 0)
                + (selected != 0 ? 1 : 0) + (focused != 0 ? 1 : 0)
                + (checked != 0 ? 1 : 0);
        int[] specs = new int[count];
        int index = 0;
        if (pressed != 0) specs[index++] = pressed;
        if (enabled != 0) specs[index++] = enabled;
        if (selected != 0) specs[index++] = selected;
        if (focused != 0) specs[index++] = focused;
        if (checked != 0) specs[index] = checked;
        return specs;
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

    private static float attrFloat(XmlResourceParser parser, String name, float fallback) {
        String value = attr(parser, name);
        if (value == null) return fallback;
        try {
            return Float.parseFloat(value);
        } catch (Throwable ignored) {
            return fallback;
        }
    }

    private static long attrLong(XmlResourceParser parser, String name, long fallback) {
        String value = attr(parser, name);
        if (value == null) return fallback;
        try {
            return Long.parseLong(value);
        } catch (Throwable ignored) {
            return fallback;
        }
    }

    private static boolean attrBool(XmlResourceParser parser, String name) {
        return "true".equals(attr(parser, name));
    }

    private static int attrRepeatCount(XmlResourceParser parser) {
        String value = attr(parser, "repeatCount");
        if ("infinite".equals(value)) return ValueAnimator.INFINITE;
        if (value == null) return 0;
        try {
            return Integer.parseInt(value);
        } catch (Throwable ignored) {
            return 0;
        }
    }

    private static TimeInterpolator resolveInterpolator(Context context, String value) {
        if ("accelerate".equals(value)) return new AccelerateInterpolator();
        if ("decelerate".equals(value)) return new DecelerateInterpolator();
        if ("accelerateDecelerate".equals(value)) {
            return new AccelerateDecelerateInterpolator();
        }
        if ("overshoot".equals(value)) return new OvershootInterpolator();
        if (value != null && (value.startsWith("@anim/") || value.startsWith("@"))) {
            String name = value.substring(value.lastIndexOf('/') + 1);
            if (name.startsWith("@")) name = name.substring(1);
            try {
                int id = context.getResources().getIdentifier(
                        name, "anim", context.getPackageName());
                if (id != 0) return loadInterpolatorResource(context, id);
            } catch (Throwable ignored) {
            }
        }
        if (value != null) {
            String numeric = value.startsWith("@") ? value.substring(1) : value;
            int slash = numeric.lastIndexOf('/');
            if (slash >= 0) numeric = numeric.substring(slash + 1);
            try {
                int id = Integer.parseInt(numeric);
                if (id != 0) return loadInterpolatorResource(context, id);
            } catch (Throwable ignored) {
            }
        }
        return new LinearInterpolator();
    }

    private static TimeInterpolator loadInterpolatorResource(Context context, int id)
            throws Exception {
        XmlResourceParser parser = context.getResources().getXml(id);
        try {
            int event = parser.next();
            while (event != XmlPullParser.END_DOCUMENT) {
                if (event == XmlPullParser.START_TAG) {
                    String tag = parser.getName();
                    if ("pathInterpolator".equals(tag)) {
                        String pathData = attr(parser, "pathData");
                        if (pathData != null) {
                            return new PathInterpolator(
                                    PathParser.createPathFromPathData(pathData));
                        }
                        return new PathInterpolator(
                                attrFloat(parser, "controlX1", 0.5f),
                                attrFloat(parser, "controlY1", 0f),
                                attrFloat(parser, "controlX2", 0.5f),
                                attrFloat(parser, "controlY2", 1f));
                    }
                    if ("linearInterpolator".equals(tag)) return new LinearInterpolator();
                    if ("accelerateInterpolator".equals(tag)) {
                        return new AccelerateInterpolator(attrFloat(parser, "factor", 1f));
                    }
                    if ("decelerateInterpolator".equals(tag)) {
                        return new DecelerateInterpolator(attrFloat(parser, "factor", 1f));
                    }
                    if ("accelerateDecelerateInterpolator".equals(tag)) {
                        return new AccelerateDecelerateInterpolator();
                    }
                    if ("overshootInterpolator".equals(tag)) {
                        return new OvershootInterpolator(attrFloat(parser, "tension", 2f));
                    }
                }
                event = parser.next();
            }
        } finally {
            parser.close();
        }
        return new LinearInterpolator();
    }

}
