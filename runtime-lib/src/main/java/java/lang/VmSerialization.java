package java.lang;

import java.lang.reflect.Constructor;

/**
 * VM 序列化构造器钩子（编译期脚手架）：实现由 libnestvm.so 内建类提供
 * （core/builtins_reflect.cc 注册 intrinsic；builtin_classes.def 排除本类
 * 的 Java 版本，双实现零容忍——本文件仅让 lib 源码可编译）。
 *
 * 对齐 OpenJDK/Android 语义：ObjectStreamClass.getSerializableConstructor
 * 经 ReflectionFactory.newConstructorForSerialization 取得合成 Constructor，
 * 其 newInstance 分配实例且只调用“第一个非 Serializable 超类”的无参构造器
 * （Java Object Serialization 规范 3.1），不要求目标类自身有无参构造器。
 */
public final class VmSerialization {
    private VmSerialization() {}

    /** 为目标类创建合成序列化构造器；超出 Java 序列化语义时返回 null。 */
    public static Constructor<?> newSerializationConstructor(Class<?> cl) {
        throw new UnsupportedOperationException(
                "VmSerialization.newSerializationConstructor: VM intrinsic");
    }
}
