package java.util.concurrent;

/** Executes submitted Guest tasks. */
public interface Executor {
    void execute(Runnable command);
}
