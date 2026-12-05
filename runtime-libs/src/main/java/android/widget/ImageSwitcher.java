package android.widget;

import android.content.Context;
import android.graphics.drawable.Drawable;
import android.net.Uri;
import android.util.AttributeSet;

/** Two-child ImageView switcher. */
public class ImageSwitcher extends ViewSwitcher {
    public ImageSwitcher(Context context) {
        super(context);
    }

    public ImageSwitcher(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public void setImageResource(int resid) {
        ImageView current = (ImageView) getCurrentView();
        if (current != null) current.setImageResource(resid);
    }

    public void setImageURI(Uri uri) {
        ImageView current = (ImageView) getCurrentView();
        if (current != null) current.setImageURI(uri);
    }

    public void setImageDrawable(Drawable drawable) {
        ImageView current = (ImageView) getCurrentView();
        if (current != null) current.setImageDrawable(drawable);
    }
}
