package com.android.org.conscrypt;

import javax.net.ssl.X509TrustManager;

/**
 * Android conscrypt SSLParameters 投影。
 *
 * OkHttp AndroidPlatform 从 SSLSocket/SSLSocketFactory 的 {@code sslParameters}
 * 字段读取 {@code x509TrustManager}。宿主 TLS 栈已完成真实证书校验，这里
 * 暴露桥接信任管理器（acceptedIssuers 投影宿主系统根证书）即可。
 */
public final class SSLParametersImpl {
    public final X509TrustManager x509TrustManager;

    public SSLParametersImpl(X509TrustManager x509TrustManager) {
        this.x509TrustManager = x509TrustManager;
    }
}
