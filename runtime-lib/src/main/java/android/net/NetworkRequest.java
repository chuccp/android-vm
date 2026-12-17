package android.net;

/** Minimal NetworkRequest / Builder surface used by connectivity callbacks. */
public class NetworkRequest {
    public static class Builder {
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

        public Builder setNetworkSpecifier(String networkSpecifier) {
            return this;
        }

        public Builder setNetworkSpecifier(Object networkSpecifier) {
            return this;
        }

        public NetworkRequest build() {
            return new NetworkRequest();
        }
    }
}
