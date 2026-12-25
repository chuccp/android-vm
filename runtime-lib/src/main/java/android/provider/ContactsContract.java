package android.provider;

import android.content.ContentResolver;
import android.content.Context;
import android.net.Uri;

/**
 * AOSP android.provider.ContactsContract 的 guest 面：常量与 Uri 均为标准契约值，
 * 供图片库/数据层等做"联系人库存在性/可用性"探测时引用，不访问宿主私有数据。
 */
public final class ContactsContract {
    private ContactsContract() {}

    public static final String AUTHORITY = "com.android.contacts";
    public static final Uri AUTHORITY_URI = Uri.parse("content://" + AUTHORITY);

    public static final class Contacts implements BaseColumns {
        public static final Uri CONTENT_URI = Uri.withAppendedPath(AUTHORITY_URI, "contacts");
        public static final Uri CONTENT_FILTER_URI = Uri.withAppendedPath(CONTENT_URI, "filter");
        public static final Uri CONTENT_LOOKUP_URI = Uri.parse("content://com.android.contacts/contacts/lookup");
        public static final String CONTENT_TYPE = "vnd.android.cursor.dir/contact";
        public static final String CONTENT_ITEM_TYPE = "vnd.android.cursor.item/contact";
        public static final String LOOKUP_KEY = "lookup";
        public static final String TIMES_CONTACTED = "times_contacted";
        public static final String LAST_TIME_CONTACTED = "last_time_contacted";
        public static final String STARRED = "starred";
        public static final String IN_VISIBLE_GROUP = "in_visible_group";
        public static final String HAS_PHONE_NUMBER = "has_phone_number";
        public static final String PHOTO_ID = "photo_id";
        public static final String PHOTO_URI = "photo_uri";
        public static final String PHOTO_THUMBNAIL_URI = "photo_thumbnail_uri";
        public static final String SEND_TO_VOICEMAIL = "send_to_voicemail";
        public static final String CUSTOM_RINGTONE = "custom_ringtone";
        public static final String DISPLAY_NAME = "display_name";
        public static final String DISPLAY_NAME_ALTERNATIVE = "display_name_alt";
        public static final String CONTACT_LAST_UPDATED_TIMESTAMP = "contact_last_updated_timestamp";
        public static final String IS_USER_PROFILE = "is_user_profile";
    }

    public interface BaseColumns {
        String _ID = "_id";
        String _COUNT = "_count";
    }

    public static final class Phone implements BaseColumns {
        public static final Uri CONTENT_URI = Uri.withAppendedPath(AUTHORITY_URI, "phones");
        public static final Uri CONTENT_FILTER_URI = Uri.withAppendedPath(CONTENT_URI, "filter");
        public static final String CONTENT_TYPE = "vnd.android.cursor.dir/phone";
        public static final String CONTENT_ITEM_TYPE = "vnd.android.cursor.item/phone";
        public static final String NUMBER = "number";
        public static final String TYPE = "type";
        public static final String LABEL = "label";
        public static final String NORMALIZED_NUMBER = "normalized_number";
    }

    public static final class Data implements BaseColumns {
        public static final Uri CONTENT_URI = Uri.withAppendedPath(AUTHORITY_URI, "data");
        public static final String CONTENT_TYPE = "vnd.android.cursor.dir/data";
        public static final String CONTENT_ITEM_TYPE = "vnd.android.cursor.item/data";
        public static final String RAW_CONTACT_ID = "raw_contact_id";
        public static final String MIMETYPE = "mimetype";
        public static final String DATA1 = "data1";
        public static final String DATA2 = "data2";
        public static final String DATA3 = "data3";
        public static final String DATA4 = "data4";
        public static final String DATA5 = "data5";
        public static final String DATA6 = "data6";
        public static final String DATA7 = "data7";
        public static final String DATA8 = "data8";
        public static final String DATA9 = "data9";
        public static final String DATA10 = "data10";
        public static final String DATA11 = "data11";
        public static final String DATA12 = "data12";
        public static final String DATA13 = "data13";
        public static final String DATA14 = "data14";
        public static final String DATA15 = "data15";
        public static final String IS_PRIMARY = "is_primary";
        public static final String IS_SUPER_PRIMARY = "is_super_primary";
    }

    public static final class RawContacts implements BaseColumns {
        public static final Uri CONTENT_URI = Uri.withAppendedPath(AUTHORITY_URI, "raw_contacts");
        public static final String CONTENT_TYPE = "vnd.android.cursor.dir/raw_contact";
        public static final String CONTENT_ITEM_TYPE = "vnd.android.cursor.item/raw_contact";
        public static final String ACCOUNT_TYPE = "account_type";
        public static final String ACCOUNT_NAME = "account_name";
        public static final String CONTACT_ID = "contact_id";
        public static final String DELETED = "deleted";
        public static final String DISPLAY_NAME = "display_name";
        public static final String DISPLAY_NAME_SOURCE = "display_name_source";
        public static final String PHONETIC_NAME = "phonetic_name";
        public static final String SYNC1 = "sync1";
        public static final String SYNC2 = "sync2";
        public static final String SYNC3 = "sync3";
        public static final String SYNC4 = "sync4";
        public static final String VERSION = "version";
        public static final String DIRTY = "dirty";
        public static final String SOURCE_ID = "sourceid";
        public static final int AGGREGATION_MODE_DEFAULT = 0;
        public static final int AGGREGATION_MODE_DISABLED = 2;
    }

    public static final class Groups implements BaseColumns {
        public static final Uri CONTENT_URI = Uri.withAppendedPath(AUTHORITY_URI, "groups");
        public static final Uri CONTENT_SUMMARY_URI = Uri.withAppendedPath(AUTHORITY_URI, "groups_summary");
        public static final String CONTENT_TYPE = "vnd.android.cursor.dir/group";
        public static final String CONTENT_ITEM_TYPE = "vnd.android.cursor.item/group";
        public static final String TITLE = "title";
        public static final String NOTES = "notes";
        public static final String GROUP_VISIBLE = "group_visible";
        public static final String AUTO_ADD = "auto_add";
        public static final String SYSTEM_ID = "system_id";
        public static final String DELETED = "deleted";
    }

    public static final class CommonDataKinds {
        private CommonDataKinds() {}

        public static final class StructuredName implements DataColumnsWithJoins {
            public static final String CONTENT_ITEM_TYPE = "vnd.android.cursor.item/name";
            public static final String DISPLAY_NAME = "data1";
            public static final String GIVEN_NAME = "data2";
            public static final String FAMILY_NAME = "data3";
            public static final String PREFIX = "data4";
            public static final String MIDDLE_NAME = "data5";
            public static final String SUFFIX = "data6";
            public static final String PHONETIC_GIVEN_NAME = "data7";
            public static final String PHONETIC_MIDDLE_NAME = "data8";
            public static final String PHONETIC_FAMILY_NAME = "data9";
        }

        public static final class Phone implements DataColumnsWithJoins {
            public static final Uri CONTENT_URI = Uri.withAppendedPath(Data.CONTENT_URI, "phones");
            public static final String CONTENT_ITEM_TYPE = "vnd.android.cursor.item/phone_v2";
            public static final String NUMBER = "data1";
            public static final String TYPE = "data2";
            public static final String LABEL = "data3";
            public static final String NORMALIZED_NUMBER = "data4";
            public static final int TYPE_HOME = 1;
            public static final int TYPE_MOBILE = 2;
            public static final int TYPE_WORK = 3;
            public static final int TYPE_FAX_WORK = 4;
            public static final int TYPE_FAX_HOME = 5;
            public static final int TYPE_PAGER = 6;
            public static final int TYPE_OTHER = 7;
            public static final int TYPE_CALLBACK = 8;
            public static final int TYPE_CAR = 9;
            public static final int TYPE_COMPANY_MAIN = 10;
            public static final int TYPE_ISDN = 11;
            public static final int TYPE_MAIN = 12;
            public static final int TYPE_OTHER_FAX = 13;
            public static final int TYPE_RADIO = 14;
            public static final int TYPE_TELEX = 15;
            public static final int TYPE_TTY_TDD = 16;
            public static final int TYPE_WORK_MOBILE = 17;
            public static final int TYPE_WORK_PAGER = 18;
            public static final int TYPE_ASSISTANT = 19;
            public static final int TYPE_MMS = 20;
            public static final int TYPE_CUSTOM = 0;
            public static CharSequence getTypeLabel(ContentResolver res, int type, CharSequence label) { return label != null ? label : ""; }
            public static int getTypeLabelResource(int type) { return 0; }
        }

        public static final class Email implements DataColumnsWithJoins {
            public static final String CONTENT_ITEM_TYPE = "vnd.android.cursor.item/email_v2";
            public static final String ADDRESS = "data1";
            public static final String TYPE = "data2";
            public static final String LABEL = "data3";
            public static final String DISPLAY_NAME = "data4";
            public static final int TYPE_HOME = 1;
            public static final int TYPE_WORK = 2;
            public static final int TYPE_OTHER = 3;
            public static final int TYPE_CUSTOM = 0;
            public static CharSequence getTypeLabel(ContentResolver res, int type, CharSequence label) { return label != null ? label : ""; }
            public static int getTypeLabelResource(int type) { return 0; }
        }

        public static final class Im implements DataColumnsWithJoins {
            public static final String CONTENT_ITEM_TYPE = "vnd.android.cursor.item/im";
            public static final String PROTOCOL = "data5";
            public static final String CUSTOM_PROTOCOL = "data6";
            public static final String TYPE = "data2";
            public static final String LABEL = "data3";
            public static final String DATA = "data1";
        }

        public static final class Organization implements DataColumnsWithJoins {
            public static final String CONTENT_ITEM_TYPE = "vnd.android.cursor.item/organization";
            public static final String COMPANY = "data1";
            public static final String TYPE = "data2";
            public static final String TITLE = "data3";
            public static final String DEPARTMENT = "data5";
            public static final String JOB_DESCRIPTION = "data6";
            public static final String SYMBOL = "data7";
            public static final String PHONETIC_NAME = "data8";
            public static final String OFFICE_LOCATION = "data9";
        }

        public static final class Nickname implements DataColumnsWithJoins {
            public static final String CONTENT_ITEM_TYPE = "vnd.android.cursor.item/nickname";
            public static final String NAME = "data1";
            public static final String TYPE = "data2";
            public static final String LABEL = "data3";
        }

        public static final class Photo implements DataColumnsWithJoins {
            public static final String CONTENT_ITEM_TYPE = "vnd.android.cursor.item/photo";
            public static final String PHOTO = "data15";
        }

        public static final class Note implements DataColumnsWithJoins {
            public static final String CONTENT_ITEM_TYPE = "vnd.android.cursor.item/note";
            public static final String NOTE = "data1";
        }

        public static final class Website implements DataColumnsWithJoins {
            public static final String CONTENT_ITEM_TYPE = "vnd.android.cursor.item/website";
            public static final String URL = "data1";
            public static final String TYPE = "data2";
            public static final String LABEL = "data3";
        }

        public static final class Event implements DataColumnsWithJoins {
            public static final String CONTENT_ITEM_TYPE = "vnd.android.cursor.item/contact_event";
            public static final String START_DATE = "data1";
            public static final String TYPE = "data2";
            public static final String LABEL = "data3";
        }

        public static final class Relation implements DataColumnsWithJoins {
            public static final String CONTENT_ITEM_TYPE = "vnd.android.cursor.item/relation";
            public static final String NAME = "data1";
            public static final String TYPE = "data2";
            public static final String LABEL = "data3";
        }

        public interface DataColumnsWithJoins extends DataColumns, BaseColumns {
        }

        public interface DataColumns extends BaseColumns {
            String RAW_CONTACT_ID = "raw_contact_id";
            String MIMETYPE = "mimetype";
            String DATA1 = "data1";
            String DATA2 = "data2";
            String DATA3 = "data3";
            String DATA4 = "data4";
            String DATA5 = "data5";
            String DATA6 = "data6";
            String DATA7 = "data7";
            String DATA8 = "data8";
            String DATA9 = "data9";
            String DATA10 = "data10";
            String DATA11 = "data11";
            String DATA12 = "data12";
            String DATA13 = "data13";
            String DATA14 = "data14";
            String DATA15 = "data15";
            String IS_PRIMARY = "is_primary";
            String IS_SUPER_PRIMARY = "is_super_primary";
        }
    }

    public static final class Settings implements BaseColumns {
        public static final Uri CONTENT_URI = Uri.withAppendedPath(AUTHORITY_URI, "settings");
        public static final String CONTENT_TYPE = "vnd.android.cursor.dir/setting";
        public static final String CONTENT_ITEM_TYPE = "vnd.android.cursor.item/setting";
        public static final String REMOVE_DUPLICATES = "remove_duplicates";
        public static final String NEW_CONTACT_ACCOUNTS = "new_contact_accounts";
        public static final String UNGROUPED_VISIBLE = "ungrouped_visible";
        public static final String SHOULD_SYNC = "should_sync";
        public static final String ANY_UNSYNCED = "any_unsynced";
        public static final String UNGROUPED_COUNT = "summ_count";
        public static final String UNGROUPED_WITH_PHONES = "summ_phones";
    }

    public static final class Directory implements BaseColumns {
        public static final Uri CONTENT_URI = Uri.withAppendedPath(AUTHORITY_URI, "directories");
        public static final String CONTENT_TYPE = "vnd.android.cursor.dir/directory";
        public static final String CONTENT_ITEM_TYPE = "vnd.android.cursor.item/directory";
        public static final String TYPE = "type";
        public static final String DIRECTORY_AUTHORITY = "directory_authority";
        public static final String RESOURCE_NAME = "resource_name";
        public static final String EXPORT_SUPPORTED = "export_supported";
        public static final String SHORTCUT_SUPPORTED = "shortcut_supported";
        public static final int TYPE_DEFAULT = 0;
    }

    public static final class QuickContact {
        public static final String ACTION_QUICK_CONTACT = "com.android.contacts.action.QUICK_CONTACT";
        public static final String EXTRA_TARGET_RECT = "android.intent.extra.TARGET_RECT";
        public static final String EXTRA_MODE = "android.intent.extra.MODE";
        public static final String EXTRA_EXCLUDE_MIMES = "android.intent.extra.EXCLUDE_MIMES";
        public static final String EXTRA_PRIORITIZED_MIMETYPE = "android.intent.extra.PRIORITIZED_MIMETYPE";
        public static final int MODE_SMALL = 1;
        public static final int MODE_MEDIUM = 2;
        public static final int MODE_LARGE = 3;
        public static final int PRIORITY_HIGH = 1000;
        public static final int PRIORITY_MEDIUM = 500;
        public static final int PRIORITY_LOW = 250;
    }

    public static final class DeletedContacts implements BaseColumns {
        public static final Uri CONTENT_URI = Uri.withAppendedPath(AUTHORITY_URI, "deleted_contacts");
        public static final String CONTACT_ID = "contact_id";
        public static final String CONTACT_DELETED_TIMESTAMP = "contact_deleted_timestamp";
    }

    public static final class AggregationExceptions {
        public static final String CONTENT_ITEM_TYPE = "vnd.android.cursor.item/aggregation_exception";
        public static final String TYPE = "type";
        public static final String RAW_CONTACT_ID1 = "raw_contact_id1";
        public static final String RAW_CONTACT_ID2 = "raw_contact_id2";
        public static final int TYPE_KEEP_SEPARATE = 1;
        public static final int TYPE_KEEP_TOGETHER = 2;
        public static final int TYPE_AUTOMATIC = 0;
    }
}
