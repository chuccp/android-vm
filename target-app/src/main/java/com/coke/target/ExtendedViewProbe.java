package com.coke.target;

import android.content.Context;
import android.database.MatrixCursor;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Rect;
import android.graphics.SurfaceTexture;
import android.graphics.drawable.ColorDrawable;
import android.os.SystemClock;
import android.util.Log;
import android.view.Choreographer;
import android.view.GestureDetector;
import android.view.InputDevice;
import android.view.KeyCharacterMap;
import android.view.KeyEvent;
import android.view.LayoutInflater;
import android.view.MotionEvent;
import android.view.ScaleGestureDetector;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.TextureView;
import android.view.TouchDelegate;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewOverlay;
import android.widget.AbsSeekBar;
import android.widget.ActionMenuView;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.CursorAdapter;
import android.widget.DialerFilter;
import android.widget.Gallery;
import android.widget.ListPopupWindow;
import android.widget.MediaController;
import android.widget.QuickContactBadge;
import android.widget.RemoteViews;
import android.widget.SimpleAdapter;
import android.widget.SlidingDrawer;
import android.widget.TabHost;
import android.widget.TextView;
import android.widget.ZoomControls;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/** Runtime probe for extended platform View and adapter semantics. */
final class ExtendedViewProbe {
    private static final String TAG = "NestVmViewSemantics";

    private ExtendedViewProbe() { }

    static void run(Context context) {
        ArrayList<String> passed = new ArrayList<>();
        Log.i(TAG, "Extended view semantics START");
        try {
            probeGesture(context);
            mark(passed, "gesture");

            probeScale(context);
            mark(passed, "scale");

            probeTouchDelegate(context);
            mark(passed, "touch-delegate");

            probeOverlay(context);
            mark(passed, "overlay");

            probeSurface(context);
            mark(passed, "surface");

            probeTexture(context);
            mark(passed, "texture");

            probeViewStub(context);
            mark(passed, "view-stub");

            probeRemoteViews(context);
            mark(passed, "remote-views");

            probeTabs(context);
            mark(passed, "tabs");

            probeGallery(context);
            mark(passed, "gallery");

            probeMediaController(context);
            mark(passed, "media-controller");

            probeSlidingDrawer(context);
            mark(passed, "sliding-drawer");

            probeAdapters(context);
            mark(passed, "adapters");

            probePlatformTypes(context);
            mark(passed, "platform-types");

            probeExpandableSemantics(context);
            mark(passed, "expandable-list");

            ActionMenuView actionMenuView = new ActionMenuView(context);
            DialerFilter dialerFilter = new DialerFilter(context);
            dialerFilter.append("123");
            QuickContactBadge badge = new QuickContactBadge(context);
            badge.assignContactFromEmail("test@example.com", false);
            ZoomControls zoomControls = new ZoomControls(context);
            zoomControls.show();
            AbsSeekBar seek = new AbsSeekBar(context) { };
            seek.setMax(10);
            seek.setProgress(4);
            if (seek.getProgress() != 4) throw new AssertionError("AbsSeekBar");
            mark(passed, "widgets:" + actionMenuView.getClass().getSimpleName());

            Choreographer.getInstance().postFrameCallback(new Choreographer.FrameCallback() {
                @Override public void doFrame(long frameTimeNanos) {
                    Log.i(TAG, "Choreographer frame " + frameTimeNanos);
                }
            });
            mark(passed, "choreographer");

            Log.i(TAG, "Extended view semantics PASS " + passed);
        } catch (Throwable error) {
            Log.e(TAG, "Extended view semantics FAIL after " + passed, error);
        }
    }

    private static void mark(ArrayList<String> passed, String stage) {
        passed.add(stage);
        Log.i(TAG, "Extended view semantics stage " + stage);
    }

    private static void probeGesture(Context context) {
        final boolean[] tapped = new boolean[1];
        GestureDetector detector = new GestureDetector(context,
                new GestureDetector.SimpleOnGestureListener() {
                    @Override public boolean onDown(MotionEvent e) { return true; }
                    @Override public boolean onSingleTapUp(MotionEvent e) {
                        tapped[0] = true;
                        return true;
                    }
                });
        long now = SystemClock.uptimeMillis();
        MotionEvent down = MotionEvent.obtain(now, now, MotionEvent.ACTION_DOWN, 10f, 10f,
                1f, 1f, 0, 1f, 1f, -1, 0);
        MotionEvent up = MotionEvent.obtain(now, now + 20, MotionEvent.ACTION_UP, 10f, 10f,
                1f, 1f, 0, 1f, 1f, -1, 0);
        detector.onTouchEvent(down);
        detector.onTouchEvent(up);
        if (!tapped[0]) throw new AssertionError("GestureDetector tap");
    }

    private static void probeScale(Context context) {
        ScaleGestureDetector detector = new ScaleGestureDetector(context,
                new ScaleGestureDetector.SimpleOnScaleGestureListener());
        if (detector.isInProgress()) throw new AssertionError("ScaleGestureDetector");
    }

    private static void probeTouchDelegate(Context context) {
        final boolean[] touched = new boolean[1];
        TextView delegate = new TextView(context);
        delegate.setOnTouchListener((view, event) -> {
            touched[0] = true;
            return true;
        });
        TouchDelegate touchDelegate = new TouchDelegate(new Rect(0, 0, 40, 40), delegate);
        long now = SystemClock.uptimeMillis();
        MotionEvent down = MotionEvent.obtain(now, now, MotionEvent.ACTION_DOWN, 10f, 10f,
                1f, 1f, 0, 1f, 1f, -1, 0);
        if (!touchDelegate.onTouchEvent(down) || !touched[0]) {
            throw new AssertionError("TouchDelegate dispatch");
        }
    }

    private static void probeOverlay(Context context) {
        View view = new View(context);
        ViewOverlay overlay = view.getOverlay();
        overlay.add(new ColorDrawable(0x40FF0000));
        overlay.clear();
    }

    private static void probeSurface(Context context) {
        SurfaceView surfaceView = new SurfaceView(context);
        SurfaceHolder holder = surfaceView.getHolder();
        final int[] created = new int[1];
        holder.addCallback(new SurfaceHolder.Callback() {
            @Override public void surfaceCreated(SurfaceHolder h) { created[0]++; }
            @Override public void surfaceChanged(SurfaceHolder h, int format, int width, int height) { }
            @Override public void surfaceDestroyed(SurfaceHolder h) { }
        });
        holder.setFixedSize(32, 32);
        Canvas canvas = holder.lockCanvas();
        if (canvas == null) throw new AssertionError("Surface canvas");
        canvas.drawRGB(10, 20, 30);
        holder.unlockCanvasAndPost(canvas);
        if (!holder.getSurface().isValid()) throw new AssertionError("Surface valid");
    }

    private static void probeTexture(Context context) {
        TextureView texture = new TextureView(context);
        SurfaceTexture textureSurface = texture.getSurfaceTexture();
        if (textureSurface == null || !texture.isAvailable()) {
            throw new AssertionError("TextureView availability");
        }
        Surface surface = new Surface(textureSurface);
        Canvas canvas = surface.lockCanvas(null);
        if (canvas == null) throw new AssertionError("Texture surface canvas");
        surface.unlockCanvasAndPost(canvas);
        if (texture.getBitmap() == null) throw new AssertionError("Texture bitmap");
    }

    private static void probeViewStub(Context context) {
        View root = LayoutInflater.from(context).inflate(
                R.layout.extended_stub_host, null, false);
        View stub = root.findViewById(R.id.extended_view_stub);
        Log.i(TAG, "ViewStub host inflated, stub=" + stub);
        stub.setVisibility(View.VISIBLE);
        Log.i(TAG, "ViewStub visibility applied");
        View content = root.findViewById(R.id.extended_stub_text);
        Log.i(TAG, "ViewStub content lookup=" + content);
        if (content == null) {
            throw new AssertionError("ViewStub inflate");
        }
    }

    private static void probeRemoteViews(Context context) {
        RemoteViews remoteViews = new RemoteViews(context.getPackageName(),
                R.layout.extended_remote_views);
        remoteViews.setTextViewText(R.id.extended_remote_text, "RemoteViews applied");
        View applied = remoteViews.apply(context, new android.widget.FrameLayout(context));
        TextView text = applied.findViewById(R.id.extended_remote_text);
        if (text == null || !"RemoteViews applied".contentEquals(text.getText())) {
            throw new AssertionError("RemoteViews apply");
        }
    }

    private static void probeTabs(Context context) {
        TabHost host = new TabHost(context);
        final TextView[] first = new TextView[1];
        final TextView[] second = new TextView[1];
        host.addTab(host.newTabSpec("one").setIndicator("One")
                .setContent(tag -> first[0] = makeTabText(context, "Tab one")));
        host.addTab(host.newTabSpec("two").setIndicator("Two")
                .setContent(tag -> second[0] = makeTabText(context, "Tab two")));
        host.setCurrentTab(1);
        if (host.getCurrentTab() != 1 || host.getCurrentView() != second[0]
                || host.getTabWidget().getTabCount() != 2) {
            throw new AssertionError("TabHost");
        }
    }

    private static void probeGallery(Context context) {
        Gallery gallery = new Gallery(context);
        gallery.setAdapter(new ArrayAdapter<String>(context,
                android.R.layout.simple_list_item_1,
                new String[] {"G0", "G1", "G2"}));
        gallery.setSelection(2);
        if (gallery.getSelectedItemPosition() != 2) throw new AssertionError("Gallery");
    }

    private static void probeMediaController(Context context) {
        MediaController controller = new MediaController(context);
        controller.setMediaPlayer(new MediaController.MediaPlayerControl() {
            @Override public void start() { }
            @Override public void pause() { }
            @Override public int getDuration() { return 1000; }
            @Override public int getCurrentPosition() { return 500; }
            @Override public void seekTo(int pos) { }
            @Override public boolean isPlaying() { return false; }
            @Override public int getBufferPercentage() { return 100; }
            @Override public boolean canPause() { return true; }
            @Override public boolean canSeekBackward() { return true; }
            @Override public boolean canSeekForward() { return true; }
            @Override public int getAudioSessionId() { return 0; }
        });
        controller.show();
        if (!controller.isShowing()) throw new AssertionError("MediaController");
        controller.hide();
    }

    private static void probeSlidingDrawer(Context context) {
        View drawerView = LayoutInflater.from(context).inflate(
                R.layout.extended_sliding_drawer, null, false);
        SlidingDrawer drawer = (SlidingDrawer) drawerView.findViewById(
                R.id.extended_sliding_drawer);
        drawer.measure(View.MeasureSpec.makeMeasureSpec(400, View.MeasureSpec.EXACTLY),
                View.MeasureSpec.makeMeasureSpec(220, View.MeasureSpec.EXACTLY));
        drawer.layout(0, 0, 400, 220);
        drawer.open();
        drawer.measure(View.MeasureSpec.makeMeasureSpec(400, View.MeasureSpec.EXACTLY),
                View.MeasureSpec.makeMeasureSpec(220, View.MeasureSpec.EXACTLY));
        drawer.layout(0, 0, 400, 220);
        if (!drawer.isOpened()) throw new AssertionError("SlidingDrawer");
    }

    private static void probeAdapters(Context context) {
        MatrixCursor cursor = new MatrixCursor(new String[] {"_id", "name"});
        cursor.addRow(new Object[] {1, "alpha"});
        cursor.addRow(new Object[] {2, "beta"});
        CursorAdapter cursorAdapter = new CursorAdapter(context, cursor) {
            @Override public View newView(Context c, android.database.Cursor cur, ViewGroup parent) {
                return new TextView(c);
            }
            @Override public void bindView(View view, Context c, android.database.Cursor cur) {
                ((TextView) view).setText(cur.getString(cur.getColumnIndexOrThrow("name")));
            }
        };
        if (cursorAdapter.getCount() != 2) throw new AssertionError("CursorAdapter");

        ArrayList<Map<String, ?>> rows = new ArrayList<>();
        HashMap<String, Object> row = new HashMap<>();
        row.put("name", "simple");
        rows.add(row);
        SimpleAdapter simpleAdapter = new SimpleAdapter(context, rows,
                android.R.layout.simple_list_item_1,
                new String[] {"name"}, new int[] {android.R.id.text1});
        if (simpleAdapter.getCount() != 1) throw new AssertionError("SimpleAdapter");

        ArrayAdapter<String> base = new ArrayAdapter<>(context,
                android.R.layout.simple_list_item_1, new String[] {"row"});

        ListPopupWindow popup = new ListPopupWindow(context);
        popup.setAdapter(base);
        if (popup.getListView().getCount() != 1) throw new AssertionError("ListPopupWindow");
    }

    private static void probePlatformTypes(Context context) {
        android.content.ClipData clip = android.content.ClipData.newPlainText("probe", "payload");
        android.view.ContentInfo contentInfo = new android.view.ContentInfo.Builder(
                clip, android.view.ContentInfo.SOURCE_APP).build();
        if (contentInfo.getClip() != clip || contentInfo.getSource()
                != android.view.ContentInfo.SOURCE_APP) {
            throw new AssertionError("ContentInfo");
        }

        android.graphics.Path cutoutPath = new android.graphics.Path();
        cutoutPath.addRect(10f, 10f, 20f, 20f, android.graphics.Path.Direction.CW);
        android.view.DisplayCutout cutout = new android.view.DisplayCutout.Builder()
                .setSafeInsets(android.graphics.Insets.of(1, 2, 3, 4))
                .setCutoutPath(cutoutPath).build();
        if (cutout.getSafeInsetTop() != 2 || cutout.getCutoutPath() == null) {
            throw new AssertionError("DisplayCutout.Builder");
        }

        android.view.KeyCharacterMap map =
                android.view.KeyCharacterMap.load(
                        android.view.KeyCharacterMap.BUILT_IN_KEYBOARD);
        if (map.get(android.view.KeyEvent.KEYCODE_A,
                android.view.KeyEvent.META_SHIFT_ON) != 'A'
                || android.view.InputDevice.getDeviceIds().length == 0) {
            throw new AssertionError("Input device mapping");
        }

        android.widget.RelativeLayout.LayoutParams rules =
                new android.widget.RelativeLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT,
                        ViewGroup.LayoutParams.WRAP_CONTENT);
        rules.addRule(android.widget.RelativeLayout.ALIGN_PARENT_RIGHT);
        if (rules.getRule(android.widget.RelativeLayout.ALIGN_PARENT_RIGHT) == 0) {
            throw new AssertionError("RelativeLayout.LayoutParams");
        }

        android.view.SurfaceControl control = new android.view.SurfaceControl.Builder()
                .setName("probe-control").setBufferSize(64, 48).build();
        new android.view.SurfaceControl.Transaction()
                .setPosition(control, 12f, 18f)
                .setAlpha(control, 0.5f)
                .setVisibility(control, true)
                .apply();
        if (!control.isValid()) {
            throw new AssertionError("SurfaceControl.Transaction");
        }

        android.view.SurfaceControlViewHost host =
                new android.view.SurfaceControlViewHost(context,
                        ((android.view.WindowManager) context.getSystemService(
                                Context.WINDOW_SERVICE)).getDefaultDisplay(),
                        (android.os.IBinder) null);
        TextView hosted = new TextView(context);
        hosted.setText("hosted");
        host.setView(hosted, 120, 48);
        if (host.getView() != hosted || host.getSurfacePackage() == null) {
            throw new AssertionError("SurfaceControlViewHost");
        }
        host.release();

        SurfaceView pixelSource = new SurfaceView(context);
        SurfaceHolder holder = pixelSource.getHolder();
        holder.setFixedSize(16, 16);
        Canvas sourceCanvas = holder.lockCanvas();
        sourceCanvas.drawRGB(20, 30, 40);
        holder.unlockCanvasAndPost(sourceCanvas);
        try {
            Class.forName("android.view.PixelCopy");
        } catch (ClassNotFoundException error) {
            throw new AssertionError("PixelCopy", error);
        }

        android.view.WindowManager windowManager =
                (android.view.WindowManager) context.getSystemService(
                        Context.WINDOW_SERVICE);
        try {
            Object metrics = windowManager.getClass()
                    .getMethod("getCurrentWindowMetrics").invoke(windowManager);
            if (metrics == null) throw new AssertionError("WindowMetrics");
            Object structure = Class.forName("android.view.ViewStructure")
                    .getConstructor().newInstance();
            java.lang.reflect.Method setText = structure.getClass()
                    .getMethod("setText", CharSequence.class);
            java.lang.reflect.Method getText = structure.getClass()
                    .getMethod("getText");
            setText.invoke(structure, "structure");
            if (!"structure".contentEquals((CharSequence) getText.invoke(structure))) {
                throw new AssertionError("ViewStructure");
            }
        } catch (ReflectiveOperationException error) {
            throw new AssertionError("hidden platform structure APIs", error);
        }

        RemoteViews item = new RemoteViews(context.getPackageName(),
                R.layout.extended_remote_views);
        RemoteViews.RemoteCollectionItems collection =
                new RemoteViews.RemoteCollectionItems.Builder()
                        .addItem(7L, item).setHasStableIds(true).build();
        if (collection.getItemCount() != 1 || collection.getItemId(0) != 7L) {
            throw new AssertionError("RemoteCollectionItems");
        }

        android.widget.NumberPicker picker = new android.widget.NumberPicker(context);
        picker.setMinValue(1);
        picker.setMaxValue(3);
        picker.setFormatter(value -> "v" + value);
        final int[] changed = new int[] {-1};
        picker.setOnValueChangedListener((view, oldValue, newValue) ->
                changed[0] = newValue);
        picker.setValue(2);
        if (changed[0] != 2 || picker.getValue() != 2) {
            throw new AssertionError("NumberPicker callbacks");
        }

        android.widget.SearchView search = new android.widget.SearchView(context);
        final String[] submitted = new String[1];
        search.setOnQueryTextListener(new android.widget.SearchView.OnQueryTextListener() {
            @Override public boolean onQueryTextSubmit(String query) {
                submitted[0] = query;
                return true;
            }
            @Override public boolean onQueryTextChange(String newText) { return true; }
        });
        search.setQuery("query", true);
        if (!"query".equals(submitted[0])) throw new AssertionError("SearchView");
    }

    private static void probeExpandableSemantics(Context context) {
        android.widget.ExpandableListView list =
                new android.widget.ExpandableListView(context);
        list.setAdapter(new android.widget.BaseExpandableListAdapter() {
            @Override public int getGroupCount() { return 2; }
            @Override public int getChildrenCount(int groupPosition) { return 2; }
            @Override public Object getGroup(int groupPosition) { return "Group"; }
            @Override public Object getChild(int groupPosition, int childPosition) {
                return "Child";
            }
            @Override public long getGroupId(int groupPosition) { return groupPosition; }
            @Override public long getChildId(int groupPosition, int childPosition) {
                return groupPosition * 10L + childPosition;
            }
            @Override public boolean hasStableIds() { return true; }
            @Override public View getGroupView(int groupPosition, boolean expanded,
                    View convertView, ViewGroup parent) {
                TextView row = new TextView(context);
                row.setText("Group " + (groupPosition + 1));
                return row;
            }
            @Override public View getChildView(int groupPosition, int childPosition,
                    boolean lastChild, View convertView, ViewGroup parent) {
                TextView row = new TextView(context);
                row.setText("Child " + (groupPosition + 1) + "."
                        + (childPosition + 1));
                return row;
            }
            @Override public boolean isChildSelectable(int groupPosition,
                                                       int childPosition) {
                return true;
            }
        });
        if (!list.expandGroup(0) || !list.expandGroup(1)) {
            throw new AssertionError("ExpandableListView expand");
        }
        long childPosition = android.widget.ExpandableListView.getPackedPositionForChild(0, 0);
        if (!list.isGroupExpanded(0) || list.getFlatListPosition(childPosition) < 0) {
            throw new AssertionError("ExpandableListView expanded rows");
        }
        if (!list.collapseGroup(0) || list.isGroupExpanded(0)
                || list.getFlatListPosition(childPosition) >= 0) {
            throw new AssertionError("ExpandableListView collapse");
        }
        if (!list.isGroupExpanded(1) || !list.expandGroup(0)) {
            throw new AssertionError("ExpandableListView stale collapse");
        }
        Log.i(TAG, "Expandable collapse semantics PASS");
    }

    private static TextView makeTabText(Context context, String text) {
        TextView view = new TextView(context);
        view.setText(text);
        return view;
    }
}
