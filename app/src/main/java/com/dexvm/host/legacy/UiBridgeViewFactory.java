package com.dexvm.host.legacy;

import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_LAYOUT_KIND;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_IS_VIEW_GROUP;

import android.content.Context;
import android.view.View;
import android.widget.ActionMenuView;
import android.widget.AutoCompleteTextView;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.CheckedTextView;
import android.widget.CalendarView;
import android.widget.Chronometer;
import android.widget.DatePicker;
import android.widget.EditText;
import android.widget.GridLayout;
import android.widget.HorizontalScrollView;
import android.widget.ImageButton;
import android.widget.ImageView;
import android.widget.ImageSwitcher;
import android.widget.MultiAutoCompleteTextView;
import android.widget.NumberPicker;
import android.widget.ProgressBar;
import android.widget.RadioButton;
import android.widget.RatingBar;
import android.widget.SearchView;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.Switch;
import android.widget.Space;
import android.widget.TextView;
import android.widget.TextClock;
import android.widget.TextSwitcher;
import android.widget.TimePicker;
import android.widget.ToggleButton;
import android.widget.VideoView;
import android.widget.ViewFlipper;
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
        if (cls.endsWith("DigitalClock")) return new TextView(context);
        if (cls.endsWith("AnalogClock")) return new View(context);
        if (cls.endsWith("SurfaceView")) return new View(context);
        if (cls.endsWith("TextureView")) return new View(context);
        if (cls.endsWith("MultiAutoCompleteTextView")) {
            MultiAutoCompleteTextView multi = new MultiAutoCompleteTextView(context);
            multi.setTokenizer(new MultiAutoCompleteTextView.CommaTokenizer());
            return multi;
        }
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
            toolbar.setTitleTextColor(0xFF212121);
            toolbar.setSubtitleTextColor(0xFF666666);
            toolbar.setElevation(toolbarElevation);
            return toolbar;
        }
        if (cls.endsWith("ActionMenuView")) return new ActionMenuView(context);
        if (cls.endsWith("DatePicker")) return new DatePicker(context);
        if (cls.endsWith("TimePicker")) return new TimePicker(context);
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
        if (cls.endsWith("QuickContactBadge")) {
            ImageView badge = new ImageView(context);
            badge.setScaleType(ImageView.ScaleType.CENTER_CROP);
            return badge;
        }
        if (cls.endsWith("Button") || cls.contains("Button")) return new Button(context);
        if (cls.endsWith("TextSwitcher")) return new TextSwitcher(context);
        if (cls.endsWith("ImageSwitcher")) return new ImageSwitcher(context);
        if (cls.endsWith("StackView")) return new HostStackView(context);
        if (cls.endsWith("AdapterViewFlipper")) return new ViewFlipper(context);
        if (cls.endsWith("ViewFlipper")) return new ViewFlipper(context);
        if (cls.endsWith("ViewSwitcher") || cls.endsWith("ViewAnimator")) {
            return layouts.frame();
        }
        if (cls.endsWith("Switch") || cls.endsWith("SwitchCompat")) return new Switch(context);
        if (cls.endsWith("TextClock")) return new TextClock(context);
        if (cls.endsWith("Chronometer")) return new Chronometer(context);
        if (cls.endsWith("Space")) return new Space(context);
        if (cls.endsWith("TextView")) return new TextView(context);
        if (cls.endsWith("ImageView") || cls.contains("DraweeView")) return new ImageView(context);
        if (cls.contains("ProgressBar")) {
            return new ProgressBar(context, null, android.R.attr.progressBarStyleHorizontal);
        }
        if (cls.endsWith("VideoView")) return new VideoView(context);
        if (cls.endsWith("HorizontalScrollView")) return new HorizontalScrollView(context);
        if (cls.endsWith("Gallery")) return new HorizontalScrollView(context);
        if (cls.endsWith("ListView")) return new HostListView(context);
        if (cls.endsWith("GridView")) return new HostGridView(context);
        if (cls.endsWith("Spinner")) return new HostSpinner(context);
        if (cls.endsWith("ScrollView")) {
            // Initial focus can auto-scroll a newly attached ScrollView. The
            // materializer resets the completed initial tree once; a one-shot
            // layout listener here would also cancel later guest scrollTo() calls.
            return new ScrollView(context);
        }
        if (cls.endsWith("DrawerLayout")) {
            androidx.drawerlayout.widget.DrawerLayout drawer =
                    new androidx.drawerlayout.widget.DrawerLayout(context);
            drawer.setDrawerElevation(drawerElevation);
            return drawer;
        }
        if (cls.endsWith("RecyclerView")) return new HostRecyclerView(context);
        if (cls.endsWith("ViewPager2")) return new HostViewPager2(context);
        if (cls.endsWith("GridLayout")) return new HostGridLayout(context);
        if (cls.endsWith("TabHost") || cls.endsWith("MediaController")
                || cls.endsWith("SlidingDrawer")) {
            return layouts.frame();
        }
        if (cls.endsWith("TabWidget") || cls.endsWith("ZoomControls")
                || cls.endsWith("DialerFilter")) {
            return layouts.linear();
        }
        if (cls.endsWith("TwoLineListItem")) return layouts.relative();
        if (cls.endsWith("TableLayout")) return layouts.table();
        if (cls.endsWith("TableRow")) return layouts.tableRow();
        if (cls.endsWith("RelativeLayout")) return layouts.relative();
        if (isLinearContainer(node, cls)) return layouts.linear();
        UiBridgeModels.Prop viewGroup = node.prop(PROP_IS_VIEW_GROUP);
        if (viewGroup != null && viewGroup.asInt() == 0) return new View(context);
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
