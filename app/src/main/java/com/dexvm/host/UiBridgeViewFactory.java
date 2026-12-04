package com.dexvm.host;

import static com.dexvm.host.UiBridgeProtocol.PROP_LAYOUT_KIND;

import android.content.Context;
import android.view.View;
import android.widget.AutoCompleteTextView;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.CheckedTextView;
import android.widget.CalendarView;
import android.widget.DatePicker;
import android.widget.EditText;
import android.widget.HorizontalScrollView;
import android.widget.ImageButton;
import android.widget.ImageView;
import android.widget.NumberPicker;
import android.widget.ProgressBar;
import android.widget.RadioButton;
import android.widget.RatingBar;
import android.widget.SearchView;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.Switch;
import android.widget.TextView;
import android.widget.TimePicker;
import android.widget.ToggleButton;
import android.widget.VideoView;
import android.webkit.WebView;

/** Creates host widgets from guest class names and layout metadata. */
final class UiBridgeViewFactory {
    interface LayoutProvider {
        View linear();

        View frame();

        View table();

        View tableRow();

        View relative();
    }

    static View create(Context context, UiBridgeModels.Node node, LayoutProvider layouts,
                       int toolbarElevation, int drawerElevation) {
        String cls = node.className != null ? node.className : "";
        if (cls.endsWith("EditText")) return new EditText(context);
        if (cls.endsWith("AutoCompleteTextView")) return new AutoCompleteTextView(context);
        if (cls.endsWith("CheckBox")) return new CheckBox(context);
        if (cls.endsWith("RadioGroup")) return new HostRadioGroup(context);
        if (cls.endsWith("RadioButton")) return new RadioButton(context);
        if (cls.endsWith("ToggleButton")) return new ToggleButton(context);
        if (cls.endsWith("SeekBar")) return new SeekBar(context);
        if (cls.endsWith("RatingBar")) return new RatingBar(context);
        if (cls.endsWith("CheckedTextView")) {
            return new CheckedTextView(context);
        }
        if (cls.endsWith("Toolbar")) {
            android.widget.Toolbar toolbar = new android.widget.Toolbar(context);
            toolbar.setTitleTextColor(0xFF0E3731);
            toolbar.setSubtitleTextColor(0xFF13866F);
            toolbar.setElevation(toolbarElevation);
            return toolbar;
        }
        if (cls.endsWith("DatePicker")) return new DatePicker(context);
        if (cls.endsWith("TimePicker")) return new TimePicker(context);
        if (cls.endsWith("FocusRingView")) return new HostFocusRingView(context);
        if (cls.endsWith("DotsView")) return new HostDotsView(context);
        if (cls.endsWith("MicDotView")) return new HostMicDotView(context);
        if (cls.endsWith("SearchView")) {
            SearchView search = new SearchView(context);
            search.setIconifiedByDefault(false);
            return search;
        }
        if (cls.endsWith("NumberPicker")) return new NumberPicker(context);
        if (cls.endsWith("CalendarView")) return new CalendarView(context);
        if (cls.endsWith("WebView")) return new WebView(context);
        if (cls.endsWith("ImageButton")) {
            ImageButton button = new ImageButton(context);
            button.setBackground(null);
            return button;
        }
        if (cls.endsWith("Button") || cls.contains("Button")) return new Button(context);
        if (cls.endsWith("TextSwitcher") || cls.endsWith("ViewSwitcher")
                || cls.endsWith("ViewAnimator")) {
            return new TextView(context);
        }
        if (cls.endsWith("Switch") || cls.endsWith("SwitchCompat")) return new Switch(context);
        if (cls.endsWith("TextView")) return new TextView(context);
        if (cls.contains("RoundedImageView")) return new HostRoundedImageView(context);
        if (cls.endsWith("ImageView") || cls.contains("DraweeView")) return new ImageView(context);
        if (cls.contains("ProgressBar")) {
            return new ProgressBar(context, null, android.R.attr.progressBarStyleHorizontal);
        }
        if (cls.endsWith("VideoView")) return new VideoView(context);
        if (cls.endsWith("HorizontalScrollView")) return new HorizontalScrollView(context);
        if (cls.endsWith("ListView")) return new HostListView(context);
        if (cls.endsWith("GridView")) return new HostGridView(context);
        if (cls.endsWith("Spinner")) return new HostSpinner(context);
        if (cls.endsWith("ScrollView")) {
            ScrollView scrollView = new ScrollView(context);
            scrollView.addOnLayoutChangeListener(new View.OnLayoutChangeListener() {
                private boolean corrected;

                @Override
                public void onLayoutChange(View view, int left, int top, int right, int bottom,
                                           int oldLeft, int oldTop, int oldRight, int oldBottom) {
                    if (corrected) return;
                    corrected = true;
                    scrollView.scrollTo(0, 0);
                }
            });
            return scrollView;
        }
        if (cls.endsWith("DrawerLayout")) {
            androidx.drawerlayout.widget.DrawerLayout drawer =
                    new androidx.drawerlayout.widget.DrawerLayout(context);
            drawer.setDrawerElevation(drawerElevation);
            return drawer;
        }
        if (cls.endsWith("RecyclerView")) return new HostRecyclerView(context);
        if (cls.endsWith("ViewPager2")) return new HostViewPager2(context);
        if (cls.endsWith("TableLayout")) return layouts.table();
        if (cls.endsWith("TableRow")) return layouts.tableRow();
        if (cls.endsWith("RelativeLayout")) return layouts.relative();
        if (isLinearContainer(node, cls)) return layouts.linear();
        return layouts.frame();
    }

    private static boolean isLinearContainer(UiBridgeModels.Node node, String cls) {
        UiBridgeModels.Prop layoutKind = node.prop(PROP_LAYOUT_KIND);
        if (layoutKind != null && layoutKind.asInt() != 0) {
            return layoutKind.asInt() == 1;
        }
        return cls.contains("LinearLayout");
    }

    private UiBridgeViewFactory() {
    }
}
