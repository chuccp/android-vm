package android.widget;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

public final class RemoteViews$DrawInstructions {
    private static final long SUPPORTED_VERSION = 1L;
    private final List<byte[]> commands;

    RemoteViews$DrawInstructions(List<byte[]> commands) {
        ArrayList<byte[]> copy = new ArrayList<byte[]>();
        if (commands != null) {
            for (byte[] command : commands) {
                if (command != null) copy.add(command.clone());
            }
        }
        this.commands = Collections.unmodifiableList(copy);
    }

    public static long getSupportedVersion() { return SUPPORTED_VERSION; }
    List<byte[]> getCommands() { return commands; }

    public static final class Builder {
        private final List<byte[]> commands;
        public Builder(List<byte[]> commands) { this.commands = commands; }
        public RemoteViews$DrawInstructions build() {
            return new RemoteViews$DrawInstructions(commands);
        }
    }
}
