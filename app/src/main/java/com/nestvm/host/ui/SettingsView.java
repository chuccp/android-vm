package com.nestvm.host.ui;

import android.Manifest;
import android.app.Activity;
import android.content.res.ColorStateList;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.text.InputType;
import android.text.TextUtils;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.Switch;
import android.widget.TextView;
import android.widget.Toast;

import com.nestvm.host.catalog.ApkEntry;
import com.nestvm.host.runtime.LocationInfoSnapshot;
import com.nestvm.host.runtime.NetworkInfoSnapshot;
import com.nestvm.host.settings.VmSettings;

import java.io.File;
import java.text.ParseException;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.List;
import java.util.Locale;

/** 桌面“设置”页：主页仅放入口，语言设置 / 应用列表 / 应用详情逐级进入（Android 原生设置风格）。 */
final class SettingsView {
    interface Listener {
        void onLocaleChanged();

        void onNetworkSettingsChanged();

        void onLocationSettingsChanged();

        void onDebugModeChanged(boolean enabled);

        void onClosed();
    }

    private static final int PAGE_MAIN = 0;
    private static final int PAGE_LANGUAGE = 1;
    private static final int PAGE_APPS = 2;
    private static final int PAGE_DETAIL = 3;
    private static final int PAGE_NETWORK = 4;
    private static final int PAGE_LOCATION = 5;
    private static final int PAGE_SYSTEM = 6;
    static final int REQUEST_LOCATION_PERMISSION = 4101;

    final FrameLayout root;
    private final Activity activity;
    private final List<ApkEntry> apps;
    private final Listener listener;
    private final FrameLayout page;
    private int currentPage = PAGE_MAIN;
    private boolean detailFromDesktop;

    SettingsView(Activity activity, List<ApkEntry> apps, Listener listener) {
        this.activity = activity;
        this.apps = apps;
        this.listener = listener;
        root = new FrameLayout(activity);
        root.setBackground(new GradientDrawable(
                GradientDrawable.Orientation.TOP_BOTTOM,
                new int[] {HostTheme.BG_TOP, 0xFFEEF4FB, HostTheme.BG_BOTTOM}));
        root.setClickable(true);
        root.setVisibility(View.GONE);
        page = new FrameLayout(activity);
        root.addView(page, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
    }

    boolean isOpen() {
        return root.getVisibility() == View.VISIBLE;
    }

    void open() {
        detailFromDesktop = false;
        showMain();
        root.setVisibility(View.VISIBLE);
    }

    /** 从桌面“查看应用信息”直接进入应用详情，返回时回到桌面。 */
    void openAppInfo(ApkEntry app) {
        showDetail(app, true);
        root.setVisibility(View.VISIBLE);
    }

    void close() {
        if (root.getVisibility() != View.VISIBLE) return;
        root.setVisibility(View.GONE);
        currentPage = PAGE_MAIN;
        detailFromDesktop = false;
        listener.onClosed();
    }

    /** 返回键：按层级逐级返回，设置主页返回桌面。 */
    boolean handleBack() {
        if (!isOpen()) return false;
        switch (currentPage) {
            case PAGE_DETAIL:
                leaveDetail();
                break;
            case PAGE_LANGUAGE:
            case PAGE_APPS:
            case PAGE_NETWORK:
            case PAGE_LOCATION:
            case PAGE_SYSTEM:
                showMain();
                break;
            default:
                close();
                break;
        }
        return true;
    }

    // ---- 一级：设置主页（仅入口） ----

    private void showMain() {
        currentPage = PAGE_MAIN;
        page.removeAllViews();
        LinearLayout content = startPage("设置", "‹ 返回", this::close);

        LinearLayout card = card();
        card.addView(buildEntryRow(
                "系统设置",
                "调试模式 · " + (VmSettings.isDebugModeEnabled(activity) ? "已开启" : "已关闭"),
                this::showSystemSettings), new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT));
        card.addView(divider());
        card.addView(buildEntryRow(
                "虚拟环境语言",
                VmSettings.labelForTag(VmSettings.getLocaleTag(activity)),
                this::showLanguage), new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT));
        card.addView(divider());
        String networkSummary;
        try {
            NetworkInfoSnapshot net = NetworkInfoSnapshot.read(activity);
            networkSummary = net.transportLabel + " · " + net.mac;
        } catch (Throwable ignored) {
            networkSummary = "查看网络状态与自定义 MAC";
        }
        card.addView(buildEntryRow(
                "网络信息",
                networkSummary,
                this::showNetworkInfo), new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT));
        card.addView(divider());
        String locationSummary;
        try {
            LocationInfoSnapshot loc = LocationInfoSnapshot.read(activity);
            locationSummary = !loc.permissionGranted ? "未授权 · 点击查看"
                    : (loc.locationEnabled ? (loc.hasLocation ? loc.coordinateText() : "定位已开启")
                    : "定位服务已关闭");
        } catch (Throwable ignored) {
            locationSummary = "查看宿主位置信息";
        }
        card.addView(buildEntryRow(
                "位置信息",
                locationSummary,
                this::showLocationInfo), new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT));
        card.addView(divider());
        card.addView(buildEntryRow(
                "已安装应用",
                apps.size() + " 个应用",
                this::showAppList), new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT));
        content.addView(card);
    }

    // ---- 二级：位置信息 ----

    private void showLocationInfo() {
        currentPage = PAGE_LOCATION;
        page.removeAllViews();
        LinearLayout content = startPage("位置信息", "‹ 设置", this::showMain);
        LocationInfoSnapshot loc = LocationInfoSnapshot.read(activity);
        SimpleDateFormat timeFormat =
                new SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.getDefault());
        timeFormat.setLenient(false);

        LinearLayout statusCard = card();
        addDetailRow(statusCard, "宿主位置权限", loc.permissionLabel(), false);
        addDetailRow(statusCard, "当前值来源", loc.customized ? "已自定义" : "宿主实际值", false);
        content.addView(statusCard);

        LinearLayout editor = card();
        LinearLayout serviceRow = new LinearLayout(activity);
        serviceRow.setOrientation(LinearLayout.HORIZONTAL);
        serviceRow.setGravity(Gravity.CENTER_VERTICAL);
        serviceRow.setPadding(HostTheme.dp(activity, 16), HostTheme.dp(activity, 12),
                HostTheme.dp(activity, 12), HostTheme.dp(activity, 6));
        TextView serviceLabel = text("VM 定位服务", 14, HostTheme.TEXT);
        serviceRow.addView(serviceLabel, new LinearLayout.LayoutParams(
                0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
        Switch serviceSwitch = new Switch(activity);
        serviceSwitch.setChecked(loc.locationEnabled);
        serviceRow.addView(serviceSwitch);
        editor.addView(serviceRow);

        EditText providerInput = locationInput(loc.provider, InputType.TYPE_CLASS_TEXT
                | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS, false);
        addLocationField(editor, "定位来源（gps / network / fused / passive）", providerInput);

        EditText latitudeInput = locationInput(
                String.format(Locale.ROOT, "%.6f", loc.latitude),
                InputType.TYPE_CLASS_NUMBER | InputType.TYPE_NUMBER_FLAG_DECIMAL
                        | InputType.TYPE_NUMBER_FLAG_SIGNED, true);
        addLocationField(editor, "纬度（-90 ~ 90）", latitudeInput);

        EditText longitudeInput = locationInput(
                String.format(Locale.ROOT, "%.6f", loc.longitude),
                InputType.TYPE_CLASS_NUMBER | InputType.TYPE_NUMBER_FLAG_DECIMAL
                        | InputType.TYPE_NUMBER_FLAG_SIGNED, true);
        addLocationField(editor, "经度（-180 ~ 180）", longitudeInput);

        EditText altitudeInput = locationInput(
                String.format(Locale.ROOT, "%.2f", loc.altitude),
                InputType.TYPE_CLASS_NUMBER | InputType.TYPE_NUMBER_FLAG_DECIMAL
                        | InputType.TYPE_NUMBER_FLAG_SIGNED, true);
        addLocationField(editor, "海拔（米）", altitudeInput);

        EditText accuracyInput = locationInput(
                String.format(Locale.ROOT, "%.2f", loc.accuracy),
                InputType.TYPE_CLASS_NUMBER | InputType.TYPE_NUMBER_FLAG_DECIMAL, true);
        addLocationField(editor, "定位精度（米）", accuracyInput);

        EditText timeInput = locationInput(
                loc.time > 0 ? timeFormat.format(new Date(loc.time))
                        : timeFormat.format(new Date()),
                InputType.TYPE_CLASS_DATETIME | InputType.TYPE_DATETIME_VARIATION_NORMAL, true);
        addLocationField(editor, "更新时间（yyyy-MM-dd HH:mm:ss）", timeInput);

        TextView error = text("", 11, 0xFFD64545);
        error.setPadding(HostTheme.dp(activity, 16), HostTheme.dp(activity, 4),
                HostTheme.dp(activity, 16), 0);
        error.setVisibility(View.GONE);
        editor.addView(error);

        LinearLayout actions = new LinearLayout(activity);
        actions.setOrientation(LinearLayout.HORIZONTAL);
        actions.setGravity(Gravity.CENTER_VERTICAL);
        actions.setPadding(HostTheme.dp(activity, 16), HostTheme.dp(activity, 12),
                HostTheme.dp(activity, 16), HostTheme.dp(activity, 14));

        TextView reset = actionButton("恢复宿主默认", false, () -> {
            VmSettings.clearLocationOverrides(activity);
            listener.onLocationSettingsChanged();
            Toast.makeText(activity, "已恢复宿主默认位置信息", Toast.LENGTH_SHORT).show();
            showLocationInfo();
        });
        LinearLayout.LayoutParams resetParams = new LinearLayout.LayoutParams(
                0, HostTheme.dp(activity, 42), 1f);
        resetParams.setMargins(0, 0, HostTheme.dp(activity, 8), 0);
        actions.addView(reset, resetParams);

        TextView save = actionButton("保存", true, () -> {
            String provider = providerInput.getText() == null ? ""
                    : providerInput.getText().toString().trim().toLowerCase(Locale.ROOT);
            if (!LocationInfoSnapshot.isValidProvider(provider)) {
                error.setText("定位来源只能是 gps、network、fused 或 passive");
                error.setVisibility(View.VISIBLE);
                return;
            }
            Double latitude = parseLocationDouble(latitudeInput);
            if (latitude == null || latitude < -90 || latitude > 90) {
                error.setText("纬度必须是 -90 到 90 之间的数字");
                error.setVisibility(View.VISIBLE);
                return;
            }
            Double longitude = parseLocationDouble(longitudeInput);
            if (longitude == null || longitude < -180 || longitude > 180) {
                error.setText("经度必须是 -180 到 180 之间的数字");
                error.setVisibility(View.VISIBLE);
                return;
            }
            Double altitude = parseLocationDouble(altitudeInput);
            if (altitude == null) {
                error.setText("海拔必须是数字");
                error.setVisibility(View.VISIBLE);
                return;
            }
            Double accuracy = parseLocationDouble(accuracyInput);
            if (accuracy == null || accuracy < 0) {
                error.setText("定位精度必须是大于等于 0 的数字");
                error.setVisibility(View.VISIBLE);
                return;
            }
            long timeMillis;
            String timeRaw = timeInput.getText() == null ? ""
                    : timeInput.getText().toString().trim();
            try {
                Date parsed = timeFormat.parse(timeRaw);
                if (parsed == null) throw new ParseException(timeRaw, 0);
                timeMillis = parsed.getTime();
            } catch (ParseException ignored) {
                error.setText("更新时间格式应为 yyyy-MM-dd HH:mm:ss");
                error.setVisibility(View.VISIBLE);
                return;
            }
            VmSettings.setLocationOverrides(activity, serviceSwitch.isChecked(), provider,
                    latitude, longitude, altitude, accuracy, timeMillis);
            listener.onLocationSettingsChanged();
            Toast.makeText(activity, "已保存位置信息", Toast.LENGTH_SHORT).show();
            showLocationInfo();
        });
        actions.addView(save, new LinearLayout.LayoutParams(
                0, HostTheme.dp(activity, 42), 1f));
        editor.addView(actions);
        content.addView(editor);

        if (!loc.permissionGranted) {
            LinearLayout permissionCard = card();
            LinearLayout permissionActions = new LinearLayout(activity);
            permissionActions.setPadding(HostTheme.dp(activity, 14), HostTheme.dp(activity, 12),
                    HostTheme.dp(activity, 14), HostTheme.dp(activity, 12));
            TextView grant = actionButton("授权宿主位置权限", false, () ->
                    activity.requestPermissions(new String[] {
                            Manifest.permission.ACCESS_FINE_LOCATION,
                            Manifest.permission.ACCESS_COARSE_LOCATION
                    }, REQUEST_LOCATION_PERMISSION));
            permissionActions.addView(grant, new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.MATCH_PARENT, HostTheme.dp(activity, 42)));
            permissionCard.addView(permissionActions);
            content.addView(permissionCard);
        }

        content.addView(hintText("保存后立即生效：VM 内应用通过 LocationManager "
                + "读取这里的定位服务状态、来源、经纬度、海拔、精度与时间；"
                + "“恢复宿主默认”会清除自定义值。"));
    }

    private EditText locationInput(String value, int inputType, boolean mono) {
        EditText input = new EditText(activity);
        input.setSingleLine(true);
        input.setText(value == null ? "" : value);
        input.setTextColor(HostTheme.TEXT);
        input.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14);
        if (mono) input.setTypeface(Typeface.MONOSPACE);
        input.setInputType(inputType);
        input.setPadding(HostTheme.dp(activity, 12), HostTheme.dp(activity, 10),
                HostTheme.dp(activity, 12), HostTheme.dp(activity, 10));
        input.setBackground(HostTheme.card(activity, 0xFFF5F8FD, 12, 0xFFDCE6F3, 1f));
        return input;
    }

    private void addLocationField(LinearLayout parent, String label, EditText input) {
        LinearLayout field = new LinearLayout(activity);
        field.setOrientation(LinearLayout.VERTICAL);
        field.setPadding(HostTheme.dp(activity, 16), HostTheme.dp(activity, 6),
                HostTheme.dp(activity, 16), HostTheme.dp(activity, 6));
        field.addView(text(label, 11, HostTheme.TEXT_SECONDARY));
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT);
        params.topMargin = HostTheme.dp(activity, 5);
        field.addView(input, params);
        parent.addView(field);
    }

    private static Double parseLocationDouble(EditText input) {
        if (input == null || input.getText() == null) return null;
        String raw = input.getText().toString().trim();
        if (raw.isEmpty()) return null;
        try {
            double value = Double.parseDouble(raw);
            if (Double.isNaN(value) || Double.isInfinite(value)) return null;
            return value;
        } catch (NumberFormatException ignored) {
            return null;
        }
    }

    boolean onRequestPermissionsResult(int requestCode) {
        if (requestCode == REQUEST_LOCATION_PERMISSION && currentPage == PAGE_LOCATION) {
            showLocationInfo();
            return true;
        }
        return false;
    }

    // ---- 二级：网络信息（状态查看 + VM MAC 自定义） ----

    private void showNetworkInfo() {
        currentPage = PAGE_NETWORK;
        page.removeAllViews();
        LinearLayout content = startPage("网络信息", "‹ 设置", this::showMain);
        NetworkInfoSnapshot net = NetworkInfoSnapshot.read(activity);

        LinearLayout statusCard = card();
        addDetailRow(statusCard, "网络状态", net.connected ? "已连接" : "未连接", false);
        addDetailRow(statusCard, "网络类型", net.transportLabel, false);
        addDetailRow(statusCard, "Wi-Fi 名称", net.ssid, false);
        addDetailRow(statusCard, "路由器地址（BSSID）", net.bssid, true);
        addDetailRow(statusCard, "IP 地址", net.ipv4, true);
        addDetailRow(statusCard, "网关", net.gateway, true);
        addDetailRow(statusCard, "DNS", net.dns, true);
        content.addView(statusCard);

        LinearLayout macCard = card();
        addDetailRow(macCard, "VM 应用读取的 MAC 地址", net.mac, true);
        macCard.addView(divider());

        LinearLayout editor = new LinearLayout(activity);
        editor.setOrientation(LinearLayout.VERTICAL);
        editor.setPadding(HostTheme.dp(activity, 16), HostTheme.dp(activity, 12),
                HostTheme.dp(activity, 16), HostTheme.dp(activity, 14));
        editor.addView(text("自定义 MAC 地址", 11, HostTheme.TEXT_SECONDARY));

        EditText input = new EditText(activity);
        input.setSingleLine(true);
        input.setText(VmSettings.getCustomMac(activity));
        input.setHint("留空跟随宿主实际 MAC（不可用时为 " + VmSettings.DEFAULT_VM_MAC + "）");
        input.setHintTextColor(0xFF9AA7B8);
        input.setTextColor(HostTheme.TEXT);
        input.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14);
        input.setTypeface(Typeface.MONOSPACE);
        input.setInputType(InputType.TYPE_CLASS_TEXT
                | InputType.TYPE_TEXT_FLAG_CAP_CHARACTERS
                | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS
                | InputType.TYPE_TEXT_VARIATION_VISIBLE_PASSWORD);
        input.setPadding(HostTheme.dp(activity, 12), HostTheme.dp(activity, 10),
                HostTheme.dp(activity, 12), HostTheme.dp(activity, 10));
        input.setBackground(HostTheme.card(activity, 0xFFF5F8FD, 12,
                0xFFDCE6F3, 1f));
        LinearLayout.LayoutParams inputParams = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT);
        inputParams.topMargin = HostTheme.dp(activity, 7);
        editor.addView(input, inputParams);

        TextView error = text("", 11, 0xFFD64545);
        error.setPadding(HostTheme.dp(activity, 2), HostTheme.dp(activity, 6), 0, 0);
        error.setVisibility(View.GONE);
        editor.addView(error);

        LinearLayout actions = new LinearLayout(activity);
        actions.setOrientation(LinearLayout.HORIZONTAL);
        actions.setGravity(Gravity.CENTER_VERTICAL);
        actions.setPadding(0, HostTheme.dp(activity, 12), 0, 0);

        TextView reset = actionButton("恢复默认", false, () -> {
            VmSettings.setCustomMac(activity, "");
            listener.onNetworkSettingsChanged();
            Toast.makeText(activity, "已恢复默认 MAC 地址", Toast.LENGTH_SHORT).show();
            showNetworkInfo();
        });
        LinearLayout.LayoutParams resetParams = new LinearLayout.LayoutParams(
                0, HostTheme.dp(activity, 42), 1f);
        resetParams.setMargins(0, 0, HostTheme.dp(activity, 8), 0);
        actions.addView(reset, resetParams);

        TextView save = actionButton("保存", true, () -> {
            String raw = input.getText() == null ? "" : input.getText().toString();
            String normalized = VmSettings.normalizeMac(raw);
            if (normalized == null) {
                error.setText("MAC 格式不正确，应为 6 组十六进制，例如 02:11:22:33:44:55");
                error.setVisibility(View.VISIBLE);
                return;
            }
            boolean resetToDefault = normalized.isEmpty();
            VmSettings.setCustomMac(activity, normalized);
            listener.onNetworkSettingsChanged();
            Toast.makeText(activity,
                    resetToDefault ? "已恢复默认 MAC 地址" : "已保存自定义 MAC 地址",
                    Toast.LENGTH_SHORT).show();
            showNetworkInfo();
        });
        actions.addView(save, new LinearLayout.LayoutParams(
                0, HostTheme.dp(activity, 42), 1f));
        editor.addView(actions);
        macCard.addView(editor, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT));
        content.addView(macCard);

        content.addView(hintText("VM 内应用通过 WifiInfo.getMacAddress() / "
                + "NetworkInterface.getHardwareAddress() 读取该 MAC；保存后立即生效，无需重启应用。"));
    }

    private TextView actionButton(String label, boolean primary, Runnable action) {
        TextView button = text(label, 14, primary ? 0xFFFFFFFF : HostTheme.ACCENT);
        button.setTypeface(Typeface.DEFAULT_BOLD);
        button.setGravity(Gravity.CENTER);
        button.setBackground(new RippleDrawable(
                ColorStateList.valueOf(primary ? 0x40FFFFFF : 0x20315CAB),
                HostTheme.card(activity, primary ? HostTheme.ACCENT : 0xFFEDF3FC, 12),
                null));
        button.setOnClickListener(view -> action.run());
        return button;
    }

    // ---- 二级：系统设置（调试模式） ----

    private void showSystemSettings() {
        currentPage = PAGE_SYSTEM;
        page.removeAllViews();
        LinearLayout content = startPage("系统设置", "‹ 设置", this::showMain);

        LinearLayout card = card();
        LinearLayout row = new LinearLayout(activity);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(HostTheme.dp(activity, 16), HostTheme.dp(activity, 14),
                HostTheme.dp(activity, 16), HostTheme.dp(activity, 14));

        LinearLayout texts = new LinearLayout(activity);
        texts.setOrientation(LinearLayout.VERTICAL);
        texts.addView(text("调试模式", 15, HostTheme.TEXT));
        TextView summary = text("打开应用时显示内存与 CPU 透明浮窗", 12,
                HostTheme.TEXT_SECONDARY);
        summary.setPadding(0, HostTheme.dp(activity, 3), 0, 0);
        texts.addView(summary);
        row.addView(texts, new LinearLayout.LayoutParams(
                0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));

        Switch debugSwitch = new Switch(activity);
        debugSwitch.setChecked(VmSettings.isDebugModeEnabled(activity));
        debugSwitch.setOnCheckedChangeListener((buttonView, checked) -> {
            VmSettings.setDebugModeEnabled(activity, checked);
            listener.onDebugModeChanged(checked);
        });
        row.addView(debugSwitch);
        row.setOnClickListener(view -> debugSwitch.toggle());
        card.addView(row, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT));
        content.addView(card);
        content.addView(hintText("开启后，打开任意应用时右上角会显示当前进程内存和 CPU 占用信息；浮窗透明且不拦截应用操作。"));
    }

    // ---- 二级：虚拟环境语言 ----

    private void showLanguage() {
        currentPage = PAGE_LANGUAGE;
        page.removeAllViews();
        LinearLayout content = startPage("虚拟环境语言", "‹ 设置", this::showMain);

        LinearLayout card = card();
        String selected = VmSettings.getLocaleTag(activity);
        String[][] languages = VmSettings.LANGUAGES;
        for (int i = 0; i < languages.length; i++) {
            final String tag = languages[i][0];
            String label = languages[i][1];
            boolean checked = tag.equals(selected);
            LinearLayout row = new LinearLayout(activity);
            row.setOrientation(LinearLayout.HORIZONTAL);
            row.setGravity(Gravity.CENTER_VERTICAL);
            row.setPadding(HostTheme.dp(activity, 16), HostTheme.dp(activity, 14),
                    HostTheme.dp(activity, 16), HostTheme.dp(activity, 14));
            TextView name = text(label, 15, checked ? HostTheme.ACCENT : HostTheme.TEXT);
            if (checked) name.setTypeface(Typeface.DEFAULT_BOLD);
            row.addView(name, new LinearLayout.LayoutParams(
                    0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
            if (checked) {
                TextView mark = text("✓", 16, HostTheme.ACCENT);
                mark.setTypeface(Typeface.DEFAULT_BOLD);
                row.addView(mark);
            }
            row.setOnClickListener(view -> {
                VmSettings.setLocaleTag(activity, tag);
                listener.onLocaleChanged();
                showLanguage();
            });
            card.addView(row, new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.MATCH_PARENT,
                    LinearLayout.LayoutParams.WRAP_CONTENT));
            if (i < languages.length - 1) card.addView(divider());
        }
        content.addView(card);
        content.addView(hintText("设置虚拟环境使用的语言，新启动的应用生效"));
    }

    // ---- 二级：已安装应用列表 ----

    private void showAppList() {
        currentPage = PAGE_APPS;
        page.removeAllViews();
        LinearLayout content = startPage("已安装应用", "‹ 设置", this::showMain);

        LinearLayout card = card();
        if (apps.isEmpty()) {
            TextView empty = text("暂无已安装应用", 14, HostTheme.TEXT_SECONDARY);
            empty.setGravity(Gravity.CENTER);
            empty.setPadding(0, HostTheme.dp(activity, 24), 0, HostTheme.dp(activity, 24));
            card.addView(empty, new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.MATCH_PARENT,
                    LinearLayout.LayoutParams.WRAP_CONTENT));
            content.addView(card);
            return;
        }
        for (int i = 0; i < apps.size(); i++) {
            final ApkEntry app = apps.get(i);
            LinearLayout row = new LinearLayout(activity);
            row.setOrientation(LinearLayout.HORIZONTAL);
            row.setGravity(Gravity.CENTER_VERTICAL);
            row.setPadding(HostTheme.dp(activity, 12), HostTheme.dp(activity, 10),
                    HostTheme.dp(activity, 12), HostTheme.dp(activity, 10));
            row.addView(buildIcon(app, 40), new LinearLayout.LayoutParams(
                    HostTheme.dp(activity, 40), HostTheme.dp(activity, 40)));
            LinearLayout texts = new LinearLayout(activity);
            texts.setOrientation(LinearLayout.VERTICAL);
            texts.setPadding(HostTheme.dp(activity, 12), 0, HostTheme.dp(activity, 8), 0);
            TextView name = text(app.label == null || app.label.isEmpty()
                    ? app.apk.getName() : app.label, 14, HostTheme.TEXT);
            name.setMaxLines(1);
            name.setEllipsize(TextUtils.TruncateAt.END);
            texts.addView(name);
            String info = emptyTo(app.packageName, app.apk.getName());
            if (app.versionName != null && !app.versionName.isEmpty()) {
                info += " · " + app.versionName;
            }
            TextView sub = text(info, 11, HostTheme.TEXT_SECONDARY);
            sub.setMaxLines(1);
            sub.setEllipsize(TextUtils.TruncateAt.END);
            sub.setPadding(0, HostTheme.dp(activity, 2), 0, 0);
            texts.addView(sub);
            row.addView(texts, new LinearLayout.LayoutParams(
                    0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
            row.addView(text("›", 18, HostTheme.TEXT_SECONDARY));
            row.setOnClickListener(view -> showDetail(app, false));
            card.addView(row, new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.MATCH_PARENT,
                    LinearLayout.LayoutParams.WRAP_CONTENT));
            if (i < apps.size() - 1) card.addView(divider());
        }
        content.addView(card);
    }

    // ---- 三级：应用详情 ----

    private void leaveDetail() {
        if (detailFromDesktop) {
            detailFromDesktop = false;
            close();
        } else {
            showAppList();
        }
    }

    private void showDetail(ApkEntry app, boolean fromDesktop) {
        currentPage = PAGE_DETAIL;
        detailFromDesktop = fromDesktop;
        page.removeAllViews();
        LinearLayout content = startPage("应用详情",
                fromDesktop ? "‹ 桌面" : "‹ 已安装应用", this::leaveDetail);

        LinearLayout heading = new LinearLayout(activity);
        heading.setOrientation(LinearLayout.HORIZONTAL);
        heading.setGravity(Gravity.CENTER_VERTICAL);
        heading.setPadding(0, HostTheme.dp(activity, 4), 0, HostTheme.dp(activity, 16));
        heading.addView(buildIcon(app, 60), new LinearLayout.LayoutParams(
                HostTheme.dp(activity, 60), HostTheme.dp(activity, 60)));
        LinearLayout headingText = new LinearLayout(activity);
        headingText.setOrientation(LinearLayout.VERTICAL);
        headingText.setPadding(HostTheme.dp(activity, 14), 0, 0, 0);
        TextView name = text(app.label == null || app.label.isEmpty() ? app.apk.getName() : app.label,
                20, HostTheme.TEXT);
        name.setTypeface(Typeface.DEFAULT_BOLD);
        headingText.addView(name);
        TextView sub = text(app.packageName == null || app.packageName.isEmpty()
                ? app.apk.getName() : app.packageName, 12, HostTheme.TEXT_SECONDARY);
        sub.setPadding(0, HostTheme.dp(activity, 4), 0, 0);
        headingText.addView(sub);
        heading.addView(headingText, new LinearLayout.LayoutParams(
                0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
        content.addView(heading);

        LinearLayout detailCard = card();
        addDetailRow(detailCard, "应用名称",
                app.label == null || app.label.isEmpty() ? "未知" : app.label, true);
        addDetailRow(detailCard, "包名", emptyTo(app.packageName, "未知"), true);
        String versionName = emptyTo(app.versionName, "未知");
        if (app.versionCode > 0) versionName += "（" + app.versionCode + "）";
        addDetailRow(detailCard, "版本", versionName, false);
        addDetailRow(detailCard, "进程名", emptyTo(app.processName, "未知"), true);
        File apk = app.apk;
        addDetailRow(detailCard, "APK 大小", formatSize(apk.length()), false);
        addDetailRow(detailCard, "导入时间", formatTime(apk.lastModified()), false);
        addDetailRow(detailCard, "文件路径", apk.getAbsolutePath(), true);
        content.addView(detailCard);
    }

    // ---- 通用构建 ----

    /** 构建带标题栏 + 可滚动内容区的页面骨架，返回内容容器。 */
    private LinearLayout startPage(String titleText, String backText, Runnable backAction) {
        LinearLayout column = new LinearLayout(activity);
        column.setOrientation(LinearLayout.VERTICAL);
        column.addView(buildTopBar(titleText, backText, backAction),
                new LinearLayout.LayoutParams(
                        LinearLayout.LayoutParams.MATCH_PARENT,
                        LinearLayout.LayoutParams.WRAP_CONTENT));

        ScrollView scroll = new ScrollView(activity);
        scroll.setFillViewport(true);
        LinearLayout content = new LinearLayout(activity);
        content.setOrientation(LinearLayout.VERTICAL);
        content.setPadding(HostTheme.dp(activity, 16), HostTheme.dp(activity, 6),
                HostTheme.dp(activity, 16), HostTheme.dp(activity, 28));
        scroll.addView(content, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT,
                FrameLayout.LayoutParams.WRAP_CONTENT));
        column.addView(scroll, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f));
        page.addView(column, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
        return content;
    }

    private LinearLayout buildEntryRow(String title, String summary, Runnable onClick) {
        LinearLayout row = new LinearLayout(activity);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(HostTheme.dp(activity, 16), HostTheme.dp(activity, 14),
                HostTheme.dp(activity, 16), HostTheme.dp(activity, 14));
        LinearLayout texts = new LinearLayout(activity);
        texts.setOrientation(LinearLayout.VERTICAL);
        TextView name = text(title, 15, HostTheme.TEXT);
        texts.addView(name);
        if (summary != null && !summary.isEmpty()) {
            TextView sub = text(summary, 12, HostTheme.TEXT_SECONDARY);
            sub.setPadding(0, HostTheme.dp(activity, 3), 0, 0);
            texts.addView(sub);
        }
        row.addView(texts, new LinearLayout.LayoutParams(
                0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
        row.addView(text("›", 18, HostTheme.TEXT_SECONDARY));
        row.setOnClickListener(view -> onClick.run());
        return row;
    }

    private LinearLayout buildTopBar(String titleText, String backText, Runnable backAction) {
        LinearLayout bar = new LinearLayout(activity);
        bar.setOrientation(LinearLayout.HORIZONTAL);
        bar.setGravity(Gravity.CENTER_VERTICAL);
        bar.setPadding(HostTheme.dp(activity, 6), HostTheme.dp(activity, 10),
                HostTheme.dp(activity, 16), HostTheme.dp(activity, 8));
        TextView back = text(backText, 14, HostTheme.ACCENT);
        back.setPadding(HostTheme.dp(activity, 10), HostTheme.dp(activity, 8),
                HostTheme.dp(activity, 10), HostTheme.dp(activity, 8));
        back.setOnClickListener(view -> backAction.run());
        bar.addView(back);
        TextView title = text(titleText, 17, HostTheme.TEXT);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        title.setPadding(HostTheme.dp(activity, 6), 0, 0, 0);
        bar.addView(title);
        return bar;
    }

    private View buildIcon(ApkEntry app, int sizeDp) {
        FrameLayout box = new FrameLayout(activity);
        box.setBackground(HostTheme.card(activity, HostTheme.CARD_SOFT, 14));
        Drawable icon = app.icon;
        if (icon != null) {
            ImageView image = new ImageView(activity);
            image.setImageDrawable(icon);
            int padding = HostTheme.dp(activity, sizeDp / 6);
            image.setPadding(padding, padding, padding, padding);
            box.addView(image, new FrameLayout.LayoutParams(
                    FrameLayout.LayoutParams.MATCH_PARENT,
                    FrameLayout.LayoutParams.MATCH_PARENT));
        } else {
            String label = app.label == null || app.label.isEmpty()
                    ? app.apk.getName() : app.label;
            TextView glyph = text(label.substring(0, 1).toUpperCase(Locale.getDefault()),
                    sizeDp * 0.42f, HostTheme.ACCENT);
            glyph.setTypeface(Typeface.DEFAULT_BOLD);
            glyph.setGravity(Gravity.CENTER);
            box.addView(glyph, new FrameLayout.LayoutParams(
                    FrameLayout.LayoutParams.MATCH_PARENT,
                    FrameLayout.LayoutParams.MATCH_PARENT));
        }
        return box;
    }

    private void addDetailRow(LinearLayout card, String label, String value,
                              boolean selectable) {
        if (card.getChildCount() > 0) card.addView(divider());
        LinearLayout row = new LinearLayout(activity);
        row.setOrientation(LinearLayout.VERTICAL);
        row.setPadding(HostTheme.dp(activity, 16), HostTheme.dp(activity, 11),
                HostTheme.dp(activity, 16), HostTheme.dp(activity, 11));
        row.addView(text(label, 11, HostTheme.TEXT_SECONDARY));
        TextView valueView = text(value, 14, HostTheme.TEXT);
        valueView.setPadding(0, HostTheme.dp(activity, 3), 0, 0);
        if (selectable) valueView.setTextIsSelectable(true);
        row.addView(valueView);
        card.addView(row, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT));
    }

    private LinearLayout card() {
        LinearLayout card = new LinearLayout(activity);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setBackground(HostTheme.card(activity, HostTheme.CARD, 14));
        card.setLayoutParams(new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT));
        return card;
    }

    private View divider() {
        View divider = new View(activity);
        divider.setBackgroundColor(0x12000000);
        divider.setLayoutParams(new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                Math.max(1, HostTheme.dp(activity, 0.5f))));
        return divider;
    }

    private TextView hintText(String value) {
        TextView hint = text(value, 11, HostTheme.TEXT_SECONDARY);
        hint.setPadding(HostTheme.dp(activity, 4), HostTheme.dp(activity, 10),
                HostTheme.dp(activity, 4), 0);
        return hint;
    }

    private TextView text(String value, float sizeSp, int color) {
        TextView view = new TextView(activity);
        view.setText(value);
        view.setTextColor(color);
        view.setTextSize(TypedValue.COMPLEX_UNIT_SP, sizeSp);
        return view;
    }

    private static String emptyTo(String value, String fallback) {
        return value == null || value.isEmpty() ? fallback : value;
    }

    private static String formatSize(long bytes) {
        if (bytes <= 0) return "未知";
        if (bytes < 1024) return bytes + " B";
        double kb = bytes / 1024.0;
        if (kb < 1024) return String.format(Locale.US, "%.1f KB", kb);
        return String.format(Locale.US, "%.2f MB", kb / 1024.0);
    }

    private static String formatTime(long millis) {
        if (millis <= 0) return "未知";
        return new SimpleDateFormat("yyyy-MM-dd HH:mm", Locale.US).format(new Date(millis));
    }
}
