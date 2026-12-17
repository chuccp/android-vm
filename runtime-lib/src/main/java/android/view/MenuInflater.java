package android.view;

import android.content.Context;

/**
 * 菜单资源膨胀器（AOSP android.view.MenuInflater 公开面）。
 * AppCompat 的 SupportMenuInflater 继承本类并覆写 inflate(int, Menu)。
 */
public class MenuInflater {
    private final Context mContext;
    private boolean mForceShowIcon;

    public MenuInflater(Context context) {
        mContext = context;
    }

    public Context getContext() {
        return mContext;
    }

    public void inflate(int menuRes, Menu menu) {
    }

    public void setForceShowIcon(boolean forceShowIcon) {
        mForceShowIcon = forceShowIcon;
    }

    public boolean getForceShowIcon() {
        return mForceShowIcon;
    }
}