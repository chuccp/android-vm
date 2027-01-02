package com.nestvm.host.scene.adapter;

import android.content.Context;
import android.widget.CalendarView;
import android.widget.DatePicker;
import android.widget.FrameLayout;
import android.widget.NumberPicker;
import android.widget.ProgressBar;
import android.widget.RatingBar;
import android.widget.SeekBar;
import android.widget.TimePicker;

import com.nestvm.host.NativeBridge;
import com.nestvm.host.scene.controller.SceneRoutedEvent;
import com.nestvm.host.scene.model.SceneNode;
import com.nestvm.host.scene.model.SceneSemantics;

/** SeekBar/ProgressBar/RatingBar/NumberPicker/DatePicker/TimePicker/CalendarView adapter. */
public final class RangeAdapter implements HostWidgetAdapter {
    private final SceneAdapterEnvironment environment;

    public RangeAdapter(SceneAdapterEnvironment environment) {
        this.environment = environment;
    }

    @Override
    public boolean supports(SceneNode node) {
        return node.renderPath == SceneSemantics.RENDER_PATH_HOST_VIEW
                && node.semanticRole == SceneSemantics.SCENE_ROLE_RANGE;
    }

    @Override
    public ViewBinding create(Context context, SceneNode node) {
        android.view.View view;
        switch (node.platformWidget()) {
            case SceneSemantics.PLATFORM_WIDGET_SEEK_BAR:
                view = new SeekBar(context);
                break;
            case SceneSemantics.PLATFORM_WIDGET_RATING_BAR:
                view = new RatingBar(context);
                break;
            case SceneSemantics.PLATFORM_WIDGET_DATE_PICKER:
                view = new DatePickerHost(context);
                break;
            case SceneSemantics.PLATFORM_WIDGET_TIME_PICKER:
                view = new TimePickerHost(context);
                break;
            case SceneSemantics.PLATFORM_WIDGET_CALENDAR_VIEW:
                view = new CalendarViewHost(context);
                break;
            case SceneSemantics.PLATFORM_WIDGET_NUMBER_PICKER:
                view = new NumberPicker(context);
                break;
            case SceneSemantics.PLATFORM_WIDGET_PROGRESS_BAR:
                ProgressBar bar = new ProgressBar(context, null,
                        android.R.attr.progressBarStyleHorizontal);
                bar.setMax(100);
                view = bar;
                break;
            default:
                view = new SeekBar(context);
        }
        ViewBinding binding = new ViewBinding(view, node);
        update(binding, node);
        return binding;
    }

    @Override
    public void update(ViewBinding binding, SceneNode node) {
        if (binding.view instanceof DeferredPickerHost) {
            ((DeferredPickerHost) binding.view).setObjectId(node.objectId);
        }
        if (binding.view instanceof DatePickerHost) {
            ((DatePickerHost) binding.view).setDatePickerMode(node.datePickerMode());
            ((DatePickerHost) binding.view).setDateValue(node.progress);
        } else if (binding.view instanceof TimePickerHost) {
            ((TimePickerHost) binding.view).setTimePickerMode(node.timePickerMode());
            ((TimePickerHost) binding.view).setTimeValue(node.progress);
        } else if (binding.view instanceof CalendarViewHost) {
            CalendarViewHost host = (CalendarViewHost) binding.view;
            host.setDateValue(node.progress);
            host.setStyle(node);
        }
        HostViewSupport.applyWidgetState(binding.view, node);
        HostViewSupport.applyBackground(binding.view, node, environment);
        HostViewSupport.describeAccessibility(binding.view, node);
        binding.node = node;
    }

    @Override
    public void onInput(ViewBinding binding, SceneRoutedEvent event) {
    }

    @Override
    public void describeAccessibility(ViewBinding binding, SceneNode node) {
        HostViewSupport.describeAccessibility(binding.view, node);
    }

    @Override
    public void release(ViewBinding binding) {
    }

    /**
     * The framework SimpleMonthView caches its cell metrics in onLayout and skips
     * recomputation when only one dimension changes. Host views are first laid out
     * at 1x1 while their Scene section is hidden, so creating a picker then leaves
     * its internal layout permanently squeezed after the real width arrives. Keep
     * a stable wrapper as the Scene host view and create the real picker only once
     * the host has a usable size; rebuild it if that size changes.
     */
    private abstract static class DeferredPickerHost extends FrameLayout {
        private boolean pickerPending;
        protected int objectId;
        protected boolean applyingState;

        DeferredPickerHost(Context context) {
            super(context);
        }

        protected abstract android.view.View createPicker();

        protected abstract void applyPickerState(android.view.View picker);

        void setObjectId(int id) {
            objectId = id;
        }

        protected final void applyStateToPicker() {
            if (getChildCount() == 0) return;
            applyingState = true;
            try {
                applyPickerState(getChildAt(0));
            } finally {
                applyingState = false;
            }
        }

        @Override
        protected void onSizeChanged(int w, int h, int oldw, int oldh) {
            super.onSizeChanged(w, h, oldw, oldh);
            if (w <= 1 || h <= 1) {
                removeAllViews();
                return;
            }
            schedulePicker();
        }

        protected final void rebuildPicker() {
            removeAllViews();
            schedulePicker();
        }

        private void schedulePicker() {
            if (pickerPending) return;
            pickerPending = true;
            post(new Runnable() {
                @Override
                public void run() {
                    pickerPending = false;
                    if (getWidth() <= 1 || getHeight() <= 1) return;
                    removeAllViews();
                    android.view.View picker = createPicker();
                    addView(picker, new LayoutParams(
                            LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
                    applyStateToPicker();
                }
            });
        }
    }

    private static final class DatePickerHost extends DeferredPickerHost {
        private int dateYear = -1;
        private int dateMonth;
        private int dateDay;
        private int datePickerMode;

        DatePickerHost(Context context) {
            super(context);
        }

        void setDatePickerMode(int mode) {
            if (mode != 1 && mode != 2) return;
            if (datePickerMode == mode) return;
            datePickerMode = mode;
            if (getChildCount() > 0) rebuildPicker();
        }

        void setDateValue(int value) {
            if (value <= 0) return;
            int year = value / 10000;
            int month = (value / 100) % 100;
            int day = value % 100;
            if (year < 1900 || year > 2200 || month < 0 || month > 11
                    || day < 1 || day > 31) {
                return;
            }
            dateYear = year;
            dateMonth = month;
            dateDay = day;
            applyStateToPicker();
        }

        @Override
        protected android.view.View createPicker() {
            int layout = datePickerMode == 1
                    ? com.nestvm.host.R.layout.host_date_picker_spinner
                    : com.nestvm.host.R.layout.host_date_picker_calendar;
            DatePicker picker = (DatePicker) android.view.LayoutInflater
                    .from(getContext()).inflate(layout, this, false);
            picker.init(picker.getYear(), picker.getMonth(), picker.getDayOfMonth(),
                    new DatePicker.OnDateChangedListener() {
                        @Override
                        public void onDateChanged(DatePicker view, int year,
                                int monthOfYear, int dayOfMonth) {
                            if (applyingState || objectId == 0) return;
                            NativeBridge.nativeDispatchViewFields(
                                    objectId, year, monthOfYear, dayOfMonth);
                        }
                    });
            return picker;
        }

        @Override
        protected void applyPickerState(android.view.View picker) {
            if (dateYear > 0) {
                ((DatePicker) picker).updateDate(dateYear, dateMonth, dateDay);
            }
        }
    }

    private static final class TimePickerHost extends DeferredPickerHost {
        private int timeHour = -1;
        private int timeMinute;
        private int timePickerMode;

        TimePickerHost(Context context) {
            super(context);
        }

        void setTimePickerMode(int mode) {
            if (mode != 1 && mode != 2) return;
            if (timePickerMode == mode) return;
            timePickerMode = mode;
            if (getChildCount() > 0) rebuildPicker();
        }

        void setTimeValue(int value) {
            if (value <= 0) return;
            int minutes = value - 1;
            int hour = minutes / 60;
            int minute = minutes % 60;
            if (hour < 0 || hour > 23 || minute < 0 || minute > 59) return;
            timeHour = hour;
            timeMinute = minute;
            applyStateToPicker();
        }

        @Override
        protected android.view.View createPicker() {
            int layout = timePickerMode == 1
                    ? com.nestvm.host.R.layout.host_time_picker_spinner
                    : com.nestvm.host.R.layout.host_time_picker_clock;
            TimePicker picker = (TimePicker) android.view.LayoutInflater
                    .from(getContext()).inflate(layout, this, false);
            picker.setOnTimeChangedListener(new TimePicker.OnTimeChangedListener() {
                @Override
                public void onTimeChanged(TimePicker view, int hourOfDay, int minute) {
                    if (applyingState || objectId == 0) return;
                    NativeBridge.nativeDispatchViewFields(objectId, hourOfDay, minute, 0);
                }
            });
            return picker;
        }

        @Override
        protected void applyPickerState(android.view.View picker) {
            if (timeHour >= 0) {
                ((TimePicker) picker).setHour(timeHour);
                ((TimePicker) picker).setMinute(timeMinute);
            }
        }
    }

    private static final class CalendarViewHost extends DeferredPickerHost {
        private int dateDays;
        private int firstDayOfWeek;
        private int showWeekNumber;
        private int shownWeekCount;
        private int selectedWeekBg;
        private int focusedMonthColor;
        private int unfocusedMonthColor;
        private int selectedDateBarColor;
        private int weekDayColor;
        private boolean stylePending;

        CalendarViewHost(Context context) {
            super(context);
        }

        void setDateValue(int value) {
            if (value <= 0) return;
            dateDays = value;
            applyStateToPicker();
        }

        void setStyle(SceneNode node) {
            int first = node.calendarStyleInt(
                    SceneSemantics.PROPERTY_KEY_CALENDAR_FIRST_DAY_OF_WEEK);
            int showWeeks = node.calendarStyleInt(
                    SceneSemantics.PROPERTY_KEY_CALENDAR_SHOW_WEEK_NUMBER);
            int shown = node.calendarStyleInt(
                    SceneSemantics.PROPERTY_KEY_CALENDAR_SHOWN_WEEK_COUNT);
            int weekBg = node.calendarStyleInt(
                    SceneSemantics.PROPERTY_KEY_CALENDAR_SELECTED_WEEK_BG);
            int focused = node.calendarStyleInt(
                    SceneSemantics.PROPERTY_KEY_CALENDAR_FOCUSED_MONTH_COLOR);
            int unfocused = node.calendarStyleInt(
                    SceneSemantics.PROPERTY_KEY_CALENDAR_UNFOCUSED_MONTH_COLOR);
            int bar = node.calendarStyleInt(
                    SceneSemantics.PROPERTY_KEY_CALENDAR_SELECTED_DATE_BAR);
            int weekday = node.calendarStyleInt(
                    SceneSemantics.PROPERTY_KEY_CALENDAR_WEEK_DAY_COLOR);
            android.util.Log.d("NestCal", "style first=" + first + " show=" + showWeeks
                    + " shown=" + shown + " bg=" + Integer.toHexString(weekBg)
                    + " focus=" + Integer.toHexString(focused)
                    + " unf=" + Integer.toHexString(unfocused)
                    + " bar=" + Integer.toHexString(bar)
                    + " wd=" + Integer.toHexString(weekday));
            boolean changed = first != firstDayOfWeek || showWeeks != showWeekNumber
                    || shown != shownWeekCount || weekBg != selectedWeekBg
                    || focused != focusedMonthColor
                    || unfocused != unfocusedMonthColor
                    || bar != selectedDateBarColor || weekday != weekDayColor;
            if (!changed) return;
            firstDayOfWeek = first;
            showWeekNumber = showWeeks;
            shownWeekCount = shown;
            selectedWeekBg = weekBg;
            focusedMonthColor = focused;
            unfocusedMonthColor = unfocused;
            selectedDateBarColor = bar;
            weekDayColor = weekday;
            applyStateToPicker();
        }

        @Override
        protected android.view.View createPicker() {
            CalendarView calendar = new CalendarView(getContext());
            calendar.setOnDateChangeListener(new CalendarView.OnDateChangeListener() {
                @Override
                public void onSelectedDayChange(CalendarView view, int year,
                        int month, int dayOfMonth) {
                    if (applyingState || objectId == 0) return;
                    NativeBridge.nativeDispatchViewFields(
                            objectId, year, month, dayOfMonth);
                }
            });
            return calendar;
        }

        @Override
        protected void applyPickerState(android.view.View picker) {
            if (!(picker instanceof CalendarView)) return;
            CalendarView calendar = (CalendarView) picker;
            if (dateDays > 0) {
                calendar.setDate((long) dateDays * 86400000L);
            }
            if (firstDayOfWeek >= 1 && firstDayOfWeek <= 7) {
                calendar.setFirstDayOfWeek(firstDayOfWeek);
            }
            if (showWeekNumber != 0) {
                calendar.setShowWeekNumber(true);
            }
            if (shownWeekCount > 0) {
                calendar.setShownWeekCount(shownWeekCount);
            }
            if (selectedWeekBg != 0) {
                calendar.setSelectedWeekBackgroundColor(selectedWeekBg);
            }
            if (focusedMonthColor != 0) {
                calendar.setFocusedMonthDateColor(focusedMonthColor);
            }
            if (unfocusedMonthColor != 0) {
                calendar.setUnfocusedMonthDateColor(unfocusedMonthColor);
            }
            if (selectedDateBarColor != 0) {
                calendar.setSelectedDateVerticalBar(
                        new android.graphics.drawable.ColorDrawable(selectedDateBarColor));
            }
            scheduleMonthColorApply(calendar);
        }

        private void scheduleMonthColorApply(final CalendarView calendar) {
            if (stylePending) return;
            stylePending = true;
            calendar.post(new Runnable() {
                @Override
                public void run() {
                    stylePending = false;
                    applyMonthColors(calendar);
                }
            });
        }

        private void applyMonthColors(android.view.View view) {
            if (view == null) return;
            if (view.getClass().getName().contains("MonthView")) {
                android.util.Log.d("NestCal", "monthview " + view.getClass().getName());
            }
            if (view.getClass().getName().endsWith("SimpleMonthView")) {
                setIntField(view, "mWeekDayTextColor", weekDayColor);
                setIntField(view, "mFocusedMonthDateColor", focusedMonthColor);
                setIntField(view, "mUnfocusedMonthDateColor", unfocusedMonthColor);
                setIntField(view, "mSelectedWeekBackgroundColor", selectedWeekBg);
                view.invalidate();
            }
            if (view instanceof android.view.ViewGroup) {
                android.view.ViewGroup group = (android.view.ViewGroup) view;
                for (int i = 0; i < group.getChildCount(); i++) {
                    applyMonthColors(group.getChildAt(i));
                }
            }
        }

        private static void setIntField(Object target, String name, int value) {
            if (value == 0) return;
            try {
                java.lang.reflect.Field field = findField(target.getClass(), name);
                if (field != null) {
                    field.setAccessible(true);
                    field.setInt(target, value);
                }
            } catch (Throwable ignored) {
            }
        }

        private static java.lang.reflect.Field findField(Class<?> cls, String name) {
            while (cls != null) {
                try {
                    return cls.getDeclaredField(name);
                } catch (NoSuchFieldException e) {
                    cls = cls.getSuperclass();
                }
            }
            return null;
        }
    }
}
