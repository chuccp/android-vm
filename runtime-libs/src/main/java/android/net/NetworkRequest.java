package android.net;

/** Immutable value passed to ConnectivityManager network APIs. */
public class NetworkRequest {
    public NetworkRequest() {
    }

    public static final class Builder {
        public Builder() {
        }

        public Builder addCapability(int capability) {
            return this;
        }

        public Builder removeCapability(int capability) {
            return this;
        }

        public Builder addTransportType(int transportType) {
            return this;
        }

        public Builder removeTransportType(int transportType) {
            return this;
        }

        public NetworkRequest build() {
            return new NetworkRequest();
        }
    }
}
