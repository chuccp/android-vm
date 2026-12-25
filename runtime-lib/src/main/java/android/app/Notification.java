package android.app;

import android.content.Context;
import android.content.Intent;
import android.content.LocusId;
import android.graphics.Bitmap;
import android.media.AudioAttributes;
import android.net.Uri;
import android.graphics.drawable.Icon;
import android.os.Bundle;
import android.os.Parcel;
import android.os.Parcelable;
import android.widget.RemoteViews;

/**
 * 通知（AOSP android.app.Notification 公开面；§31.7 C 档 lib——复杂类禁 native：
 * 字段态 + Builder 组装面；通知下发归桥接层）。
 */
public class Notification implements Parcelable {

    /** AOSP 公开字段：通知小图标资源 id（非字符串；app 按 I 字段读写）。 */
    public int icon;
    public int iconLevel;
    public int number;
    public CharSequence tickerText;
    public CharSequence contentTitle;
    public CharSequence contentText;
    public CharSequence contentInfo;
    public CharSequence subText;
    public CharSequence[] remoteInputHistory;
    public PendingIntent contentIntent;
    public PendingIntent deleteIntent;
    public PendingIntent fullScreenIntent;
    public long when;
    public long[] whenItems;
    public boolean usesChronometer;
    public int priority;
    public boolean colorized;
    public int color;
    public int visibility;
    public int flags;
    public Bundle extras;
    public int ledARGB;
    public int ledOnMS;
    public int ledOffMS;
    public Uri sound;
    public AudioAttributes audioAttributes;
    public int defaults;
    /** AOSP Notification 公开字段：通知自定义/默认布局（androidx NotificationCompat 直接读写）。 */
    public RemoteViews contentView;
    public RemoteViews bigContentView;
    public RemoteViews headsUpContentView;
    public int audioStreamType = -1;
    public boolean vibrateSet;
    public long[] vibrate;
    public boolean silent;
    public Action[] actions;
    /** 渠道 id（AOSP Notification.mChannelId 公开投影；宿主通知桥消费）。 */
    public String channelId;

    public static final int FLAG_SHOW_LIGHTS = 0x00000001;
    public static final int FLAG_ONGOING_EVENT = 0x00000002;
    public static final int FLAG_INSISTENT = 0x00000004;
    public static final int FLAG_ONLY_ALERT_ONCE = 0x00000008;
    public static final int FLAG_AUTO_CANCEL = 0x00000010;
    public static final int FLAG_NO_CLEAR = 0x00000020;
    public static final int FLAG_FOREGROUND_SERVICE = 0x00000040;
    public static final int FLAG_HIGH_PRIORITY = 0x00000080;
    public static final int FLAG_LOCAL_ONLY = 0x00000100;
    public static final int FLAG_GROUP_SUMMARY = 0x00000200;

    public static final int VISIBILITY_PRIVATE = 0;
    public static final int VISIBILITY_PUBLIC = 1;
    public static final int VISIBILITY_SECRET = -1;

    public static final int PRIORITY_MIN = -2;
    public static final int PRIORITY_LOW = -1;
    public static final int PRIORITY_DEFAULT = 0;
    public static final int PRIORITY_HIGH = 1;
    public static final int PRIORITY_MAX = 2;

    public static final String EXTRA_TITLE = "android.title";
    public static final String EXTRA_TEXT = "android.text";
    public static final String EXTRA_SUB_TEXT = "android.subText";
    public static final String EXTRA_INFO_TEXT = "android.infoText";
    public static final String EXTRA_SUMMARY_TEXT = "android.summaryText";
    public static final String EXTRA_TITLE_BIG = "android.title.big";
    public static final String EXTRA_BIG_TEXT = "android.bigText";
    public static final String EXTRA_TEMPLATE = "android.template";

    public Notification() {
    }

    public Notification(Context context, int icon, CharSequence tickerText, long when) {
        this.icon = icon;
        this.tickerText = tickerText;
        this.when = when;
    }

    public void setLatestEventInfo(Context context, CharSequence contentTitle,
                                   CharSequence contentText, PendingIntent contentIntent) {
        this.contentTitle = contentTitle;
        this.contentText = contentText;
        this.contentIntent = contentIntent;
    }

    @Override
    public String toString() {
        return "Notification(" + this.contentTitle + "/" + this.contentText + ")";
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel out, int flags) {
        out.writeInt(icon);
        out.writeInt(iconLevel);
        out.writeInt(number);
        out.writeValue(tickerText);
        out.writeValue(contentTitle);
        out.writeValue(contentText);
        out.writeValue(contentInfo);
        out.writeValue(subText);
        out.writeValue(remoteInputHistory);
        out.writeParcelable(contentIntent, flags);
        out.writeParcelable(deleteIntent, flags);
        out.writeParcelable(fullScreenIntent, flags);
        out.writeLong(when);
        out.writeLongArray(whenItems);
        out.writeInt(usesChronometer ? 1 : 0);
        out.writeInt(priority);
        out.writeInt(colorized ? 1 : 0);
        out.writeInt(color);
        out.writeInt(visibility);
        out.writeInt(flags);
        out.writeBundle(extras);
        out.writeInt(ledARGB);
        out.writeInt(ledOnMS);
        out.writeInt(ledOffMS);
        out.writeInt(defaults);
        out.writeInt(audioStreamType);
        out.writeInt(vibrateSet ? 1 : 0);
        out.writeLongArray(vibrate);
        out.writeInt(silent ? 1 : 0);
        out.writeTypedArray(actions, flags);
        out.writeString(channelId);
    }

    public static final Parcelable.Creator<Notification> CREATOR =
            new Parcelable.Creator<Notification>() {
                @Override
                public Notification createFromParcel(Parcel source) {
                    Notification n = new Notification();
                    ClassLoader loader = Notification.class.getClassLoader();
                    n.icon = source.readInt();
                    n.iconLevel = source.readInt();
                    n.number = source.readInt();
                    n.tickerText = (CharSequence) source.readValue(loader);
                    n.contentTitle = (CharSequence) source.readValue(loader);
                    n.contentText = (CharSequence) source.readValue(loader);
                    n.contentInfo = (CharSequence) source.readValue(loader);
                    n.subText = (CharSequence) source.readValue(loader);
                    n.remoteInputHistory =
                            (CharSequence[]) source.readValue(loader);
                    n.contentIntent = source.readParcelable(loader);
                    n.deleteIntent = source.readParcelable(loader);
                    n.fullScreenIntent = source.readParcelable(loader);
                    n.when = source.readLong();
                    n.whenItems = source.createLongArray();
                    n.usesChronometer = source.readInt() != 0;
                    n.priority = source.readInt();
                    n.colorized = source.readInt() != 0;
                    n.color = source.readInt();
                    n.visibility = source.readInt();
                    n.flags = source.readInt();
                    n.extras = source.readBundle(loader);
                    n.ledARGB = source.readInt();
                    n.ledOnMS = source.readInt();
                    n.ledOffMS = source.readInt();
                    n.defaults = source.readInt();
                    n.audioStreamType = source.readInt();
                    n.vibrateSet = source.readInt() != 0;
                    n.vibrate = source.createLongArray();
                    n.silent = source.readInt() != 0;
                    n.actions = source.createTypedArray(Action.CREATOR);
                    n.channelId = source.readString();
                    return n;
                }

                @Override
                public Notification[] newArray(int size) {
                    return new Notification[size];
                }
            };

    /** 动作按钮（AOSP Notification.Action）。 */
    public static class Action implements Parcelable {
        public int icon;
        public CharSequence title;
        public PendingIntent actionIntent;
        public Bundle extras;
        private Icon mIcon;
        private boolean mAllowGeneratedReplies;
        private boolean mShowsUserInterface = true;
        private int mSemanticAction;
        private RemoteInput[] mRemoteInputs;

        public Action() {
        }

        public Action(int icon, CharSequence title, PendingIntent intent) {
            this.icon = icon;
            this.title = title;
            this.actionIntent = intent;
        }

        private Action(Builder builder) {
            icon = builder.mIconResId;
            mIcon = builder.mIcon;
            title = builder.mTitle;
            actionIntent = builder.mIntent;
            extras = builder.mExtras;
            mAllowGeneratedReplies = builder.mAllowGeneratedReplies;
            mShowsUserInterface = builder.mShowsUserInterface;
            mSemanticAction = builder.mSemanticAction;
            mRemoteInputs = builder.mRemoteInputs == null
                    ? null : builder.mRemoteInputs.clone();
        }

        public Icon getIcon() {
            return mIcon;
        }

        public CharSequence getTitle() {
            return title;
        }

        public PendingIntent getActionIntent() {
            return actionIntent;
        }

        public Bundle getExtras() {
            return extras;
        }

        public boolean getAllowGeneratedReplies() {
            return mAllowGeneratedReplies;
        }

        public boolean getShowsUserInterface() {
            return mShowsUserInterface;
        }

        public int getSemanticAction() {
            return mSemanticAction;
        }

        public RemoteInput[] getRemoteInputs() {
            return mRemoteInputs == null ? null : mRemoteInputs.clone();
        }

        public Action clone() {
            return new Builder(this).build();
        }

        @Override
        public int describeContents() {
            return 0;
        }

        @Override
        public void writeToParcel(Parcel out, int flags) {
            out.writeInt(icon);
            out.writeValue(title);
            out.writeParcelable(actionIntent, flags);
            out.writeBundle(extras);
            // mIcon 类型 android.graphics.drawable.Icon 尚未实现 Parcelable，写 null 占位。
            out.writeInt(0);
            out.writeInt(mAllowGeneratedReplies ? 1 : 0);
            out.writeInt(mShowsUserInterface ? 1 : 0);
            out.writeInt(mSemanticAction);
            out.writeTypedArray(mRemoteInputs, flags);
        }

        public static final Parcelable.Creator<Action> CREATOR =
                new Parcelable.Creator<Action>() {
                    @Override
                    public Action createFromParcel(Parcel source) {
                        Action a = new Action();
                        ClassLoader loader = Action.class.getClassLoader();
                        a.icon = source.readInt();
                        a.title = (CharSequence) source.readValue(loader);
                        a.actionIntent = source.readParcelable(loader);
                        a.extras = source.readBundle(loader);
                        source.readInt(); // mIcon 占位
                        a.mIcon = null;
                        a.mAllowGeneratedReplies = source.readInt() != 0;
                        a.mShowsUserInterface = source.readInt() != 0;
                        a.mSemanticAction = source.readInt();
                        a.mRemoteInputs = source.createTypedArray(RemoteInput.CREATOR);
                        return a;
                    }

                    @Override
                    public Action[] newArray(int size) {
                        return new Action[size];
                    }
                };

        public static final class Builder {
            private int mIconResId;
            private Icon mIcon;
            private CharSequence mTitle;
            private PendingIntent mIntent;
            private Bundle mExtras;
            private boolean mAllowGeneratedReplies;
            private boolean mShowsUserInterface = true;
            private int mSemanticAction;
            private RemoteInput[] mRemoteInputs;

            public Builder(int icon, CharSequence title,
                           PendingIntent intent) {
                mIconResId = icon;
                mTitle = title;
                mIntent = intent;
            }

            public Builder(Icon icon, CharSequence title,
                           PendingIntent intent) {
                mIcon = icon;
                mTitle = title;
                mIntent = intent;
            }

            public Builder(Action action) {
                if (action == null) return;
                mIconResId = action.icon;
                mIcon = action.mIcon;
                mTitle = action.title;
                mIntent = action.actionIntent;
                mExtras = action.extras;
                mAllowGeneratedReplies = action.mAllowGeneratedReplies;
                mShowsUserInterface = action.mShowsUserInterface;
                mSemanticAction = action.mSemanticAction;
                mRemoteInputs = action.getRemoteInputs();
            }

            public Builder addExtras(Bundle extras) {
                if (extras != null) {
                    if (mExtras == null) mExtras = new Bundle();
                    mExtras.putAll(extras);
                }
                return this;
            }

            public Bundle getExtras() {
                if (mExtras == null) mExtras = new Bundle();
                return mExtras;
            }

            public Builder addRemoteInput(RemoteInput remoteInput) {
                if (remoteInput == null) {
                    throw new IllegalArgumentException("remoteInput is null");
                }
                int count = mRemoteInputs == null ? 0 : mRemoteInputs.length;
                RemoteInput[] expanded = new RemoteInput[count + 1];
                if (count > 0) {
                    System.arraycopy(mRemoteInputs, 0, expanded, 0, count);
                }
                expanded[count] = remoteInput;
                mRemoteInputs = expanded;
                return this;
            }

            public Builder setAllowGeneratedReplies(boolean allow) {
                mAllowGeneratedReplies = allow;
                return this;
            }

            public Builder setShowsUserInterface(boolean shows) {
                mShowsUserInterface = shows;
                return this;
            }

            public Builder setSemanticAction(int semanticAction) {
                mSemanticAction = semanticAction;
                return this;
            }

            public Action build() {
                return new Action(this);
            }
        }
    }

    /** 气泡元数据（AOSP Notification.BubbleMetadata；骨架）。 */
    public static class BubbleMetadata implements Parcelable {

        public BubbleMetadata() {
        }

        @Override
        public int describeContents() {
            return 0;
        }

        @Override
        public void writeToParcel(Parcel out, int flags) {
            // BubbleMetadata 当前无状态字段，无需写出数据。
        }

        public static final Parcelable.Creator<BubbleMetadata> CREATOR =
                new Parcelable.Creator<BubbleMetadata>() {
                    @Override
                    public BubbleMetadata createFromParcel(Parcel source) {
                        return new BubbleMetadata();
                    }

                    @Override
                    public BubbleMetadata[] newArray(int size) {
                        return new BubbleMetadata[size];
                    }
                };

        /** 气泡构建器（AOSP BubbleMetadata.Builder）。 */
        public static class Builder {
            public Builder() {
            }

            public Builder setIntent(PendingIntent intent) {
                return this;
            }

            public Builder setAutoExpandBubble(boolean expand) {
                return this;
            }

            public Builder setSuppressNotification(boolean suppress) {
                return this;
            }

            public BubbleMetadata build() {
                return new BubbleMetadata();
            }
        }
    }

    /** 大文本样式（AOSP Notification.BigTextStyle）。 */
    public static class BigTextStyle extends Style {
        private CharSequence mBigText;

        public BigTextStyle() {
        }

        public BigTextStyle setBigContentTitle(CharSequence title) {
            this.mBigContentTitle = title;
            return this;
        }

        public BigTextStyle bigText(CharSequence cs) {
            this.mBigText = cs;
            return this;
        }

        public BigTextStyle setSummaryText(CharSequence cs) {
            this.mSummaryText = cs;
            return this;
        }
    }

    /** 大图样式（AOSP Notification.BigPictureStyle）。 */
    public static class BigPictureStyle extends Style {
        private Icon mPicture;

        public BigPictureStyle() {
        }

        public BigPictureStyle setBigContentTitle(CharSequence title) {
            this.mBigContentTitle = title;
            return this;
        }

        public BigPictureStyle bigPicture(Icon b) {
            this.mPicture = b;
            return this;
        }

        public BigPictureStyle setSummaryText(CharSequence cs) {
            this.mSummaryText = cs;
            return this;
        }
    }

    /** 收件箱样式（AOSP Notification.InboxStyle）。 */
    public static class InboxStyle extends Style {
        private final java.util.ArrayList<CharSequence> mLines = new java.util.ArrayList<CharSequence>();

        public InboxStyle() {
        }

        public InboxStyle setBigContentTitle(CharSequence title) {
            this.mBigContentTitle = title;
            return this;
        }

        public InboxStyle addLine(CharSequence cs) {
            this.mLines.add(cs);
            return this;
        }

        public InboxStyle setSummaryText(CharSequence cs) {
            this.mSummaryText = cs;
            return this;
        }
    }

    /** 样式基（AOSP Notification.Style）。 */
    public abstract static class Style {
        CharSequence mBigContentTitle;
        CharSequence mSummaryText;
        Builder mBuilder;

        public Style() {
        }

        public void setBuilder(Builder builder) {
            this.mBuilder = builder;
        }

        public Notification build() {
            return this.mBuilder != null ? this.mBuilder.build() : new Notification();
        }

        void applyTo(Notification notification) {}
    }

    /** Conversation style with ordered person-tagged messages. */
    public static class MessagingStyle extends Style {
        private final Person mUser;
        private final java.util.ArrayList<Message> mMessages =
                new java.util.ArrayList<Message>();
        private CharSequence mConversationTitle;
        private boolean mGroupConversation;

        public MessagingStyle(Person user) {
            if (user == null) throw new IllegalArgumentException("user is null");
            mUser = user;
        }

        public MessagingStyle(CharSequence userDisplayName) {
            this(new Person.Builder().setName(userDisplayName).build());
        }

        public Person getUser() {
            return mUser;
        }

        public MessagingStyle setConversationTitle(CharSequence title) {
            mConversationTitle = title;
            return this;
        }

        public CharSequence getConversationTitle() {
            return mConversationTitle;
        }

        public MessagingStyle setGroupConversation(boolean group) {
            mGroupConversation = group;
            return this;
        }

        public boolean isGroupConversation() {
            return mGroupConversation;
        }

        public MessagingStyle addMessage(CharSequence text, long timestamp,
                                         Person sender) {
            mMessages.add(new Message(text, timestamp, sender));
            return this;
        }

        public MessagingStyle addMessage(CharSequence text, long timestamp) {
            return addMessage(text, timestamp, null);
        }

        public MessagingStyle addMessage(Message message) {
            if (message == null) throw new IllegalArgumentException("message is null");
            mMessages.add(message);
            return this;
        }

        public java.util.List<Message> getMessages() {
            return new java.util.ArrayList<Message>(mMessages);
        }

        @Override
        void applyTo(Notification notification) {
            notification.contentTitle = mConversationTitle != null
                    ? mConversationTitle : mUser.getName();
            if (!mMessages.isEmpty()) {
                notification.contentText =
                        mMessages.get(mMessages.size() - 1).getText();
            }
        }

        public static final class Message {
            private final CharSequence mText;
            private final long mTimestamp;
            private final Person mSender;
            private final Bundle mExtras;

            public Message(CharSequence text, long timestamp, Person sender) {
                this(text, timestamp, sender, null);
            }

            public Message(CharSequence text, long timestamp, Person sender,
                           Bundle extras) {
                if (text == null) throw new IllegalArgumentException("text is null");
                mText = text;
                mTimestamp = timestamp;
                mSender = sender;
                mExtras = extras;
            }

            public CharSequence getText() {
                return mText;
            }

            public long getTimestamp() {
                return mTimestamp;
            }

            public Person getSenderPerson() {
                return mSender;
            }

            public Bundle getExtras() {
                return mExtras;
            }
        }
    }

    /** 构建器（AOSP Notification.Builder）。 */
    public static class Builder {
        private final Context mContext;
        private final Notification mN = new Notification();
        private final java.util.ArrayList<Action> mActions =
                new java.util.ArrayList<Action>();
        private Style mStyle;
        private int mDefaults;

        public Builder(Context context) {
            this.mContext = context;
        }

        public Builder(Context context, String channelId) {
            this.mContext = context;
            this.mN.channelId = channelId;
        }

        public Builder setWhen(long when) {
            this.mN.when = when;
            return this;
        }

        public Builder setShowWhen(boolean show) {
            return this;
        }

        public Builder setSmallIcon(int icon) {
            this.mN.icon = icon;
            return this;
        }

        public Builder setSmallIcon(Icon icon) {
            return this;
        }

        public Builder setSmallIcon(int icon, int level) {
            this.mN.icon = icon;
            this.mN.iconLevel = level;
            return this;
        }

        public Builder setContentTitle(CharSequence title) {
            this.mN.contentTitle = title;
            return this;
        }

        public Builder setContentText(CharSequence text) {
            this.mN.contentText = text;
            return this;
        }

        public Builder setSubText(CharSequence text) {
            this.mN.subText = text;
            return this;
        }

        public Builder setUsesChronometer(boolean b) {
            this.mN.usesChronometer = b;
            return this;
        }

        public Builder setContentInfo(CharSequence info) {
            this.mN.contentInfo = info;
            return this;
        }

        public Builder setTicker(CharSequence tickerText) {
            this.mN.tickerText = tickerText;
            return this;
        }

        public Builder setContentIntent(PendingIntent intent) {
            this.mN.contentIntent = intent;
            return this;
        }

        public Builder setDeleteIntent(PendingIntent intent) {
            this.mN.deleteIntent = intent;
            return this;
        }

        public Builder setFullScreenIntent(PendingIntent intent, boolean highPriority) {
            this.mN.fullScreenIntent = intent;
            return this;
        }

        public Builder setAutoCancel(boolean autoCancel) {
            if (autoCancel) this.mN.flags |= FLAG_AUTO_CANCEL;
            return this;
        }

        public Builder setOngoing(boolean ongoing) {
            if (ongoing) this.mN.flags |= FLAG_ONGOING_EVENT;
            return this;
        }

        public Builder setOnlyAlertOnce(boolean onlyAlertOnce) {
            return this;
        }

        public Builder setLights(int argb, int onMs, int offMs) {
            this.mN.ledARGB = argb;
            this.mN.ledOnMS = onMs;
            this.mN.ledOffMS = offMs;
            return this;
        }

        public Builder setVibrate(long[] pattern) {
            this.mN.vibrate = pattern;
            return this;
        }

        public Builder setDefaults(int defaults) {
            this.mDefaults = defaults;
            this.mN.defaults = defaults;
            return this;
        }

        public Builder setPriority(int pri) {
            this.mN.priority = pri;
            return this;
        }

        public Builder setColor(int argb) {
            this.mN.color = argb;
            return this;
        }

        public Builder setVisibility(int visibility) {
            this.mN.visibility = visibility;
            return this;
        }

        public Builder setNumber(int number) {
            this.mN.number = number;
            return this;
        }

        public Builder setExtras(Bundle extras) {
            this.mN.extras = extras;
            return this;
        }

        public Bundle getExtras() {
            return this.mN.extras;
        }

        public Builder addAction(int icon, CharSequence title, PendingIntent intent) {
            return addAction(new Action(icon, title, intent));
        }

        public Builder addAction(Notification.Action action) {
            if (action != null) mActions.add(action);
            return this;
        }

        public Builder setStyle(Style style) {
            if (style != null) style.setBuilder(this);
            mStyle = style;
            return this;
        }

        public Builder setContent(RemoteViews contentView) {
            this.mN.contentView = contentView;
            return this;
        }

        public Builder setTicker(CharSequence tickerText, RemoteViews tickerView) {
            this.mN.tickerText = tickerText;
            if (tickerView != null) this.mN.contentView = tickerView;
            return this;
        }

        public Builder setLargeIcon(Bitmap icon) {
            return this;
        }

        public Builder setLargeIcon(Icon icon) {
            return this;
        }

        public Builder setProgress(int max, int progress, boolean indeterminate) {
            return this;
        }

        public Builder setLocalOnly(boolean localOnly) {
            return this;
        }

        public Builder setGroup(String groupKey) {
            if (this.mN.extras == null) this.mN.extras = new Bundle();
            this.mN.extras.putString("android.group", groupKey);
            return this;
        }

        public Builder setGroupSummary(boolean isGroupSummary) {
            if (this.mN.extras == null) this.mN.extras = new Bundle();
            this.mN.extras.putBoolean("android.groupSummary", isGroupSummary);
            return this;
        }

        public Builder setSortKey(String sortKey) {
            return this;
        }

        public Builder setCategory(String category) {
            if (this.mN.extras == null) this.mN.extras = new Bundle();
            this.mN.extras.putString("android.category", category);
            return this;
        }

        public Builder setPublicVersion(Notification n) {
            return this;
        }

        public Builder setSound(Uri sound) {
            this.mN.sound = sound;
            return this;
        }

        public Builder setSound(Uri sound, AudioAttributes audioAttributes) {
            this.mN.sound = sound;
            return this;
        }

        public Builder setColorized(boolean colorize) {
            this.mN.colorized = colorize;
            return this;
        }

        public Builder setGroupAlertBehavior(int groupAlertBehavior) {
            return this;
        }

        public Builder setBadgeIconType(int icon) {
            return this;
        }

        public Builder setSettingsText(CharSequence text) {
            return this;
        }

        public Builder setShortcutId(String shortcutId) {
            return this;
        }

        public Builder setTimeoutAfter(long durationMs) {
            return this;
        }

        public Builder setRemoteInputHistory(CharSequence[] text) {
            this.mN.remoteInputHistory = text;
            return this;
        }

        public Builder setBubbleMetadata(BubbleMetadata metadata) {
            return this;
        }

        public Builder setLocusId(LocusId locusId) {
            return this;
        }

        public Builder setAllowSystemGeneratedContextualActions(boolean allowed) {
            return this;
        }

        public Builder addPerson(String uri) {
            return this;
        }

        public Builder setCustomContentView(RemoteViews contentView) {
            this.mN.contentView = contentView;
            return this;
        }

        public Builder setCustomBigContentView(RemoteViews contentView) {
            this.mN.bigContentView = contentView;
            return this;
        }

        public Builder setCustomHeadsUpContentView(RemoteViews contentView) {
            this.mN.headsUpContentView = contentView;
            return this;
        }

        public Builder setChannelId(String channelId) {
            this.mN.channelId = channelId;
            return this;
        }

        public Notification build() {
            mN.actions = mActions.isEmpty()
                    ? null : mActions.toArray(new Action[mActions.size()]);
            if (mStyle != null) mStyle.applyTo(mN);
            return this.mN;
        }

        public Notification getNotification() {
            return build();
        }
    }

    public class DecoratedCustomViewStyle extends android.app.Notification.Style {


        public DecoratedCustomViewStyle() {
        }
    }

    public class DecoratedMediaCustomViewStyle extends android.app.Notification.MediaStyle {


        public DecoratedMediaCustomViewStyle() {
        }
    }

    public interface Extender {


        default android.app.Notification.Builder extend(android.app.Notification.Builder a0) {
            return null;
        }
    }

    public class MediaStyle extends android.app.Notification.Style {


        public MediaStyle() {
        }

        public MediaStyle(android.app.Notification.Builder a0) {
        }

        public android.app.Notification.MediaStyle setShowActionsInCompactView(int[] a0) {
            return null;
        }

        public android.app.Notification.MediaStyle setMediaSession(android.media.session.MediaSession.Token a0) {
            return null;
        }

        public android.app.Notification.MediaStyle setRemotePlaybackInfo(java.lang.CharSequence a0, int a1, android.app.PendingIntent a2) {
            return null;
        }
    }
}
