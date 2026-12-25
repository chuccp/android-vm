package com.android.org.conscrypt;

import javax.net.ssl.SSLSocket;

/**
 * Android conscrypt SSLSocket 投影基类。
 *
 * OkHttp 的 AndroidPlatform 通过这个类名判断当前环境是 Android，并反射调用
 * 下面四个方法配置 TLS（SNI / session ticket / ALPN）。真实实现由
 * {@code javax.net.ssl.BridgedSSLSocket} 继承并覆盖，字段与反射签名保持
 * Android 平台形态，让依赖 Android TLS 入口的库走 Android 分支。
 */
public abstract class OpenSSLSocketImpl extends SSLSocket {
    public void setUseSessionTickets(boolean useSessionTickets) {
    }

    public void setHostname(String hostname) {
    }

    public byte[] getAlpnSelectedProtocol() {
        return null;
    }

    public void setAlpnProtocols(byte[] alpnProtocols) {
    }
}
