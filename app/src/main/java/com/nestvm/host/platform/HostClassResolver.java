package com.nestvm.host.platform;

import android.app.Activity;
import android.util.Log;
import android.view.View;

import java.lang.reflect.Constructor;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Deque;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

/** Host reflection fallback for classes not supplied by Guest DEX. */
public final class HostClassResolver {
    private static final String TAG = "NestVmHostClass";

    private HostClassResolver() {
    }

    // 借用锚点：nativeCreateAppProcess 传入的 hostContext.getClassLoader()。
    // 类元数据解析走宿主真实 loader（借用），而不是本类固定的 loader；未设置时回落。
    private static volatile ClassLoader sBorrowLoader;
    private static final ClassLoader SELF_LOADER =
            HostClassResolver.class.getClassLoader();

    public static void useClassLoader(ClassLoader loader) {
        sBorrowLoader = loader;
    }

    private static ClassLoader resolveLoader() {
        ClassLoader loader = sBorrowLoader;
        return loader != null ? loader : SELF_LOADER;
    }

    /** Resolves an XML tag without maintaining a per-widget allowlist. */
    public static String resolveViewTag(String tag) {
        if (tag == null || tag.isEmpty()) return "";
        ArrayList<String> candidates = new ArrayList<>();
        if (tag.indexOf('.') > 0) {
            candidates.add(tag);
        } else {
            candidates.add("android.widget." + tag);
            candidates.add("android.view." + tag);
            candidates.add("android.webkit." + tag);
            candidates.add("android.app." + tag);
        }
        for (String candidate : candidates) {
            try {
                Class<?> type = Class.forName(
                        candidate, false, resolveLoader());
                if (View.class.isAssignableFrom(type)) return descriptor(type);
            } catch (ClassNotFoundException ignored) {
            } catch (Throwable error) {
                Log.w(TAG, "resolveViewTag candidate failed: " + candidate, error);
            }
        }
        return "";
    }

    public static String resolveScannedClasses(String encodedNames) {
        int total = 0;
        int resolved = 0;
        int views = 0;
        int activities = 0;
        StringBuilder missing = new StringBuilder();
        if (encodedNames != null) {
            for (String line : encodedNames.split("\n")) {
                String name = line.trim();
                if (name.isEmpty()) continue;
                total++;
                try {
                    Class<?> type = Class.forName(
                            name, false, resolveLoader());
                    resolved++;
                    if (View.class.isAssignableFrom(type)) views++;
                    if (Activity.class.isAssignableFrom(type)) activities++;
                } catch (Throwable ignored) {
                    if (missing.length() < 800) {
                        if (missing.length() > 0) missing.append(',');
                        missing.append(name);
                    }
                }
            }
        }
        return "classes=" + total + " resolved=" + resolved
                + " missing=" + (total - resolved)
                + " views=" + views + " activities=" + activities
                + " missingSample=" + missing;
    }

    public static String describeScannedClasses(String encodedNames) {
        try {
            StringBuilder out = new StringBuilder();
            if (encodedNames == null) return "";
            Deque<Class<?>> pending = new ArrayDeque<>();
            for (String line : encodedNames.split("\n")) {
                String name = line.trim();
                if (name.isEmpty()) continue;
                try {
                    pending.addLast(Class.forName(
                            name, false, resolveLoader()));
                } catch (Throwable ignored) {
                }
            }
            Set<String> visited = new HashSet<>();
            while (!pending.isEmpty()) {
                Class<?> type = pending.removeFirst();
                if (!visited.add(type.getName())) continue;
                if (out.length() > 0) out.append('\n');
                out.append(descriptor(type))
                        .append('|')
                        .append(descriptor(type.getSuperclass()))
                        .append('|');
                Class<?>[] interfaces = type.getInterfaces();
                for (int i = 0; i < interfaces.length; i++) {
                    if (i > 0) out.append(',');
                    out.append(descriptor(interfaces[i]));
                    pending.addLast(interfaces[i]);
                }
                out.append('|').append(type.getModifiers());
                Class<?> parent = type.getSuperclass();
                if (parent != null) pending.addLast(parent);
            }
            return out.toString();
        } catch (Throwable error) {
            Log.e(TAG, "describeScannedClasses failed input=" + encodedNames, error);
            return "";
        }
    }

    public static String describeScannedMethods(String encodedReferences) {
        StringBuilder out = new StringBuilder();
        if (encodedReferences == null) return "";
        for (String line : encodedReferences.split("\n")) {
            int open = line.indexOf('(');
            int close = line.lastIndexOf(')');
            int dot = open > 0 ? line.lastIndexOf('.', open) : -1;
            if (dot <= 0 || close <= open) continue;
            String ownerDescriptor = line.substring(0, dot);
            if (!ownerDescriptor.startsWith("L") || !ownerDescriptor.endsWith(";")) {
                continue;
            }
            String ownerName = ownerDescriptor.substring(1, ownerDescriptor.length() - 1)
                    .replace('/', '.');
            String methodName = line.substring(dot + 1, open);
            String parameterText = line.substring(open + 1, close);
            String returnDescriptor = line.substring(close + 1);
            try {
                Class<?> owner = Class.forName(
                        ownerName, false, resolveLoader());
                int modifiers;
                if ("<init>".equals(methodName)) {
                    Constructor<?> constructor = findConstructor(owner, parameterText);
                    if (constructor == null) continue;
                    modifiers = constructor.getModifiers();
                } else {
                    Method method = findMethod(
                            owner, methodName, parameterText, returnDescriptor);
                    if (method == null) continue;
                    modifiers = method.getModifiers();
                }
                if (out.length() > 0) out.append('\n');
                out.append(ownerDescriptor).append('|')
                        .append(methodName).append('|')
                        .append(parameterText).append('|')
                        .append(returnDescriptor).append('|')
                        .append(modifiers);
            } catch (Throwable error) {
                Log.w(TAG, "method reflection failed: " + ownerName + "." + methodName);
            }
        }
        return out.toString();
    }

    public static String describeScannedFields(String encodedReferences) {
        StringBuilder out = new StringBuilder();
        if (encodedReferences == null) return "";
        for (String line : encodedReferences.split("\n")) {
            int colon = line.lastIndexOf(':');
            int dot = colon > 0 ? line.lastIndexOf('.', colon) : -1;
            if (dot <= 0 || colon <= dot) continue;
            String ownerDescriptor = line.substring(0, dot);
            if (!ownerDescriptor.startsWith("L") || !ownerDescriptor.endsWith(";")) {
                continue;
            }
            String ownerName = ownerDescriptor.substring(1, ownerDescriptor.length() - 1)
                    .replace('/', '.');
            String fieldName = line.substring(dot + 1, colon);
            String fieldDescriptor = line.substring(colon + 1);
            try {
                Class<?> owner = Class.forName(
                        ownerName, false, resolveLoader());
                Field field = findField(owner, fieldName, fieldDescriptor);
                if (field == null) continue;
                if (out.length() > 0) out.append('\n');
                out.append(ownerDescriptor).append('|')
                        .append(fieldName).append('|')
                        .append(fieldDescriptor).append('|')
                        .append(field.getModifiers());
                // 静态字段的常量值：反射 dump 只给结构，值在这里一并快照，
                // 借用壳的静态读才有真实常量（否则恒为 0/null）。
                String encodedValue = encodeStaticValue(field);
                if (!encodedValue.isEmpty()) {
                    out.append('|').append(encodedValue);
                }
            } catch (Throwable error) {
                Log.w(TAG, "field reflection failed: " + ownerName + "." + fieldName);
            }
        }
        return out.toString();
    }

    public static String describeClassMethods(String ownerName) {
        try {
            Class<?> owner = Class.forName(
                    ownerName, false, resolveLoader());
            String ownerDescriptor = descriptor(owner);
            StringBuilder out = new StringBuilder();
            for (Constructor<?> constructor : owner.getDeclaredConstructors()) {
                appendMethod(out, ownerDescriptor, "<init>",
                        parameters(constructor.getParameterTypes()), "V",
                        constructor.getModifiers());
            }
            for (Method method : owner.getDeclaredMethods()) {
                if (method.isSynthetic() || method.isBridge()) continue;
                appendMethod(out, ownerDescriptor, method.getName(),
                        parameters(method.getParameterTypes()),
                        descriptor(method.getReturnType()), method.getModifiers());
            }
            return out.toString();
        } catch (Throwable error) {
            Log.w(TAG, "dynamic method reflection failed: " + ownerName, error);
            return "";
        }
    }

    public static String describeClassFields(String ownerName) {
        try {
            Class<?> owner = Class.forName(
                    ownerName, false, resolveLoader());
            String ownerDescriptor = descriptor(owner);
            StringBuilder out = new StringBuilder();
            for (Field field : owner.getDeclaredFields()) {
                if (field.isSynthetic()) continue;
                if (out.length() > 0) out.append('\n');
                out.append(ownerDescriptor).append('|')
                        .append(field.getName()).append('|')
                        .append(descriptor(field.getType())).append('|')
                        .append(field.getModifiers());
            }
            return out.toString();
        } catch (Throwable error) {
            Log.w(TAG, "dynamic field reflection failed: " + ownerName, error);
            return "";
        }
    }

    /** 静态字段常量值编码：i:/j:/f:/d:/s: 前缀，空串表示不采集。 */
    private static String encodeStaticValue(Field field) {
        if ((field.getModifiers() & java.lang.reflect.Modifier.STATIC) == 0) {
            return "";
        }
        try {
            field.setAccessible(true);
            Class<?> type = field.getType();
            if (type == boolean.class) {
                return "i:" + (field.getBoolean(null) ? 1 : 0);
            }
            if (type == byte.class || type == short.class || type == char.class
                    || type == int.class) {
                return "i:" + field.getInt(null);
            }
            if (type == long.class) {
                return "j:" + field.getLong(null);
            }
            if (type == float.class) {
                return "f:" + Integer.toHexString(
                        Float.floatToRawIntBits(field.getFloat(null)));
            }
            if (type == double.class) {
                return "d:" + Long.toHexString(
                        Double.doubleToRawLongBits(field.getDouble(null)));
            }
            if (type == String.class) {
                Object value = field.get(null);
                return value == null ? "" : "s:" + escapeValue(String.valueOf(value));
            }
        } catch (Throwable ignored) {
            // 不可读/不可达的常量按“未采集”处理，不阻塞其余元数据。
        }
        return "";
    }

    /** 值与行内分隔符冲突时的转义（%25/%7C/%0A/%0D）。 */
    private static String escapeValue(String text) {
        StringBuilder out = new StringBuilder(text.length());
        for (int i = 0; i < text.length(); i++) {
            char c = text.charAt(i);
            if (c == '%') out.append("%25");
            else if (c == '|') out.append("%7C");
            else if (c == '\n') out.append("%0A");
            else if (c == '\r') out.append("%0D");
            else out.append(c);
        }
        return out.toString();
    }

    private static void appendMethod(StringBuilder out, String owner,
                                     String name, String parameters,
                                     String returnDescriptor, int modifiers) {
        if (out.length() > 0) out.append('\n');
        out.append(owner).append('|')
                .append(name).append('|')
                .append(parameters).append('|')
                .append(returnDescriptor).append('|')
                .append(modifiers);
    }

    private static Constructor<?> findConstructor(Class<?> type, String parameters) {
        for (Constructor<?> constructor : type.getDeclaredConstructors()) {
            if (parameters(constructor.getParameterTypes()).equals(parameters)) {
                return constructor;
            }
        }
        return null;
    }

    private static Method findMethod(Class<?> type, String name, String parameters,
                                     String returnDescriptor) {
        for (Method method : type.getDeclaredMethods()) {
            if (!method.getName().equals(name)) continue;
            if (!descriptor(method.getReturnType()).equals(returnDescriptor)) continue;
            if (parameters(method.getParameterTypes()).equals(parameters)) return method;
        }
        for (Class<?> interfaceType : type.getInterfaces()) {
            Method match = findMethod(interfaceType, name, parameters, returnDescriptor);
            if (match != null) return match;
        }
        Class<?> parent = type.getSuperclass();
        return parent == null ? null
                : findMethod(parent, name, parameters, returnDescriptor);
    }

    private static Field findField(Class<?> type, String name, String typeDescriptor) {
        for (Field field : type.getDeclaredFields()) {
            if (field.getName().equals(name)
                    && descriptor(field.getType()).equals(typeDescriptor)) {
                return field;
            }
        }
        for (Class<?> interfaceType : type.getInterfaces()) {
            Field match = findField(interfaceType, name, typeDescriptor);
            if (match != null) return match;
        }
        Class<?> parent = type.getSuperclass();
        return parent == null ? null : findField(parent, name, typeDescriptor);
    }

    private static String parameters(Class<?>[] types) {
        StringBuilder out = new StringBuilder();
        for (Class<?> type : types) out.append(descriptor(type));
        return out.toString();
    }

    private static String descriptor(Class<?> type) {
        if (type == null) return "";
        if (type.isArray()) return "[" + descriptor(type.getComponentType());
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
        return "V";
    }
}
