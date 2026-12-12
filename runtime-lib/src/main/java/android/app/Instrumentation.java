package android.app;

/**
 * AOSP android.app.Instrumentation 的 guest 面。
 *
 * <p>生命周期链里它只是 {@code Activity.attach(...)} 的一个入参，AOSP 中
 * 承载 "instrumentation 回调" 钩子；VM 目前不需要真回调，故只保留类型与构造。
 * 之前 lib 缺这个类，driver 只能拿到宿主桥接出来的 Instrumentation 实例——那正是
 * "进 VM 后还和宿主有关系" 的一处。
 */
public class Instrumentation {
    public Instrumentation() {
    }
}
