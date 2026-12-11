package java.lang;

import java.lang.ref.WeakReference;
import java.util.function.Supplier;

/**
 * Guest Java ThreadLocal state backed by a per-Thread map.
 *
 * <p>The VM supplies Thread identity and GC semantics; this class owns the
 * weak-key map and its remove/cleanup behavior.
 */
public class ThreadLocal<T> {
    private static final int HASH_INCREMENT = 0x61c88647;
    private static int nextHashCode;

    private final int threadLocalHashCode = nextThreadLocalHashCode();

    public ThreadLocal() {
    }

    private static synchronized int nextThreadLocalHashCode() {
        int result = nextHashCode;
        nextHashCode += HASH_INCREMENT;
        return result;
    }

    protected T initialValue() {
        return null;
    }

    public static <S> ThreadLocal<S> withInitial(Supplier<? extends S> supplier) {
        if (supplier == null) throw new NullPointerException("supplier");
        return new SuppliedThreadLocal<S>(supplier);
    }

    public T get() {
        Thread thread = Thread.currentThread();
        ThreadLocalMap map = getMap(thread);
        if (map != null) {
            ThreadLocalMap.Entry entry = map.getEntry(this);
            if (entry != null) {
                @SuppressWarnings("unchecked")
                T value = (T) entry.value;
                return value;
            }
        }
        return setInitialValue(thread);
    }

    public void set(T value) {
        Thread thread = Thread.currentThread();
        ThreadLocalMap map = getMap(thread);
        if (map != null) {
            map.set(this, value);
        } else {
            createMap(thread, value);
        }
    }

    public void remove() {
        ThreadLocalMap map = getMap(Thread.currentThread());
        if (map != null) map.remove(this);
    }

    protected T childValue(T parentValue) {
        return parentValue;
    }

    ThreadLocalMap getMap(Thread thread) {
        return thread.threadLocals;
    }

    void createMap(Thread thread, T firstValue) {
        thread.threadLocals = new ThreadLocalMap(this, firstValue);
    }

    private T setInitialValue(Thread thread) {
        T value = initialValue();
        ThreadLocalMap map = getMap(thread);
        if (map != null) {
            map.set(this, value);
        } else {
            createMap(thread, value);
        }
        return value;
    }

    static ThreadLocalMap createInheritedMap(ThreadLocalMap parentMap) {
        return parentMap == null ? null : new ThreadLocalMap(parentMap);
    }

    private static final class SuppliedThreadLocal<T> extends ThreadLocal<T> {
        private final Supplier<? extends T> supplier;

        SuppliedThreadLocal(Supplier<? extends T> supplier) {
            this.supplier = supplier;
        }

        @Override
        protected T initialValue() {
            return supplier.get();
        }
    }

    static class ThreadLocalMap {
        static class Entry extends WeakReference<ThreadLocal<?>> {
            Object value;

            Entry(ThreadLocal<?> key, Object value) {
                super(key);
                this.value = value;
            }
        }

        private static final int INITIAL_CAPACITY = 16;
        private Entry[] table;
        private int size;
        private int threshold;

        ThreadLocalMap(ThreadLocal<?> firstKey, Object firstValue) {
            table = new Entry[INITIAL_CAPACITY];
            int index = firstKey.threadLocalHashCode & (INITIAL_CAPACITY - 1);
            table[index] = new Entry(firstKey, firstValue);
            size = 1;
            threshold = (INITIAL_CAPACITY * 2) / 3;
        }

        private ThreadLocalMap(ThreadLocalMap parentMap) {
            Entry[] parentTable = parentMap.table;
            if (parentTable == null) return;
            table = new Entry[parentTable.length];
            for (Entry entry : parentTable) {
                if (entry == null) continue;
                ThreadLocal<Object> key =
                        (ThreadLocal<Object>) entry.get();
                if (key != null) {
                    Entry copy = new Entry(key, key.childValue(entry.value));
                    int index = key.threadLocalHashCode & (table.length - 1);
                    while (table[index] != null) {
                        index = nextIndex(index, table.length);
                    }
                    table[index] = copy;
                    size++;
                }
            }
            threshold = (table.length * 2) / 3;
        }

        Entry getEntry(ThreadLocal<?> key) {
            int index = key.threadLocalHashCode & (table.length - 1);
            Entry entry = table[index];
            if (entry != null && entry.get() == key) return entry;
            return getEntryAfterMiss(key, index);
        }

        private Entry getEntryAfterMiss(ThreadLocal<?> key, int index) {
            for (int checked = 0; checked < table.length; checked++) {
                Entry entry = table[index];
                if (entry == null) return null;
                ThreadLocal<?> candidate = entry.get();
                if (candidate == key) return entry;
                if (candidate == null) expungeStaleEntry(index);
                index = nextIndex(index, table.length);
            }
            return null;
        }

        void set(ThreadLocal<?> key, Object value) {
            int index = key.threadLocalHashCode & (table.length - 1);
            for (int checked = 0; checked < table.length; checked++) {
                Entry entry = table[index];
                if (entry == null) {
                    table[index] = new Entry(key, value);
                    if (++size >= threshold) rehash();
                    return;
                }
                ThreadLocal<?> candidate = entry.get();
                if (candidate == key) {
                    entry.value = value;
                    return;
                }
                if (candidate == null) {
                    expungeStaleEntry(index);
                }
                index = nextIndex(index, table.length);
            }
            rehash();
            set(key, value);
        }

        void remove(ThreadLocal<?> key) {
            int index = key.threadLocalHashCode & (table.length - 1);
            for (int checked = 0; checked < table.length; checked++) {
                Entry entry = table[index];
                if (entry == null) return;
                if (entry.get() == key) {
                    entry.clear();
                    entry.value = null;
                    expungeStaleEntry(index);
                    return;
                }
                index = nextIndex(index, table.length);
            }
        }

        private void expungeStaleEntry(int staleSlot) {
            table[staleSlot].value = null;
            table[staleSlot] = null;
            size--;
            int index = nextIndex(staleSlot, table.length);
            for (int checked = 0; checked < table.length; checked++) {
                Entry entry = table[index];
                if (entry == null) return;
                ThreadLocal<?> key = entry.get();
                if (key == null) {
                    entry.value = null;
                    table[index] = null;
                    size--;
                } else {
                    int target = key.threadLocalHashCode & (table.length - 1);
                    if (target != index) {
                        table[index] = null;
                        while (table[target] != null) {
                            target = nextIndex(target, table.length);
                        }
                        table[target] = entry;
                    }
                }
                index = nextIndex(index, table.length);
            }
        }

        private void rehash() {
            expungeAllStale();
            if (size >= threshold / 2) {
                resize(table.length * 2);
            }
        }

        private void expungeAllStale() {
            for (int i = 0; i < table.length; i++) {
                Entry entry = table[i];
                if (entry != null && entry.get() == null) {
                    expungeStaleEntry(i);
                    i--;
                }
            }
        }

        private void resize(int newCapacity) {
            Entry[] old = table;
            Entry[] next = new Entry[newCapacity];
            for (Entry entry : old) {
                if (entry == null) continue;
                ThreadLocal<?> key = entry.get();
                if (key == null) {
                    entry.value = null;
                    continue;
                }
                int index = key.threadLocalHashCode & (newCapacity - 1);
                while (next[index] != null) {
                    index = nextIndex(index, newCapacity);
                }
                next[index] = entry;
            }
            table = next;
            threshold = (newCapacity * 2) / 3;
        }

        private static int nextIndex(int index, int length) {
            return (index + 1 < length) ? index + 1 : 0;
        }
    }
}
