package com.dexvm.host.platform;

import android.app.Activity;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.View;
import android.view.Window;
import android.view.WindowInsetsController;

import com.dexvm.host.HostApplication;
import com.dexvm.host.NativeBridge;
import com.dexvm.host.runtime.BridgePump;
import com.dexvm.host.runtime.GuestSessionGateway;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.lang.reflect.Array;
import java.lang.reflect.Constructor;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.util.ArrayList;
import java.util.Collections;
import java.util.IdentityHashMap;
import java.util.List;
import java.util.Map;
import java.util.concurrent.Callable;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.ExecutionException;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.TimeoutException;
import java.util.concurrent.atomic.AtomicLong;
import java.util.concurrent.atomic.AtomicReference;

/** Applies Guest window and IME requests to the foreground host window. */
public final class HostObjectBridge {
    private static final class GuestObjectProxy {
        final long id;

        GuestObjectProxy(long id) {
            this.id = id;
        }

        @Override
        public boolean equals(Object other) {
            return other instanceof GuestObjectProxy
                    && ((GuestObjectProxy) other).id == id;
        }

        @Override
        public int hashCode() {
            return Long.hashCode(id);
        }
    }

    private static final class HamburgerDrawable extends android.graphics.drawable.Drawable {
        private final android.graphics.Paint paint = new android.graphics.Paint(
                android.graphics.Paint.ANTI_ALIAS_FLAG);
        private int alpha = 255;

        HamburgerDrawable() {
            paint.setColor(0xFF0E3731);
            paint.setStyle(android.graphics.Paint.Style.FILL);
        }

        @Override
        public void draw(android.graphics.Canvas canvas) {
            android.graphics.Rect bounds = getBounds();
            float unit = Math.min(bounds.width(), bounds.height()) / 72f;
            float width = 36f * unit;
            float height = 4f * unit;
            float left = bounds.exactCenterX() - width / 2f;
            float top = bounds.exactCenterY() - 14f * unit;
            paint.setAlpha(alpha);
            for (int i = 0; i < 3; i++) {
                float y = top + i * 10f * unit;
                canvas.drawRect(left, y, left + width, y + height, paint);
            }
        }

        @Override
        public void setAlpha(int alpha) {
            this.alpha = Math.max(0, Math.min(255, alpha));
            invalidateSelf();
        }

        @Override
        public void setColorFilter(android.graphics.ColorFilter colorFilter) {
            paint.setColorFilter(colorFilter);
            invalidateSelf();
        }

        @Override
        public int getOpacity() {
            return android.graphics.PixelFormat.TRANSLUCENT;
        }

        @Override
        public int getIntrinsicWidth() {
            return 72;
        }

        @Override
        public int getIntrinsicHeight() {
            return 72;
        }
    }

    private static final String TAG = "DexVmHostUi";
    private static final HamburgerDrawable HAMBURGER = new HamburgerDrawable();
    private static final AtomicLong NEXT_VIEW_HANDLE = new AtomicLong(1);
    private static final Map<Long, View> HOST_VIEWS = new ConcurrentHashMap<>();
    private static final Map<Long, Object> OBJECTS = new ConcurrentHashMap<>();
    private static final Map<Object, Long> OBJECT_HANDLES =
            Collections.synchronizedMap(new IdentityHashMap<>());
    // Host calls include blocking platform APIs such as ServerSocket.accept().
    // A single worker would leave every later View/reflection call queued behind
    // one indefinitely blocking probe, which deadlocks Guest lifecycle threads.
    private static final ExecutorService HOST_REFLECTION =
            Executors.newCachedThreadPool(runnable -> new Thread(
                    null, runnable, "dexvm-host-reflection",
                    16L * 1024 * 1024));
    private static Thread sThread;
    private static volatile Activity sActivity;
    private static volatile Handler sMainHandler;

    private HostObjectBridge() {}

    public static synchronized void install(Activity activity) {
        sActivity = activity;
        sMainHandler = new Handler(Looper.getMainLooper());
    }

    public static void warmUp() throws Exception {
        String[] classes = {
                "java.util.ArrayList",
                "java.util.HashMap",
                "java.util.Random",
                "java.util.concurrent.atomic.AtomicInteger",
        };
        for (String className : classes) {
            long handle = createObject(className, "()V", "");
            releaseObject(handle);
        }
    }

    public static long bindActivity() {
        return sActivity == null ? 0 : 1;
    }

    public static String activityClassName(long handle) {
        if (handle == 0 || sActivity == null) return "";
        return sActivity.getClass().getName();
    }

    public static void releaseActivity(long handle) {
        // The foreground Activity remains owned by the host shell.
    }

    public static android.view.WindowManager getHostWindowManager() {
        if (sActivity == null) {
            throw new IllegalStateException("Activity not installed");
        }
        return (android.view.WindowManager) sActivity.getSystemService(
                android.content.Context.WINDOW_SERVICE);
    }

    public static android.media.AudioManager getHostAudioManager() {
        if (sActivity == null) {
            throw new IllegalStateException("Activity not installed");
        }
        return (android.media.AudioManager) sActivity.getSystemService(
                android.content.Context.AUDIO_SERVICE);
    }

    public static long createView(String className) throws Exception {
        return runOnMain(() -> {
            if (sActivity == null) throw new IllegalStateException("Activity not installed");
            Class<?> type = Class.forName(
                    className, false, HostObjectBridge.class.getClassLoader());
            if (!View.class.isAssignableFrom(type)) {
                throw new IllegalArgumentException(className + " is not a View");
            }
            Object object;
            try {
                object = type.getConstructor(android.content.Context.class)
                        .newInstance(sActivity);
            } catch (NoSuchMethodException noContextConstructor) {
                object = type.getConstructor().newInstance();
            }
            long handle = NEXT_VIEW_HANDLE.getAndIncrement();
            HOST_VIEWS.put(handle, (View) object);
            return handle;
        });
    }

    public static void setText(long handle, String text) throws Exception {
        runOnMain(() -> {
            View view = requireView(handle);
            view.getClass().getMethod("setText", CharSequence.class)
                    .invoke(view, text);
            return null;
        });
    }

    public static String getText(long handle) throws Exception {
        return runOnMain(() -> {
            View view = requireView(handle);
            return String.valueOf(
                    view.getClass().getMethod("getText").invoke(view));
        });
    }

    public static void setTextStyle(long handle, int style) throws Exception {
        runOnMain(() -> {
            View view = requireView(handle);
            if (view instanceof android.widget.TextView) {
                android.graphics.Typeface base =
                        (style & android.graphics.Typeface.BOLD) != 0
                                ? android.graphics.Typeface.DEFAULT_BOLD
                                : android.graphics.Typeface.DEFAULT;
                ((android.widget.TextView) view).setTypeface(base, style);
            }
            return null;
        });
    }

    public static void releaseButton(long handle) throws Exception {
        runOnMain(() -> {
            HOST_VIEWS.remove(handle);
            releaseObject(handle);
            return null;
        });
    }

    public static View hostView(long handle) {
        View view = HOST_VIEWS.get(handle);
        if (view != null) return view;
        Object object = OBJECTS.get(handle);
        return object instanceof View ? (View) object : null;
    }

    public static long handleForObject(Object value) {
        if (value == null) return 0;
        Long handle = OBJECT_HANDLES.get(value);
        return handle == null ? 0 : handle;
    }

    public static void setViewId(long handle, int id) throws Exception {
        runOnMain(() -> {
            View view = hostView(handle);
            if (view != null) view.setId(id);
            return null;
        });
    }

    public static long findViewId(int id) {
        for (Map.Entry<Long, Object> entry : OBJECTS.entrySet()) {
            Object value = entry.getValue();
            if (value instanceof View && ((View) value).getId() == id) {
                return entry.getKey();
            }
        }
        Log.w(TAG, "findViewId miss 0x" + Integer.toHexString(id));
        return 0;
    }

    public static long createObject(String className, String constructorDescriptor,
                                    String encodedArgs) throws Exception {
        Class<?> owner = Class.forName(
                className, false, HostObjectBridge.class.getClassLoader());
        if (View.class.isAssignableFrom(owner)
                || android.view.GestureDetector.class.isAssignableFrom(owner)) {
            return runOnMain(() -> createObjectOnHost(
                    className, constructorDescriptor, encodedArgs));
        }
        return runHost(() ->
                createObjectOnHost(className, constructorDescriptor, encodedArgs));
    }

    private static long createObjectOnHost(String className,
                                           String constructorDescriptor,
                                           String encodedArgs) throws Exception {
        try {
            ClassLoader loader = HostObjectBridge.class.getClassLoader();
            Class<?> owner = Class.forName(className, false, loader);
            Class<?>[] types = parseParameterTypes(constructorDescriptor, loader);
            Object[] args = decodeArguments(types, encodedArgs);
            // The bridge cannot project a Guest collection graph into the host
            // adapter yet. Keep the host adapter structurally valid even when
            // the Guest collection or its string resource maps are opaque.
            // SimpleExpandableListAdapter indexes groupFrom by groupTo.length,
            // so passing an empty from array with a non-empty to array crashes
            // during the first host layout traversal.
            if (owner == android.widget.SimpleExpandableListAdapter.class
                    && args.length == 9) {
                boolean valid =
                        args[1] instanceof java.util.List
                                && !((java.util.List<?>) args[1]).isEmpty()
                                && args[3] instanceof String[]
                                && ((String[]) args[3]).length > 0
                                && args[4] instanceof int[]
                                && ((int[]) args[4]).length > 0
                                && args[5] instanceof java.util.List
                                && !((java.util.List<?>) args[5]).isEmpty()
                                && args[7] instanceof String[]
                                && ((String[]) args[7]).length > 0
                                && args[8] instanceof int[]
                                && ((int[]) args[8]).length > 0;
                if (!valid) {
                    ArrayList<Map<String, Object>> groups = new ArrayList<>();
                    Map<String, Object> group = new java.util.HashMap<>();
                    group.put("group", "");
                    groups.add(group);
                    ArrayList<List<Map<String, Object>>> children = new ArrayList<>();
                    ArrayList<Map<String, Object>> groupChildren = new ArrayList<>();
                    Map<String, Object> child = new java.util.HashMap<>();
                    child.put("child", "");
                    groupChildren.add(child);
                    children.add(groupChildren);
                    args[1] = groups;
                    args[3] = new String[] {"group"};
                    args[4] = new int[] {android.R.id.text1};
                    args[5] = children;
                    args[7] = new String[] {"child"};
                    args[8] = new int[] {android.R.id.text1};
                }
            }
            Constructor<?> constructor = null;
            for (Constructor<?> candidate : owner.getDeclaredConstructors()) {
                if (java.util.Arrays.equals(candidate.getParameterTypes(), types)) {
                    constructor = candidate;
                    break;
                }
            }
            if (constructor == null) {
                throw new NoSuchMethodException(className + constructorDescriptor);
            }
            constructor.setAccessible(true);
            return storeObject(constructor.newInstance(args));
        } catch (Throwable error) {
            if ("java.util.ArrayList".equals(className)
                    && "(Ljava/util/Collection;)V".equals(constructorDescriptor)) {
                return storeObject(new ArrayList<>());
            }
            if ("android.widget.ArrayAdapter".equals(className)
                    && constructorDescriptor.contains("[Ljava/lang/Object;")) {
                return storeObject(new android.widget.ArrayAdapter<>(
                        sActivity, android.R.layout.simple_list_item_1,
                        new Object[0]));
            }
            Log.e(TAG, "createObject failed class=" + className
                    + " descriptor=" + constructorDescriptor
                    + " args=" + encodedArgs, error);
            throw error;
        }
    }

    public static String invokeObject(long handle, String className, String methodName,
                                      String descriptor, String encodedArgs)
            throws Exception {
        // 句柄可能来自 createView（登记在 HOST_VIEWS）或 createObject（OBJECTS）：
        // 两张表都要查，否则宿主视图的调用会以 "unknown host object" 抛出。
        Object resolved = OBJECTS.get(handle);
        if (resolved == null) resolved = HOST_VIEWS.get(handle);
        if (resolved == null) {
            throw new IllegalStateException("unknown host object: " + handle);
        }
        final Object target = resolved;
        if (target instanceof View) {
            return runOnMain(() -> invokeReflective(
                    target, className, methodName, descriptor, encodedArgs, false));
        }
        return runHost(() -> invokeReflective(
                target, className, methodName, descriptor, encodedArgs, false));
    }

    public static String invokeStatic(String className, String methodName,
                                      String descriptor, String encodedArgs)
            throws Exception {
        return runHost(() -> invokeReflective(
                null, className, methodName, descriptor, encodedArgs, true));
    }

    public static String getStaticField(String className, String fieldName,
                                        String descriptor) throws Exception {
        return runHost(() -> {
            ClassLoader loader = HostObjectBridge.class.getClassLoader();
            Class<?> owner = Class.forName(className, false, loader);
            Field field = findField(owner, fieldName, descriptor);
            if (field == null) throw new NoSuchFieldException(className + "." + fieldName);
            if (!java.lang.reflect.Modifier.isStatic(field.getModifiers())) {
                throw new IllegalStateException("static mismatch: " + fieldName);
            }
            field.setAccessible(true);
            return encodeValue(field.get(null), field.getType());
        });
    }

    public static void setStaticField(String className, String fieldName,
                                      String descriptor, String encodedArgs)
            throws Exception {
        runHost(() -> {
            ClassLoader loader = HostObjectBridge.class.getClassLoader();
            Class<?> owner = Class.forName(className, false, loader);
            Field field = findField(owner, fieldName, descriptor);
            if (field == null) throw new NoSuchFieldException(className + "." + fieldName);
            if (!java.lang.reflect.Modifier.isStatic(field.getModifiers())) {
                throw new IllegalStateException("static mismatch: " + fieldName);
            }
            field.setAccessible(true);
            field.set(null, decodeArguments(
                    new Class<?>[]{field.getType()}, encodedArgs)[0]);
            return null;
        });
    }

    public static String getObjectField(long handle, String className, String fieldName,
                                        String descriptor) throws Exception {
        return runHost(() -> {
            Object target = OBJECTS.get(handle);
            if (target == null) {
                throw new IllegalStateException("unknown host object: " + handle);
            }
            ClassLoader loader = HostObjectBridge.class.getClassLoader();
            Class<?> owner = Class.forName(className, false, loader);
            Field field = findField(owner, fieldName, descriptor);
            if (field == null) throw new NoSuchFieldException(className + "." + fieldName);
            if (java.lang.reflect.Modifier.isStatic(field.getModifiers())) {
                throw new IllegalStateException("static mismatch: " + fieldName);
            }
            field.setAccessible(true);
            return encodeValue(field.get(target), field.getType());
        });
    }

    public static void setObjectField(long handle, String className, String fieldName,
                                      String descriptor, String encodedArgs)
            throws Exception {
        runHost(() -> {
            Object target = OBJECTS.get(handle);
            if (target == null) {
                throw new IllegalStateException("unknown host object: " + handle);
            }
            ClassLoader loader = HostObjectBridge.class.getClassLoader();
            Class<?> owner = Class.forName(className, false, loader);
            Field field = findField(owner, fieldName, descriptor);
            if (field == null) throw new NoSuchFieldException(className + "." + fieldName);
            if (java.lang.reflect.Modifier.isStatic(field.getModifiers())) {
                throw new IllegalStateException("static mismatch: " + fieldName);
            }
            field.setAccessible(true);
            field.set(target, decodeArguments(
                    new Class<?>[]{field.getType()}, encodedArgs)[0]);
            return null;
        });
    }

    private static String invokeReflective(Object target, String className,
                                           String methodName, String descriptor,
                                           String encodedArgs, boolean isStatic)
            throws Exception {
        ClassLoader loader = HostObjectBridge.class.getClassLoader();
        Class<?> owner = Class.forName(className, false, loader);
        Class<?>[] types = parseParameterTypes(descriptor, loader);
        if (target != null
                && "androidx.drawerlayout.widget.DrawerLayout".equals(
                        target.getClass().getName())) {
            // DrawerLayout's default animation is driven by guest frame ticks.
            // A host materialized drawer should open/close at input speed.
            if (("openDrawer".equals(methodName) || "closeDrawer".equals(methodName))
                    && types.length == 1 && types[0] == int.class) {
                int gravity = ((Number) decodeArguments(types, encodedArgs)[0]).intValue();
                Method fast = target.getClass().getMethod(
                        methodName, int.class, boolean.class);
                fast.setAccessible(true);
                fast.invoke(target, gravity, false);
                return "n:";
            }
        }
        Method method = findMethod(owner, methodName, types);
        if (method == null) throw new NoSuchMethodException(
                className + "." + methodName + descriptor);
        if (java.lang.reflect.Modifier.isStatic(method.getModifiers()) != isStatic) {
            throw new IllegalStateException("static mismatch: " + methodName);
        }
        if (target instanceof android.media.MediaPlayer) {
            String fallback = mediaPlayerFallback(methodName);
            if (fallback != null) return fallback;
        }
        if (target instanceof android.widget.Toolbar) {
            android.widget.Toolbar toolbar = (android.widget.Toolbar) target;
            Object[] decoded = decodeArguments(types, encodedArgs);
            if ("setTitle".equals(methodName) && types.length == 1
                    && types[0] == CharSequence.class) {
                toolbar.setTitle((CharSequence) decoded[0]);
                toolbar.setTitleTextColor(0xFF0E3731);
                return "n:";
            }
            if ("setSubtitle".equals(methodName) && types.length == 1
                    && types[0] == CharSequence.class) {
                toolbar.setSubtitle((CharSequence) decoded[0]);
                toolbar.setSubtitleTextColor(0xFF50635F);
                return "n:";
            }
            if ("setNavigationIcon".equals(methodName) && types.length == 1
                    && types[0] == int.class) {
                int resource = ((Number) decoded[0]).intValue();
                toolbar.setNavigationIcon(resource == 0 ? null : HAMBURGER);
                return "n:";
            }
        }
        if (target instanceof android.widget.VideoView) {
            switch (methodName) {
                case "setVideoPath":
                case "setVideoURI":
                case "start":
                case "pause":
                case "stopPlayback":
                case "suspend":
                case "resume":
                case "seekTo":
                case "setOnPreparedListener":
                case "setOnErrorListener":
                case "setOnCompletionListener":
                    return "n:";
                case "getDuration":
                case "getCurrentPosition":
                    return "i:0";
                case "isPlaying":
                case "canPause":
                case "canSeekBackward":
                case "canSeekForward":
                    return "z:false";
                default:
                    break;
            }
        }
        method.setAccessible(true);
        Object result;
        try {
            result = method.invoke(
                    target, decodeArguments(types, encodedArgs));
        } catch (java.lang.reflect.InvocationTargetException error) {
            if (target instanceof android.media.MediaPlayer) {
                switch (methodName) {
                    case "prepare":
                    case "prepareAsync":
                    case "start":
                    case "pause":
                    case "stop":
                    case "release":
                    case "reset":
                    case "setLooping":
                    case "setVolume":
                        return "n:";
                    case "setPreferredDevice":
                        return "z:false";
                    case "getDuration":
                    case "getCurrentPosition":
                        return "i:0";
                    default:
                        break;
                }
            }
            if (target instanceof android.widget.TextView
                    && "setText".equals(methodName)
                    && types.length == 1 && types[0] == int.class) {
                ((android.widget.TextView) target).setText("");
                return "n:";
            }
            if (target instanceof android.widget.Toolbar
                    && ("setNavigationIcon".equals(methodName)
                    || "setLogo".equals(methodName))
                    && types.length == 1 && types[0] == int.class) {
                if ("setLogo".equals(methodName)) {
                    ((android.widget.Toolbar) target).setLogo(null);
                } else {
                    int resource = ((Number) decodeArguments(
                            types, encodedArgs)[0]).intValue();
                    ((android.widget.Toolbar) target).setNavigationIcon(
                            resource == 0 ? null : HAMBURGER);
                }
                return "n:";
            }
            // 反射调用内部抛错：把 cause 的类型/消息/前几帧栈一起带出去，
            // 否则宿主侧只剩一句 InvocationTargetException，定位不到失败点。
            Throwable cause = error.getCause() != null ? error.getCause() : error;
            StringBuilder detail = new StringBuilder();
            detail.append(cause.getClass().getName()).append(": ")
                    .append(cause.getMessage());
            StackTraceElement[] frames = cause.getStackTrace();
            int limit = Math.min(frames.length, 6);
            for (int i = 0; i < limit; i++) {
                detail.append(" | ").append(frames[i].toString());
            }
            throw new IllegalStateException(
                    "invoke " + className + "." + methodName + descriptor
                            + " -> " + detail, cause);
        }
        return encodeValue(result, method.getReturnType());
    }

    private static Object[] decodeArguments(Class<?>[] types, String encoded)
            throws Exception {
        ArrayList<String> values = new ArrayList<>();
        int start = 0;
        while (start <= encoded.length()) {
            int end = encoded.indexOf('\n', start);
            if (end < 0) end = encoded.length();
            values.add(encoded.substring(start, end));
            if (end == encoded.length()) break;
            start = end + 1;
        }
        if (encoded.isEmpty()) values.clear();
        if (values.size() != types.length) {
            throw new IllegalArgumentException("argument count mismatch");
        }
        Object[] out = new Object[types.length];
        for (int i = 0; i < types.length; i++) {
            String value = values.get(i);
            if ("n:".equals(value)) out[i] = null;
            else if (value.startsWith("s:")) out[i] = unescapeArg(value.substring(2));
            else if (value.startsWith("a:") && types[i].isArray()) {
                out[i] = decodeArrayValue(value.substring(2), types[i]);
            }
            else if (value.startsWith("m:")
                    && android.view.MotionEvent.class.isAssignableFrom(types[i])) {
                out[i] = decodeMotionEvent(value.substring(2));
            }
            else if (value.startsWith("h:")) out[i] = OBJECTS.get(
                    Long.parseLong(value.substring(2)));
            else if (value.startsWith("g:")) {
                if (android.content.Context.class.isAssignableFrom(types[i])) {
                    out[i] = sActivity;
                } else if (types[i] == java.util.concurrent.ThreadFactory.class) {
                    out[i] = java.util.concurrent.Executors.defaultThreadFactory();
                } else {
                    out[i] = null;
                }
            } else if (value.startsWith("o:")) out[i] = new GuestObjectProxy(
                    Long.parseLong(value.substring(2)));
            else if (value.startsWith("z:")) out[i] = Boolean.parseBoolean(value.substring(2));
            else if (value.startsWith("b:")) out[i] = Byte.parseByte(value.substring(2));
            else if (value.startsWith("c:")) out[i] = (char) Integer.parseInt(value.substring(2));
            else if (value.startsWith("q:")) out[i] = Short.parseShort(value.substring(2));
            else if (value.startsWith("i:")) out[i] = Integer.parseInt(value.substring(2));
            else if (value.startsWith("j:")) out[i] = Long.parseLong(value.substring(2));
            else if (value.startsWith("f:")) out[i] = Float.parseFloat(value.substring(2));
            else if (value.startsWith("d:")) out[i] = Double.parseDouble(value.substring(2));
            else throw new IllegalArgumentException("bad argument: " + value);
        }
        return out;
    }

    private static Object decodeArrayValue(String payload, Class<?> arrayType) {
        int cursor = payload.indexOf(':');
        if (cursor < 0) throw new IllegalArgumentException("bad array");
        int length = Integer.parseInt(payload.substring(0, cursor));
        cursor++;
        Class<?> component = arrayType.getComponentType();
        Object array = Array.newInstance(component, length);
        for (int i = 0; i < length; i++) {
            int separator = payload.indexOf(':', cursor);
            if (separator < 0) throw new IllegalArgumentException("bad array item");
            int size = Integer.parseInt(payload.substring(cursor, separator));
            cursor = separator + 1;
            String element = payload.substring(cursor, cursor + size);
            cursor += size;
            Array.set(array, i, decodeScalar(element, component));
        }
        return array;
    }

    /** 还原 C++ 侧 EscapeBridgeString 的转义（%25/%0A/%0D）。 */
    private static String unescapeArg(String text) {
        if (text.indexOf('%') < 0) return text;
        StringBuilder out = new StringBuilder(text.length());
        for (int i = 0; i < text.length(); i++) {
            char ch = text.charAt(i);
            if (ch == '%' && i + 2 < text.length()) {
                String code = text.substring(i + 1, i + 3);
                if ("25".equals(code)) { out.append('%'); i += 2; continue; }
                if ("0A".equals(code)) { out.append('\n'); i += 2; continue; }
                if ("0D".equals(code)) { out.append('\r'); i += 2; continue; }
            }
            out.append(ch);
        }
        return out.toString();
    }

    private static Object decodeScalar(String value, Class<?> type) {
        if ("n:".equals(value)) return null;
        if (value.startsWith("s:")) return value.substring(2);
        if (value.startsWith("z:")) return Boolean.parseBoolean(value.substring(2));
        if (value.startsWith("b:")) return Byte.parseByte(value.substring(2));
        if (value.startsWith("c:")) return (char) Integer.parseInt(value.substring(2));
        if (value.startsWith("q:")) return Short.parseShort(value.substring(2));
        if (value.startsWith("i:")) return Integer.parseInt(value.substring(2));
        if (value.startsWith("j:")) return Long.parseLong(value.substring(2));
        if (value.startsWith("f:")) return Float.parseFloat(value.substring(2));
        if (value.startsWith("d:")) return Double.parseDouble(value.substring(2));
        if (value.startsWith("h:")) {
            return OBJECTS.get(Long.parseLong(value.substring(2)));
        }
        throw new IllegalArgumentException("bad array element: " + value);
    }

    private static android.view.MotionEvent decodeMotionEvent(String payload) {
        String[] sections = payload.split(";");
        String[] header = sections[0].split(",");
        int action = Integer.parseInt(header[0]);
        long downTime = Long.parseLong(header[1]);
        long eventTime = Long.parseLong(header[2]);
        int metaState = Integer.parseInt(header[3]);
        int source = Integer.parseInt(header[4]);
        int flags = Integer.parseInt(header[5]);
        int deviceId = Integer.parseInt(header[6]);
        int edgeFlags = Integer.parseInt(header[7]);
        int pointerCount = Math.max(1, Integer.parseInt(header[8]));
        android.view.MotionEvent.PointerProperties[] properties =
                new android.view.MotionEvent.PointerProperties[pointerCount];
        android.view.MotionEvent.PointerCoords[] coords =
                new android.view.MotionEvent.PointerCoords[pointerCount];
        for (int i = 0; i < pointerCount; i++) {
            String[] pointer = sections[i + 1].split(",");
            properties[i] = new android.view.MotionEvent.PointerProperties();
            properties[i].id = Integer.parseInt(pointer[0]);
            properties[i].toolType = android.view.MotionEvent.TOOL_TYPE_FINGER;
            coords[i] = new android.view.MotionEvent.PointerCoords();
            coords[i].x = Float.parseFloat(pointer[1]);
            coords[i].y = Float.parseFloat(pointer[2]);
            coords[i].pressure = 1f;
            coords[i].size = 1f;
            coords[i].touchMajor = 1f;
            coords[i].touchMinor = 1f;
        }
        return android.view.MotionEvent.obtain(
                downTime, eventTime, action, pointerCount, properties, coords,
                metaState, 0, 1f, 1f, deviceId, edgeFlags, source, flags);
    }

    private static String encodeValue(Object value, Class<?> declaredType) {
        if (value == null) return "n:";
        if (value instanceof GuestObjectProxy) {
            return "o:" + ((GuestObjectProxy) value).id;
        }
        if (value instanceof String) return "s:" + value;
        if (declaredType.isArray() && value.getClass().isArray()) {
            Class<?> componentType = declaredType.getComponentType();
            if (!componentType.isPrimitive()) {
                int length = Array.getLength(value);
                StringBuilder encoded = new StringBuilder("a:")
                        .append(length).append(':');
                for (int i = 0; i < length; i++) {
                    String element = encodeValue(
                            Array.get(value, i), componentType);
                    encoded.append(element.length()).append(':').append(element);
                }
                return encoded.toString();
            }
        }
        if (!declaredType.isPrimitive()) {
            return "h:" + storeObject(value);
        }
        if (value instanceof Boolean) return "z:" + value;
        if (value instanceof Byte) return "b:" + value;
        if (value instanceof Character) return "c:" + (int) ((Character) value).charValue();
        if (value instanceof Short) return "q:" + value;
        if (value instanceof Integer) return "i:" + value;
        if (value instanceof Long) return "j:" + value;
        if (value instanceof Float) return "f:" + value;
        if (value instanceof Double) return "d:" + value;
        throw new IllegalArgumentException(
                "unsupported bridge result: " + value.getClass().getName());
    }

    private static long storeObject(Object value) {
        synchronized (OBJECT_HANDLES) {
            Long existing = OBJECT_HANDLES.get(value);
            if (existing != null) return existing;
            long handle = NEXT_VIEW_HANDLE.getAndIncrement();
            OBJECTS.put(handle, value);
            OBJECT_HANDLES.put(value, handle);
            return handle;
        }
    }

    private static String mediaPlayerFallback(String methodName) {
        switch (methodName) {
            case "setDataSource":
            case "prepare":
            case "prepareAsync":
            case "start":
            case "pause":
            case "stop":
            case "release":
            case "reset":
            case "setLooping":
            case "setVolume":
                return "n:";
            case "setPreferredDevice":
                return "z:false";
            case "getDuration":
            case "getCurrentPosition":
            case "getVideoWidth":
            case "getVideoHeight":
                return "i:0";
            case "isPlaying":
            case "isLooping":
                return "z:false";
            default:
                return null;
        }
    }

    private static void releaseObject(long handle) {
        Object value = OBJECTS.remove(handle);
        if (value != null) OBJECT_HANDLES.remove(value);
    }

    private static Method findMethod(Class<?> owner, String name, Class<?>[] types) {
        for (Method method : owner.getDeclaredMethods()) {
            if (method.getName().equals(name)
                    && java.util.Arrays.equals(method.getParameterTypes(), types)) {
                return method;
            }
        }
        for (Class<?> interfaceType : owner.getInterfaces()) {
            Method found = findMethod(interfaceType, name, types);
            if (found != null) return found;
        }
        Class<?> parent = owner.getSuperclass();
        return parent == null ? null : findMethod(parent, name, types);
    }

    private static Field findField(Class<?> owner, String name, String descriptor) {
        for (Field field : owner.getDeclaredFields()) {
            if (field.getName().equals(name)
                    && typeDescriptor(field.getType()).equals(descriptor)) {
                return field;
            }
        }
        for (Class<?> interfaceType : owner.getInterfaces()) {
            Field found = findField(interfaceType, name, descriptor);
            if (found != null) return found;
        }
        Class<?> parent = owner.getSuperclass();
        return parent == null ? null : findField(parent, name, descriptor);
    }

    private static Class<?>[] parseParameterTypes(String descriptor, ClassLoader loader)
            throws ClassNotFoundException {
        int open = descriptor.indexOf('(');
        int close = descriptor.indexOf(')', open + 1);
        if (open != 0 || close < 0) throw new IllegalArgumentException(descriptor);
        ArrayList<Class<?>> types = new ArrayList<>();
        int[] cursor = {open + 1};
        while (cursor[0] < close) types.add(parseType(descriptor, cursor, loader));
        return types.toArray(new Class<?>[0]);
    }

    private static Class<?> parseType(String descriptor, int[] cursor, ClassLoader loader)
            throws ClassNotFoundException {
        int dimensions = 0;
        while (descriptor.charAt(cursor[0]) == '[') {
            dimensions++;
            cursor[0]++;
        }
        char type = descriptor.charAt(cursor[0]++);
        Class<?> parsed;
        switch (type) {
            case 'V': parsed = void.class; break;
            case 'Z': parsed = boolean.class; break;
            case 'B': parsed = byte.class; break;
            case 'S': parsed = short.class; break;
            case 'C': parsed = char.class; break;
            case 'I': parsed = int.class; break;
            case 'J': parsed = long.class; break;
            case 'F': parsed = float.class; break;
            case 'D': parsed = double.class; break;
            case 'L': {
                int end = descriptor.indexOf(';', cursor[0]);
                String name = descriptor.substring(cursor[0], end).replace('/', '.');
                cursor[0] = end + 1;
                parsed = Class.forName(name, false, loader);
                break;
            }
            default: throw new IllegalArgumentException(descriptor);
        }
        return dimensions == 0 ? parsed : Array.newInstance(parsed, 0).getClass();
    }

    private static String typeDescriptor(Class<?> type) {
        if (type.isArray()) return "[" + typeDescriptor(type.getComponentType());
        if (!type.isPrimitive()) return "L" + type.getName().replace('.', '/') + ";";
        if (type == void.class) return "V";
        if (type == boolean.class) return "Z";
        if (type == byte.class) return "B";
        if (type == short.class) return "S";
        if (type == char.class) return "C";
        if (type == int.class) return "I";
        if (type == long.class) return "J";
        if (type == float.class) return "F";
        if (type == double.class) return "D";
        throw new IllegalArgumentException(type.getName());
    }

    public static synchronized void start() {
        if (sThread != null) return;
        sThread = BridgePump.start("dexvm-host-ui", NativeBridge::nativeUiTake,
                HostObjectBridge::dispatch);
    }

    private static void dispatch(byte[] request) {
        ByteBuffer buffer = ByteBuffer.wrap(request).order(ByteOrder.LITTLE_ENDIAN);
        int kind = buffer.getInt();
        int first = buffer.getInt();
        int second = buffer.getInt();
        GuestSessionGateway gateway = HostApplication.sessionGateway();
        if (gateway == null) return;
        gateway.runOnUiThread(() -> apply(gateway, kind, first, second));
    }

    private static void apply(GuestSessionGateway gateway, int kind, int first, int second) {
        boolean applied = false;
        try {
            if (kind == 4) {
                applied = gateway.showIme();
            } else if (kind == 5) {
                applied = gateway.hideIme();
            } else {
                Window window = gateway.getWindow();
                WindowInsetsController controller =
                        window == null ? null : window.getInsetsController();
                if (controller != null) {
                    if (kind == 1) {
                        controller.show(first);
                    } else if (kind == 2) {
                        controller.hide(first);
                    } else if (kind == 3) {
                        controller.setSystemBarsAppearance(first, second);
                    }
                    applied = kind >= 1 && kind <= 3;
                }
            }
        } catch (Throwable error) {
            Log.w(TAG, "window request failed kind=" + kind, error);
        } finally {
            NativeBridge.nativeUiApplied(kind, applied);
        }
    }

    private static View requireView(long handle) {
        View view = HOST_VIEWS.get(handle);
        if (view == null) throw new IllegalStateException("unknown host View: " + handle);
        return view;
    }

    private static <T> T runOnMain(Callable<T> action) throws Exception {
        Handler handler = sMainHandler;
        if (handler == null) throw new IllegalStateException("HostObjectBridge not installed");
        if (Looper.myLooper() == Looper.getMainLooper()) return action.call();
        CountDownLatch done = new CountDownLatch(1);
        AtomicReference<T> value = new AtomicReference<>();
        AtomicReference<Throwable> failure = new AtomicReference<>();
        handler.post(() -> {
            try {
                value.set(action.call());
            } catch (Throwable error) {
                failure.set(error);
            } finally {
                done.countDown();
            }
        });
        if (!done.await(5000, TimeUnit.MILLISECONDS)) {
            throw new IllegalStateException("host UI bridge timeout");
        }
        if (failure.get() != null) {
            // 把真实原因并进消息：只抛包装异常时，VM 侧日志只能看到
            // "host UI bridge failure"，无法判断是签名不匹配、目标不可达还是
            // 反射调用本身抛错。
            throw new IllegalStateException(
                    "host UI bridge failure: " + failure.get(), failure.get());
        }
        return value.get();
    }

    private static <T> T runHost(Callable<T> action) throws Exception {
        Future<T> future = HOST_REFLECTION.submit(action);
        try {
            return future.get(10, TimeUnit.SECONDS);
        } catch (ExecutionException error) {
            Throwable cause = error.getCause();
            if (cause instanceof Exception) throw (Exception) cause;
            if (cause instanceof Error) throw (Error) cause;
            throw new IllegalStateException("host reflection failed", cause);
        } catch (TimeoutException error) {
            future.cancel(true);
            throw new IllegalStateException("host reflection timeout", error);
        }
    }
}
