package android.text.style;

import android.content.Context;
import android.content.Intent;
import android.net.Uri;
import android.os.Parcel;
import android.text.ParcelableSpan;
import android.view.View;

/**
 * AOSP android.text.style.URLSpan：URL 区间。
 *
 * <p>{@link #onClick(View)} 按 AOSP 用 ACTION_VIEW 打开；VM 侧无浏览器解析时
 * 由 ActivityNotFoundException/运行期异常兜底吞掉，不伪造跳转结果。
 */
public class URLSpan extends ClickableSpan implements ParcelableSpan {

    private final String mURL;

    public URLSpan(String url) {
        mURL = url;
    }

    public URLSpan(Parcel src) {
        mURL = src != null ? src.readString() : null;
    }

    public String getURL() {
        return mURL;
    }

    @Override
    public void onClick(View widget) {
        if (mURL == null || widget == null) return;
        try {
            Uri uri = Uri.parse(mURL);
            Context context = widget.getContext();
            if (context == null) return;
            Intent intent = new Intent(Intent.ACTION_VIEW, uri);
            // AOSP Browser.EXTRA_APPLICATION_ID（避免依赖 android.provider.Browser）。
            intent.putExtra("com.android.browser.application_id", context.getPackageName());
            context.startActivity(intent);
        } catch (Throwable ignored) {
            // 无可解析的浏览器 Activity：保持静默（与 AOSP ActivityNotFoundException 分支一致）。
        }
    }

    @Override
    public int getSpanTypeId() {
        return 21;
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        if (dest != null) dest.writeString(mURL);
    }
}
