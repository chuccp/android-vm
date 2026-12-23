package com.nestvm.host.runtime;

/** Shared daemon-thread loop for blocking native host-bridge requests. */
public final class BridgePump {
    public interface Source {
        byte[] take() throws Throwable;
    }

    public interface Sink {
        void accept(byte[] request) throws Throwable;
    }

    public static Thread start(String name, Source source, Sink sink) {
        Thread thread = new Thread(() -> loop(source, sink), name);
        thread.setDaemon(true);
        thread.start();
        return thread;
    }

    private static void loop(Source source, Sink sink) {
        while (true) {
            byte[] request;
            try {
                request = source.take();
            } catch (Throwable ignored) {
                try {
                    Thread.sleep(500);
                } catch (InterruptedException interrupted) {
                    return;
                }
                continue;
            }
            if (request == null) continue;
            try {
                sink.accept(request);
            } catch (Throwable ignored) {
            }
        }
    }

    private BridgePump() {
    }
}
