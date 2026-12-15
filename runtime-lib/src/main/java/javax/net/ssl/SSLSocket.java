package javax.net.ssl;

import java.net.Socket;

public class SSLSocket extends Socket {
    private String[] enabledProtocols = new String[0];
    private String[] supportedProtocols = new String[0];

    public SSLSocket() {
    }

    public String[] getSupportedProtocols() {
        return supportedProtocols;
    }

    public String[] getEnabledProtocols() {
        return enabledProtocols;
    }

    public void setEnabledProtocols(String[] protocols) {
        enabledProtocols = protocols == null ? new String[0] : protocols;
    }
}
