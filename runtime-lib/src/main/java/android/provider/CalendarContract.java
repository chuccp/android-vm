package android.provider;

/**
 * Guest 侧 android.provider.CalendarContract（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class CalendarContract {

    public static final java.lang.String ACCOUNT_TYPE_LOCAL = "LOCAL";
    public static final java.lang.String ACTION_EVENT_REMINDER = "android.intent.action.EVENT_REMINDER";
    public static final java.lang.String ACTION_HANDLE_CUSTOM_EVENT = "android.provider.calendar.action.HANDLE_CUSTOM_EVENT";
    public static final java.lang.String ACTION_VIEW_MANAGED_PROFILE_CALENDAR_EVENT = "android.provider.calendar.action.VIEW_MANAGED_PROFILE_CALENDAR_EVENT";
    public static final java.lang.String AUTHORITY = "com.android.calendar";
    public static final java.lang.String CALLER_IS_SYNCADAPTER = "caller_is_syncadapter";
    public static final android.net.Uri CONTENT_URI = android.net.Uri.parse("content://com.android.calendar");
    public static final java.lang.String EXTRA_CUSTOM_APP_URI = "customAppUri";
    public static final java.lang.String EXTRA_EVENT_ALL_DAY = "allDay";
    public static final java.lang.String EXTRA_EVENT_BEGIN_TIME = "beginTime";
    public static final java.lang.String EXTRA_EVENT_END_TIME = "endTime";
    public static final java.lang.String EXTRA_EVENT_ID = "id";

    public CalendarContract() {
    }

    public static boolean startViewCalendarEventInManagedProfile(android.content.Context a0, long a1, long a2, long a3, boolean a4, int a5) {
        return false;
    }

    public final class Attendees implements android.provider.BaseColumns {

        public static final android.net.Uri CONTENT_URI = android.net.Uri.parse("content://com.android.calendar/attendees");

        public Attendees() {
        }

        public static android.database.Cursor query(android.content.ContentResolver a0, long a1, java.lang.String[] a2) {
            return null;
        }
    }

    public interface AttendeesColumns {

        public static final java.lang.String ATTENDEE_EMAIL = "attendeeEmail";
        public static final java.lang.String ATTENDEE_IDENTITY = "attendeeIdentity";
        public static final java.lang.String ATTENDEE_ID_NAMESPACE = "attendeeIdNamespace";
        public static final java.lang.String ATTENDEE_NAME = "attendeeName";
        public static final java.lang.String ATTENDEE_RELATIONSHIP = "attendeeRelationship";
        public static final java.lang.String ATTENDEE_STATUS = "attendeeStatus";
        public static final int ATTENDEE_STATUS_ACCEPTED = 1;
        public static final int ATTENDEE_STATUS_DECLINED = 2;
        public static final int ATTENDEE_STATUS_INVITED = 3;
        public static final int ATTENDEE_STATUS_NONE = 0;
        public static final int ATTENDEE_STATUS_TENTATIVE = 4;
        public static final java.lang.String ATTENDEE_TYPE = "attendeeType";
        public static final java.lang.String EVENT_ID = "event_id";
        public static final int RELATIONSHIP_ATTENDEE = 1;
        public static final int RELATIONSHIP_NONE = 0;
        public static final int RELATIONSHIP_ORGANIZER = 2;
        public static final int RELATIONSHIP_PERFORMER = 3;
        public static final int RELATIONSHIP_SPEAKER = 4;
        public static final int TYPE_NONE = 0;
        public static final int TYPE_OPTIONAL = 2;
        public static final int TYPE_REQUIRED = 1;
        public static final int TYPE_RESOURCE = 3;
    }

    public final class CalendarAlerts implements android.provider.BaseColumns {

        public static final android.net.Uri CONTENT_URI = android.net.Uri.parse("content://com.android.calendar/calendar_alerts");
        public static final android.net.Uri CONTENT_URI_BY_INSTANCE = android.net.Uri.parse("content://com.android.calendar/calendar_alerts/by_instance");

        public CalendarAlerts() {
        }
    }

    public interface CalendarAlertsColumns {

        public static final java.lang.String ALARM_TIME = "alarmTime";
        public static final java.lang.String BEGIN = "begin";
        public static final java.lang.String CREATION_TIME = "creationTime";
        public static final java.lang.String DEFAULT_SORT_ORDER = "begin ASC,title ASC";
        public static final java.lang.String END = "end";
        public static final java.lang.String EVENT_ID = "event_id";
        public static final java.lang.String MINUTES = "minutes";
        public static final java.lang.String NOTIFY_TIME = "notifyTime";
        public static final java.lang.String RECEIVED_TIME = "receivedTime";
        public static final java.lang.String STATE = "state";
        public static final int STATE_DISMISSED = 2;
        public static final int STATE_FIRED = 1;
        public static final int STATE_SCHEDULED = 0;
    }

    public final class CalendarCache implements android.provider.CalendarContract.CalendarCacheColumns {

        public static final java.lang.String KEY_TIMEZONE_INSTANCES = "timezoneInstances";
        public static final java.lang.String KEY_TIMEZONE_INSTANCES_PREVIOUS = "timezoneInstancesPrevious";
        public static final java.lang.String KEY_TIMEZONE_TYPE = "timezoneType";
        public static final java.lang.String TIMEZONE_TYPE_AUTO = "auto";
        public static final java.lang.String TIMEZONE_TYPE_HOME = "home";
        public static final android.net.Uri URI = android.net.Uri.parse("content://com.android.calendar/calendar_cache");

        public CalendarCache() {
        }
    }

    public interface CalendarCacheColumns {

        public static final java.lang.String KEY = "key";
        public static final java.lang.String VALUE = "value";
    }

    public interface CalendarColumns {

        public static final java.lang.String ALLOWED_ATTENDEE_TYPES = "allowedAttendeeTypes";
        public static final java.lang.String ALLOWED_AVAILABILITY = "allowedAvailability";
        public static final java.lang.String ALLOWED_REMINDERS = "allowedReminders";
        public static final java.lang.String CALENDAR_ACCESS_LEVEL = "calendar_access_level";
        public static final java.lang.String CALENDAR_COLOR = "calendar_color";
        public static final java.lang.String CALENDAR_COLOR_KEY = "calendar_color_index";
        public static final java.lang.String CALENDAR_DISPLAY_NAME = "calendar_displayName";
        public static final java.lang.String CALENDAR_TIME_ZONE = "calendar_timezone";
        public static final int CAL_ACCESS_CONTRIBUTOR = 500;
        public static final int CAL_ACCESS_EDITOR = 600;
        public static final int CAL_ACCESS_FREEBUSY = 100;
        public static final int CAL_ACCESS_NONE = 0;
        public static final int CAL_ACCESS_OVERRIDE = 400;
        public static final int CAL_ACCESS_OWNER = 700;
        public static final int CAL_ACCESS_READ = 200;
        public static final int CAL_ACCESS_RESPOND = 300;
        public static final int CAL_ACCESS_ROOT = 800;
        public static final java.lang.String CAN_MODIFY_TIME_ZONE = "canModifyTimeZone";
        public static final java.lang.String CAN_ORGANIZER_RESPOND = "canOrganizerRespond";
        public static final java.lang.String IS_PRIMARY = "isPrimary";
        public static final java.lang.String MAX_REMINDERS = "maxReminders";
        public static final java.lang.String OWNER_ACCOUNT = "ownerAccount";
        public static final java.lang.String SYNC_EVENTS = "sync_events";
        public static final java.lang.String VISIBLE = "visible";
    }

    public final class CalendarEntity implements android.provider.BaseColumns {

        public static final android.net.Uri CONTENT_URI = android.net.Uri.parse("content://com.android.calendar/calendar_entities");

        public CalendarEntity() {
        }

        public static android.content.EntityIterator newEntityIterator(android.database.Cursor a0) {
            return null;
        }
    }

    public interface CalendarSyncColumns {

        public static final java.lang.String CAL_SYNC1 = "cal_sync1";
        public static final java.lang.String CAL_SYNC10 = "cal_sync10";
        public static final java.lang.String CAL_SYNC2 = "cal_sync2";
        public static final java.lang.String CAL_SYNC3 = "cal_sync3";
        public static final java.lang.String CAL_SYNC4 = "cal_sync4";
        public static final java.lang.String CAL_SYNC5 = "cal_sync5";
        public static final java.lang.String CAL_SYNC6 = "cal_sync6";
        public static final java.lang.String CAL_SYNC7 = "cal_sync7";
        public static final java.lang.String CAL_SYNC8 = "cal_sync8";
        public static final java.lang.String CAL_SYNC9 = "cal_sync9";
    }

    public final class Calendars implements android.provider.BaseColumns {

        public static final java.lang.String CALENDAR_LOCATION = "calendar_location";
        public static final android.net.Uri CONTENT_URI = android.net.Uri.parse("content://com.android.calendar/calendars");
        public static final java.lang.String DEFAULT_SORT_ORDER = "calendar_displayName";
        public static final android.net.Uri ENTERPRISE_CONTENT_URI = android.net.Uri.parse("content://com.android.calendar/calendars");
        public static final java.lang.String NAME = "name";

        public Calendars() {
        }
    }

    public final class Colors implements android.provider.CalendarContract.ColorsColumns {

        public static final android.net.Uri CONTENT_URI = android.net.Uri.parse("content://com.android.calendar/colors");

        public Colors() {
        }
    }

    public interface ColorsColumns extends android.provider.SyncStateContract.Columns {

        public static final java.lang.String COLOR = "color";
        public static final java.lang.String COLOR_KEY = "color_index";
        public static final java.lang.String COLOR_TYPE = "color_type";
        public static final int TYPE_CALENDAR = 0;
        public static final int TYPE_EVENT = 1;
    }

    public final class EventDays implements android.provider.CalendarContract.EventDaysColumns {

        public static final android.net.Uri CONTENT_URI = android.net.Uri.parse("content://com.android.calendar/eventdays");

        public EventDays() {
        }

        public static android.database.Cursor query(android.content.ContentResolver a0, int a1, int a2, java.lang.String[] a3) {
            return null;
        }
    }

    public interface EventDaysColumns {

        public static final java.lang.String ENDDAY = "endDay";
        public static final java.lang.String STARTDAY = "startDay";
    }

    public final class Events implements android.provider.BaseColumns {

        public static final android.net.Uri CONTENT_EXCEPTION_URI = android.net.Uri.parse("content://com.android.calendar/exception");
        public static final android.net.Uri CONTENT_URI = android.net.Uri.parse("content://com.android.calendar/events");
        public static final android.net.Uri ENTERPRISE_CONTENT_URI = android.net.Uri.parse("content://com.android.calendar/events");

        public Events() {
        }
    }

    public interface EventsColumns {

        public static final int ACCESS_CONFIDENTIAL = 1;
        public static final int ACCESS_DEFAULT = 0;
        public static final java.lang.String ACCESS_LEVEL = "accessLevel";
        public static final int ACCESS_PRIVATE = 2;
        public static final int ACCESS_PUBLIC = 3;
        public static final java.lang.String ALL_DAY = "allDay";
        public static final java.lang.String AVAILABILITY = "availability";
        public static final int AVAILABILITY_BUSY = 0;
        public static final int AVAILABILITY_FREE = 1;
        public static final int AVAILABILITY_TENTATIVE = 2;
        public static final java.lang.String CALENDAR_ID = "calendar_id";
        public static final java.lang.String CAN_INVITE_OTHERS = "canInviteOthers";
        public static final java.lang.String CUSTOM_APP_PACKAGE = "customAppPackage";
        public static final java.lang.String CUSTOM_APP_URI = "customAppUri";
        public static final java.lang.String DESCRIPTION = "description";
        public static final java.lang.String DISPLAY_COLOR = "displayColor";
        public static final java.lang.String DTEND = "dtend";
        public static final java.lang.String DTSTART = "dtstart";
        public static final java.lang.String DURATION = "duration";
        public static final java.lang.String EVENT_COLOR = "eventColor";
        public static final java.lang.String EVENT_COLOR_KEY = "eventColor_index";
        public static final java.lang.String EVENT_END_TIMEZONE = "eventEndTimezone";
        public static final java.lang.String EVENT_LOCATION = "eventLocation";
        public static final java.lang.String EVENT_TIMEZONE = "eventTimezone";
        public static final java.lang.String EXDATE = "exdate";
        public static final java.lang.String EXRULE = "exrule";
        public static final java.lang.String GUESTS_CAN_INVITE_OTHERS = "guestsCanInviteOthers";
        public static final java.lang.String GUESTS_CAN_MODIFY = "guestsCanModify";
        public static final java.lang.String GUESTS_CAN_SEE_GUESTS = "guestsCanSeeGuests";
        public static final java.lang.String HAS_ALARM = "hasAlarm";
        public static final java.lang.String HAS_ATTENDEE_DATA = "hasAttendeeData";
        public static final java.lang.String HAS_EXTENDED_PROPERTIES = "hasExtendedProperties";
        public static final java.lang.String IS_ORGANIZER = "isOrganizer";
        public static final java.lang.String LAST_DATE = "lastDate";
        public static final java.lang.String LAST_SYNCED = "lastSynced";
        public static final java.lang.String ORGANIZER = "organizer";
        public static final java.lang.String ORIGINAL_ALL_DAY = "originalAllDay";
        public static final java.lang.String ORIGINAL_ID = "original_id";
        public static final java.lang.String ORIGINAL_INSTANCE_TIME = "originalInstanceTime";
        public static final java.lang.String ORIGINAL_SYNC_ID = "original_sync_id";
        public static final java.lang.String RDATE = "rdate";
        public static final java.lang.String RRULE = "rrule";
        public static final java.lang.String SELF_ATTENDEE_STATUS = "selfAttendeeStatus";
        public static final java.lang.String STATUS = "eventStatus";
        public static final int STATUS_CANCELED = 2;
        public static final int STATUS_CONFIRMED = 1;
        public static final int STATUS_TENTATIVE = 0;
        public static final java.lang.String SYNC_DATA1 = "sync_data1";
        public static final java.lang.String SYNC_DATA10 = "sync_data10";
        public static final java.lang.String SYNC_DATA2 = "sync_data2";
        public static final java.lang.String SYNC_DATA3 = "sync_data3";
        public static final java.lang.String SYNC_DATA4 = "sync_data4";
        public static final java.lang.String SYNC_DATA5 = "sync_data5";
        public static final java.lang.String SYNC_DATA6 = "sync_data6";
        public static final java.lang.String SYNC_DATA7 = "sync_data7";
        public static final java.lang.String SYNC_DATA8 = "sync_data8";
        public static final java.lang.String SYNC_DATA9 = "sync_data9";
        public static final java.lang.String TITLE = "title";
        public static final java.lang.String UID_2445 = "uid2445";
    }

    public final class EventsEntity implements android.provider.BaseColumns {

        public static final android.net.Uri CONTENT_URI = android.net.Uri.parse("content://com.android.calendar/event_entities");

        public EventsEntity() {
        }

        public static android.content.EntityIterator newEntityIterator(android.database.Cursor a0, android.content.ContentResolver a1) {
            return null;
        }

        public static android.content.EntityIterator newEntityIterator(android.database.Cursor a0, android.content.ContentProviderClient a1) {
            return null;
        }
    }

    public final class ExtendedProperties implements android.provider.BaseColumns {

        public static final android.net.Uri CONTENT_URI = android.net.Uri.parse("content://com.android.calendar/extendedproperties");

        public ExtendedProperties() {
        }
    }

    public interface ExtendedPropertiesColumns {

        public static final java.lang.String EVENT_ID = "event_id";
        public static final java.lang.String NAME = "name";
        public static final java.lang.String VALUE = "value";
    }

    public final class Instances implements android.provider.BaseColumns {

        public static final java.lang.String BEGIN = "begin";
        public static final android.net.Uri CONTENT_BY_DAY_URI = android.net.Uri.parse("content://com.android.calendar/instances/whenbyday");
        public static final android.net.Uri CONTENT_SEARCH_BY_DAY_URI = android.net.Uri.parse("content://com.android.calendar/instances/searchbyday");
        public static final android.net.Uri CONTENT_SEARCH_URI = android.net.Uri.parse("content://com.android.calendar/instances/search");
        public static final android.net.Uri CONTENT_URI = android.net.Uri.parse("content://com.android.calendar/instances/when");
        public static final java.lang.String END = "end";
        public static final java.lang.String END_DAY = "endDay";
        public static final java.lang.String END_MINUTE = "endMinute";
        public static final android.net.Uri ENTERPRISE_CONTENT_BY_DAY_URI = android.net.Uri.parse("content://com.android.calendar/instances/whenbyday");
        public static final android.net.Uri ENTERPRISE_CONTENT_SEARCH_BY_DAY_URI = android.net.Uri.parse("content://com.android.calendar/instances/searchbyday");
        public static final android.net.Uri ENTERPRISE_CONTENT_SEARCH_URI = android.net.Uri.parse("content://com.android.calendar/instances/search");
        public static final android.net.Uri ENTERPRISE_CONTENT_URI = android.net.Uri.parse("content://com.android.calendar/instances/when");
        public static final java.lang.String EVENT_ID = "event_id";
        public static final java.lang.String START_DAY = "startDay";
        public static final java.lang.String START_MINUTE = "startMinute";

        public Instances() {
        }

        public static android.database.Cursor query(android.content.ContentResolver a0, java.lang.String[] a1, long a2, long a3) {
            return null;
        }

        public static android.database.Cursor query(android.content.ContentResolver a0, java.lang.String[] a1, long a2, long a3, java.lang.String a4) {
            return null;
        }
    }

    public final class Reminders implements android.provider.BaseColumns {

        public static final android.net.Uri CONTENT_URI = android.net.Uri.parse("content://com.android.calendar/reminders");

        public Reminders() {
        }

        public static android.database.Cursor query(android.content.ContentResolver a0, long a1, java.lang.String[] a2) {
            return null;
        }
    }

    public interface RemindersColumns {

        public static final java.lang.String EVENT_ID = "event_id";
        public static final java.lang.String METHOD = "method";
        public static final int METHOD_ALARM = 4;
        public static final int METHOD_ALERT = 1;
        public static final int METHOD_DEFAULT = 0;
        public static final int METHOD_EMAIL = 2;
        public static final int METHOD_SMS = 3;
        public static final java.lang.String MINUTES = "minutes";
        public static final int MINUTES_DEFAULT = -1;
    }

    public interface SyncColumns extends android.provider.CalendarContract.CalendarSyncColumns {

        public static final java.lang.String ACCOUNT_NAME = "account_name";
        public static final java.lang.String ACCOUNT_TYPE = "account_type";
        public static final java.lang.String CAN_PARTIALLY_UPDATE = "canPartiallyUpdate";
        public static final java.lang.String DELETED = "deleted";
        public static final java.lang.String DIRTY = "dirty";
        public static final java.lang.String MUTATORS = "mutators";
        public static final java.lang.String _SYNC_ID = "_sync_id";
    }

    public final class SyncState implements android.provider.SyncStateContract.Columns {

        public static final android.net.Uri CONTENT_URI = android.net.Uri.parse("content://com.android.calendar/syncstate");

        public SyncState() {
        }
    }
}
