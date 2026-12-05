package android.widget;

import android.content.Context;
import android.content.Intent;
import android.view.ActionProvider;
import android.view.MenuItem;
import android.view.SubMenu;
import android.view.View;

/** ActionProvider that exposes an ordered ACTION_SEND chooser menu. */
public class ShareActionProvider extends ActionProvider {
    public static final String DEFAULT_SHARE_HISTORY_FILE_NAME = "share_history.xml";

    public interface OnShareTargetSelectedListener {
        boolean onShareTargetSelected(ShareActionProvider source, Intent intent);
    }

    private Intent mShareIntent;
    private final Context mContext;
    private String mShareHistoryFileName = DEFAULT_SHARE_HISTORY_FILE_NAME;
    private OnShareTargetSelectedListener mOnShareTargetSelectedListener;

    public ShareActionProvider(Context context) {
        super(context);
        mContext = context;
    }

    @Override public View onCreateActionView() {
        ImageButton button = new ImageButton(mContext);
        button.setContentDescription("Share");
        button.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { openChooser(); }
        });
        return button;
    }

    @Override public boolean hasSubMenu() { return mShareIntent != null; }

    @Override public void onPrepareSubMenu(SubMenu subMenu) {
        subMenu.clear();
        if (mShareIntent == null) return;
        Intent send = new Intent(mShareIntent);
        send.setAction(Intent.ACTION_SEND);
        subMenu.add(0, 1, 0, "Share").setIntent(send);
    }

    @Override public boolean onPerformDefaultAction() {
        openChooser();
        return mShareIntent != null;
    }

    private void openChooser() {
        if (mShareIntent == null || mContext == null) return;
        Intent chooser = Intent.createChooser(mShareIntent, null);
        if (!(mContext instanceof android.app.Activity)) {
            chooser.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        }
        mContext.startActivity(chooser);
    }

    public void setShareIntent(Intent shareIntent) {
        if (shareIntent != null && mOnShareTargetSelectedListener != null) {
            mOnShareTargetSelectedListener.onShareTargetSelected(this, shareIntent);
        }
        mShareIntent = shareIntent == null ? null : new Intent(shareIntent);
        refreshVisibility();
    }

    public void setShareHistoryFileName(String fileName) {
        mShareHistoryFileName = fileName == null ? DEFAULT_SHARE_HISTORY_FILE_NAME : fileName;
    }

    public void setOnShareTargetSelectedListener(OnShareTargetSelectedListener listener) {
        mOnShareTargetSelectedListener = listener;
    }
}
