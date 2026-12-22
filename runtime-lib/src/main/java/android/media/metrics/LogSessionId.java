package android.media.metrics;

/** AOSP API 31+ 最小面：媒体指标会话标识（ExoPlayer PlayerId 初始化依赖）。 */
public final class LogSessionId {
    public static final LogSessionId LOG_SESSION_ID_NONE = new LogSessionId("");
    private final String sessionId;

    private LogSessionId(String sessionId) {
        this.sessionId = sessionId;
    }

    public String getStringId() {
        return sessionId;
    }

    @Override public boolean equals(Object o) {
        if (this == o) return true;
        if (!(o instanceof LogSessionId)) return false;
        return sessionId.equals(((LogSessionId) o).sessionId);
    }

    @Override public int hashCode() {
        return sessionId.hashCode();
    }

    @Override public String toString() {
        return "LogSessionId{id=" + sessionId + "}";
    }
}
