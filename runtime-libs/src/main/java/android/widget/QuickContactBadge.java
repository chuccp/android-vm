package android.widget;

import android.content.Context;
import android.content.Intent;
import android.graphics.Canvas;
import android.graphics.drawable.Drawable;
import android.net.Uri;
import android.os.Bundle;
import android.util.AttributeSet;
import android.view.View;

/** Contact image that opens a contact on click. */
public class QuickContactBadge extends ImageView implements View.OnClickListener {
    protected String[] mExcludeMimes;
    private Uri mContactUri;
    private Drawable mOverlay;
    private String mPrioritizedMimeType;
    private int mMode;

    public QuickContactBadge(Context context) { this(context, null); }
    public QuickContactBadge(Context context, AttributeSet attrs) { this(context, attrs, 0); }
    public QuickContactBadge(Context context, AttributeSet attrs, int defStyleAttr) {
        this(context, attrs, defStyleAttr, 0);
    }
    public QuickContactBadge(Context context, AttributeSet attrs, int defStyleAttr,
                             int defStyleRes) {
        super(context, attrs, defStyleAttr);
        setOnClickListener(this);
    }

    public void assignContactFromEmail(String emailAddress, boolean lazyLookup) {
        assignContactFromEmail(emailAddress, lazyLookup, null);
    }
    public void assignContactFromEmail(String emailAddress, boolean lazyLookup,
                                       Bundle extras) {
        mContactUri = emailAddress == null ? null
                : Uri.parse("mailto:" + Uri.encode(emailAddress));
    }
    public void assignContactFromPhone(String phoneNumber, boolean lazyLookup) {
        assignContactFromPhone(phoneNumber, lazyLookup, null);
    }
    public void assignContactFromPhone(String phoneNumber, boolean lazyLookup,
                                       Bundle extras) {
        mContactUri = phoneNumber == null ? null : Uri.parse("tel:" + Uri.encode(phoneNumber));
    }
    public void assignContactUri(Uri contactUri) { mContactUri = contactUri; }
    public void setExcludeMimes(String[] excludeMimes) { mExcludeMimes = excludeMimes; }
    public void setPrioritizedMimeType(String value) { mPrioritizedMimeType = value; }
    public void setMode(int mode) { mMode = mode; }
    public void setOverlay(Drawable overlay) { mOverlay = overlay; invalidate(); }
    public void setImageToDefault() { setImageDrawable(null); }

    @Override public void onClick(View v) {
        if (mContactUri == null) return;
        Intent intent = new Intent(Intent.ACTION_VIEW, mContactUri);
        if (mMode == 1) intent = new Intent(Intent.ACTION_DIAL, mContactUri);
        intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        getContext().startActivity(intent);
    }

    @Override protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        if (mOverlay != null) {
            mOverlay.setBounds(0, 0, getWidth(), getHeight());
            mOverlay.draw(canvas);
        }
    }

    public void drawableHotspotChanged(float x, float y) { }
    protected void drawableStateChanged() { }
    @Override public CharSequence getAccessibilityClassName() { return QuickContactBadge.class.getName(); }
}
