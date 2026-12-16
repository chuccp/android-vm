package java8.util.concurrent;

import java.util.concurrent.CompletionException;
import java.util.concurrent.Executor;
import java.util.function.Supplier;

/**
 * Minimal Java 8 backport facade expected by libraries that reference
 * {@code java8.util.concurrent.CompletableFuture}. The implementation delegates
 * to the guest java.util.concurrent.CompletableFuture.
 */
public class CompletableFuture<T> extends java.util.concurrent.CompletableFuture<T> {
    public interface AsynchronousCompletionTask {
    }

    public CompletableFuture() {
        super();
    }

    public static <U> CompletableFuture<U> completedFuture(U value) {
        CompletableFuture<U> future = new CompletableFuture<U>();
        future.complete(value);
        return future;
    }

    public static <U> CompletableFuture<U> supplyAsync(Supplier<U> supplier) {
        CompletableFuture<U> future = new CompletableFuture<U>();
        java.util.concurrent.CompletableFuture.supplyAsync(supplier).whenComplete(
                (value, error) -> {
                    if (error != null) future.completeExceptionally(error);
                    else future.complete(value);
                });
        return future;
    }

    public static <U> CompletableFuture<U> supplyAsync(Supplier<U> supplier,
                                                       Executor executor) {
        CompletableFuture<U> future = new CompletableFuture<U>();
        java.util.concurrent.CompletableFuture.supplyAsync(supplier, executor).whenComplete(
                (value, error) -> {
                    if (error != null) future.completeExceptionally(error);
                    else future.complete(value);
                });
        return future;
    }

    public static CompletableFuture<Void> runAsync(Runnable runnable) {
        CompletableFuture<Void> future = new CompletableFuture<Void>();
        java.util.concurrent.CompletableFuture.runAsync(runnable).whenComplete(
                (value, error) -> {
                    if (error != null) future.completeExceptionally(error);
                    else future.complete(null);
                });
        return future;
    }

    public static CompletableFuture<Void> runAsync(Runnable runnable, Executor executor) {
        CompletableFuture<Void> future = new CompletableFuture<Void>();
        java.util.concurrent.CompletableFuture.runAsync(runnable, executor).whenComplete(
                (value, error) -> {
                    if (error != null) future.completeExceptionally(error);
                    else future.complete(null);
                });
        return future;
    }
}