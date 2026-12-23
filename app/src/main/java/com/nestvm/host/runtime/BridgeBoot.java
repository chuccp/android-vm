package com.nestvm.host.runtime;

import android.content.Context;

import com.nestvm.host.catalog.AssetInstaller;

/**
 * Installs the Guest framework base APK used before target-app reflection.
 */
public final class BridgeBoot {
    private BridgeBoot() {
    }

    public static String resolve(Context context) throws Exception {
        return AssetInstaller.install(context, "android-base.apk");
    }
}
