package android.app.servertransaction;

import android.content.Intent;
import android.content.pm.ActivityInfo;

/**
 * AOSP android.app.servertransaction.LaunchActivityItem：ClientTransaction 中
 * 描述一次 Activity 启动的项。字段名与 AOSP 保持一致（mIntent/mInfo/mState/
 * mReferrer），供 ActivityThread 等框架成分按 AOSP 语义反射读取。
 */
public final class LaunchActivityItem {
    private Intent mIntent;
    private String mReferrer;
    private ActivityInfo mInfo;
    private Object mState;

    public LaunchActivityItem() {
    }

    public Intent getIntent() {
        return mIntent;
    }

    public void setIntent(Intent intent) {
        mIntent = intent;
    }

    public String getReferrer() {
        return mReferrer;
    }

    public void setReferrer(String referrer) {
        mReferrer = referrer;
    }

    public ActivityInfo getInfo() {
        return mInfo;
    }

    public void setInfo(ActivityInfo info) {
        mInfo = info;
    }

    public Object getState() {
        return mState;
    }

    public void setState(Object state) {
        mState = state;
    }

    @Override
    public String toString() {
        return "LaunchActivityItem{intent=" + mIntent + ", info=" + mInfo + "}";
    }
}