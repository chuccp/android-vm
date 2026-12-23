package com.nestvm.host.catalog;

import android.graphics.drawable.Drawable;

import java.io.File;

public final class ApkEntry {
    public final File apk;
    public String label;
    public String packageName = "";
    public String versionName = "";
    public long versionCode;
    public String processName = "";
    public int uid;
    public Drawable icon;

    public ApkEntry(File apk) {
        this.apk = apk;
        this.label = apk.getName().replaceFirst("\\.apk$", "");
    }
}
