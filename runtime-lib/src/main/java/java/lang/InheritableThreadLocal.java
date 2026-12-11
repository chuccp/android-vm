package java.lang;

/**
 * ThreadLocal values copied from the constructing parent thread.
 */
public class InheritableThreadLocal<T> extends ThreadLocal<T> {
    @Override
    protected T childValue(T parentValue) {
        return parentValue;
    }

    @Override
    ThreadLocalMap getMap(Thread thread) {
        return thread.inheritableThreadLocals;
    }

    @Override
    void createMap(Thread thread, T firstValue) {
        thread.inheritableThreadLocals = new ThreadLocalMap(this, firstValue);
    }
}
