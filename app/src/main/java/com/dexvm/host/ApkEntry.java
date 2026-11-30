package com.dexvm.host;

import android.graphics.drawable.Drawable;

import java.io.File;

final class ApkEntry {
    final File apk;
    String label;
    Drawable icon;

    ApkEntry(File apk) {
        this.apk = apk;
        this.label = apk.getName().replaceFirst("\\.apk$", "");
    }
}
