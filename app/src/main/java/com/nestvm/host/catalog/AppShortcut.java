package com.nestvm.host.catalog;

/** One app-declared launcher shortcut shown in the desktop long-press menu. */
public final class AppShortcut {
    public final String id;
    public final String label;
    public final String action;
    public final String data;
    public final String targetPackage;
    public final String targetClass;

    public AppShortcut(String id, String label, String action, String data,
                       String targetPackage, String targetClass) {
        this.id = id == null ? "" : id;
        this.label = label == null ? "" : label;
        this.action = action == null ? "" : action;
        this.data = data == null ? "" : data;
        this.targetPackage = targetPackage == null ? "" : targetPackage;
        this.targetClass = targetClass == null ? "" : targetClass;
    }
}
