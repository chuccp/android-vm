package android.net;

/**
 * Guest 侧 android.net.LocalSocket（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class LocalSocket implements java.io.Closeable {

    public static final int SOCKET_DGRAM = 1;
    public static final int SOCKET_SEQPACKET = 3;
    public static final int SOCKET_STREAM = 2;

    public LocalSocket() {
    }

    public LocalSocket(int a0) {
    }

    public java.lang.String toString() {
        return null;
    }

    public void connect(android.net.LocalSocketAddress a0) {
    }

    public void bind(android.net.LocalSocketAddress a0) {
    }

    public android.net.LocalSocketAddress getLocalSocketAddress() {
        return null;
    }

    public java.io.InputStream getInputStream() {
        return null;
    }

    public java.io.OutputStream getOutputStream() {
        return null;
    }

    public void close() {
    }

    public void shutdownInput() {
    }

    public void shutdownOutput() {
    }

    public void setReceiveBufferSize(int a0) {
    }

    public int getReceiveBufferSize() {
        return 0;
    }

    public void setSoTimeout(int a0) {
    }

    public int getSoTimeout() {
        return 0;
    }

    public void setSendBufferSize(int a0) {
    }

    public int getSendBufferSize() {
        return 0;
    }

    public android.net.LocalSocketAddress getRemoteSocketAddress() {
        return null;
    }

    public boolean isConnected() {
        return false;
    }

    public boolean isClosed() {
        return false;
    }

    public boolean isBound() {
        return false;
    }

    public boolean isOutputShutdown() {
        return false;
    }

    public boolean isInputShutdown() {
        return false;
    }

    public void connect(android.net.LocalSocketAddress a0, int a1) {
    }

    public void setFileDescriptorsForSend(java.io.FileDescriptor[] a0) {
    }

    public java.io.FileDescriptor[] getAncillaryFileDescriptors() {
        return null;
    }

    public android.net.Credentials getPeerCredentials() {
        return null;
    }

    public java.io.FileDescriptor getFileDescriptor() {
        return null;
    }
}
