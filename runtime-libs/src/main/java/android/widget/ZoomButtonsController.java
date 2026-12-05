package android.widget;

import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;

/** Popup-hosted zoom controller backed by real ZoomControls buttons. */
public class ZoomButtonsController implements View.OnTouchListener {
    public interface OnZoomListener {
        void onVisibilityChanged(boolean visible);
        void onZoom(boolean zoomIn);
    }

    private final View mOwner;
    private final ZoomControls mControls;
    private final PopupWindow mPopup;
    private OnZoomListener mListener;
    private boolean mVisible;
    private boolean mAutoDismissed = true;

    public ZoomButtonsController(View ownerView) {
        mOwner = ownerView;
        mControls = new ZoomControls(ownerView.getContext());
        mPopup = new PopupWindow(mControls, ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT);
        mControls.setOnZoomInClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { dispatchZoom(true); }
        });
        mControls.setOnZoomOutClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { dispatchZoom(false); }
        });
    }

    public ViewGroup getContainer() { return mControls; }
    public View getZoomControls() { return mControls; }
    public void setOnZoomListener(OnZoomListener listener) { mListener = listener; }
    public void setZoomInEnabled(boolean enabled) { mControls.setIsZoomInEnabled(enabled); }
    public void setZoomOutEnabled(boolean enabled) { mControls.setIsZoomOutEnabled(enabled); }
    public void setZoomSpeed(long speed) { mControls.setZoomSpeed(speed); }
    public void setFocusable(boolean focusable) { mPopup.setFocusable(focusable); }
    public void setAutoDismissed(boolean autoDismiss) { mAutoDismissed = autoDismiss; }
    public boolean isAutoDismissed() { return mAutoDismissed; }
    public boolean isVisible() { return mVisible; }

    public void setVisible(boolean visible) {
        if (mVisible == visible) return;
        mVisible = visible;
        if (visible) mPopup.showAsDropDown(mOwner);
        else mPopup.dismiss();
        if (mListener != null) mListener.onVisibilityChanged(visible);
    }

    @Override public boolean onTouch(View v, MotionEvent event) {
        if (event.getActionMasked() == MotionEvent.ACTION_DOWN) setVisible(true);
        else if (mAutoDismissed && event.getActionMasked() == MotionEvent.ACTION_UP) {
            setVisible(false);
        }
        return false;
    }

    private void dispatchZoom(boolean in) {
        if (mListener != null) mListener.onZoom(in);
        if (mAutoDismissed) setVisible(false);
    }
}
