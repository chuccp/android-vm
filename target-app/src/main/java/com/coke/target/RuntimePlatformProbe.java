package com.coke.target;

import android.content.Context;
import android.content.Intent;
import android.app.Notification;
import android.app.Person;
import android.app.RemoteInput;
import android.transition.Transition;
import android.transition.TransitionSet;
import android.transition.TransitionValues;
import android.view.View;
import android.os.Bundle;
import android.os.Build;
import android.media.MediaDescription;
import android.media.MediaMetadata;
import android.media.Rating;
import android.media.session.MediaController;
import android.media.session.MediaSession;
import android.media.session.PlaybackState;
import android.util.LruCache;
import android.util.Xml;

import org.xmlpull.v1.XmlPullParser;
import org.xmlpull.v1.XmlSerializer;

import java.lang.reflect.Method;
import java.io.StringReader;
import java.io.StringWriter;

final class RuntimePlatformProbe {
    private RuntimePlatformProbe() {}

    private static final class ProbeTransition extends Transition {
        @Override
        public void captureStartValues(
                TransitionValues transitionValues) {}

        @Override
        public void captureEndValues(
                TransitionValues transitionValues) {}
    }

    static void run(Context context) {
        RuntimeCompletionProbe.check("platform.system_properties", () -> {
            Class<?> type = Class.forName("android.os.SystemProperties");
            Method get = type.getMethod("get", String.class);
            Method getWithDefault = type.getMethod("get", String.class, String.class);
            Method getInt = type.getMethod("getInt", String.class, int.class);
            Method getBoolean = type.getMethod("getBoolean", String.class, boolean.class);

            String sdk = (String) get.invoke(null, "ro.build.version.sdk");
            if (!Integer.toString(Build.VERSION.SDK_INT).equals(sdk)) {
                throw new AssertionError("SDK property=" + sdk);
            }
            if (!Integer.valueOf(Build.VERSION.SDK_INT).equals(getInt.invoke(
                    null, "ro.build.version.sdk", -1))) {
                throw new AssertionError("integer system property");
            }
            String fallback = (String) getWithDefault.invoke(
                    null, "nestvm.missing.system.property", "fallback");
            if (!"fallback".equals(fallback)) {
                throw new AssertionError("default system property");
            }
            if (!Boolean.TRUE.equals(getBoolean.invoke(
                    null, "nestvm.missing.system.property", true))) {
                throw new AssertionError("boolean system property default");
            }
        });
        RuntimeCompletionProbe.check("platform.lru_cache", () -> {
            LruCache<String, Integer> cache = new LruCache<>(2);
            cache.put("a", 1);
            cache.put("b", 2);
            if (!Integer.valueOf(1).equals(cache.get("a"))) {
                throw new AssertionError("LRU get");
            }
            cache.put("c", 3);
            if (cache.get("b") != null || cache.size() != 2 ||
                    !Integer.valueOf(1).equals(cache.get("a")) ||
                    !Integer.valueOf(3).equals(cache.get("c"))) {
                throw new AssertionError("LRU eviction order");
            }
            if (cache.evictionCount() != 1) {
                throw new AssertionError("LRU eviction count");
            }
            cache.resize(1);
            if (cache.size() != 1 || cache.snapshot().size() != 1) {
                throw new AssertionError("LRU resize");
            }
            cache.evictAll();
            if (cache.size() != 0 || !cache.snapshot().isEmpty()) {
                throw new AssertionError("LRU evictAll");
            }
        });
        RuntimeCompletionProbe.check("platform.java8_completion_marker", () -> {
            Class<?> marker = Class.forName(
                    "java8.util.concurrent.CompletableFuture$AsynchronousCompletionTask");
            if (!marker.isInterface()) {
                throw new AssertionError("asynchronous completion marker is not an interface");
            }
        });
        RuntimeCompletionProbe.check("platform.media_metadata", () -> {
            PlaybackState state = new PlaybackState.Builder()
                    .setState(PlaybackState.STATE_PLAYING, 1200L, 1.25f, 99L)
                    .setBufferedPosition(2400L)
                    .setActions(PlaybackState.ACTION_PLAY
                            | PlaybackState.ACTION_PAUSE
                            | PlaybackState.ACTION_SEEK_TO)
                    .addCustomAction("favorite", "Favorite", 7)
                    .build();
            PlaybackState copy = new PlaybackState.Builder(state).build();
            if (copy.getState() != PlaybackState.STATE_PLAYING ||
                    copy.getPosition() != 1200L ||
                    copy.getBufferedPosition() != 2400L ||
                    copy.getPlaybackSpeed() != 1.25f ||
                    copy.getLastPositionUpdateTime() != 99L ||
                    copy.getCustomActions().size() != 1 ||
                    !"favorite".equals(
                            copy.getCustomActions().get(0).getAction())) {
                throw new AssertionError("playback state");
            }

            MediaDescription description = new MediaDescription.Builder()
                    .setTitle("Track")
                    .setSubtitle("Artist")
                    .setDescription("Album")
                    .build();
            MediaDescription descriptionCopy = new MediaDescription.Builder()
                    .setTitle(description.getTitle())
                    .setSubtitle(description.getSubtitle())
                    .setDescription(description.getDescription())
                    .build();
            if (!"Track".equals(descriptionCopy.getTitle().toString()) ||
                    !"Artist".equals(descriptionCopy.getSubtitle().toString()) ||
                    !"Album".equals(descriptionCopy.getDescription().toString())) {
                throw new AssertionError("media description");
            }

            Rating stars = Rating.newStarRating(Rating.RATING_5_STARS, 4.0f);
            if (!stars.isRated() || stars.getStarRating() != 4.0f ||
                    stars.getRatingStyle() != Rating.RATING_5_STARS ||
                    !Rating.newHeartRating(true).hasHeart() ||
                    !Rating.newThumbRating(true).isThumbUp() ||
                    Rating.newPercentageRating(62.5f).getPercentRating() != 62.5f) {
                throw new AssertionError("rating");
            }
        });
        RuntimeCompletionProbe.check("platform.media_session", () -> {
            int[] transport = new int[4];
            int[] notifications = new int[2];
            MediaSession session = new MediaSession(context, "runtime-probe");
            session.setCallback(new MediaSession.Callback() {
                @Override
                public void onPlay() {
                    transport[0]++;
                }

                @Override
                public void onPause() {
                    transport[1]++;
                }

                @Override
                public void onSeekTo(long position) {
                    transport[2] = (int) position;
                }

                @Override
                public void onCustomAction(String action,
                                           android.os.Bundle extras) {
                    if ("probe".equals(action)) transport[3]++;
                }
            });
            MediaController controller =
                    new MediaController(context, session.getSessionToken());
            controller.registerCallback(new MediaController.Callback() {
                @Override
                public void onPlaybackStateChanged(PlaybackState state) {
                    notifications[0]++;
                }

                @Override
                public void onMetadataChanged(MediaMetadata metadata) {
                    notifications[1]++;
                }
            });
            session.setActive(true);
            MediaMetadata metadata = new MediaMetadata.Builder()
                    .putText(MediaMetadata.METADATA_KEY_TITLE, "Runtime Track")
                    .putText(MediaMetadata.METADATA_KEY_ARTIST, "VM")
                    .putLong(MediaMetadata.METADATA_KEY_DURATION, 5000L)
                    .build();
            session.setMetadata(metadata);
            PlaybackState playing = new PlaybackState.Builder()
                    .setState(PlaybackState.STATE_PLAYING, 0L, 1.0f, 1L)
                    .setActions(PlaybackState.ACTION_PLAY
                            | PlaybackState.ACTION_PAUSE
                            | PlaybackState.ACTION_SEEK_TO)
                    .build();
            session.setPlaybackState(playing);
            controller.getTransportControls().play();
            controller.getTransportControls().pause();
            controller.getTransportControls().seekTo(2400L);
            controller.getTransportControls().sendCustomAction(
                    "probe", null);
            if (!session.isActive() ||
                    controller.getPlaybackState() != playing ||
                    controller.getMetadata() != metadata ||
                    !"Runtime Track".equals(controller.getMetadata().getString(
                            MediaMetadata.METADATA_KEY_TITLE)) ||
                    controller.getMetadata().getLong(
                            MediaMetadata.METADATA_KEY_DURATION) != 5000L ||
                    transport[0] != 1 || transport[1] != 1 ||
                    transport[2] != 2400 || transport[3] != 1 ||
                    notifications[0] != 1 || notifications[1] != 1) {
                throw new AssertionError("media session/controller state");
            }
            session.release();
        });
        RuntimeCompletionProbe.check("platform.notification_actions", () -> {
            RemoteInput input = new RemoteInput.Builder("reply")
                    .setLabel("Reply")
                    .setChoices(new CharSequence[]{"Yes", "No"})
                    .setAllowFreeFormInput(true)
                    .setAllowDataType("text/plain", true)
                    .build();
            Intent resultIntent = new Intent();
            Bundle results = new Bundle();
            results.putCharSequence("reply", "Yes");
            RemoteInput.addResultsToIntent(new RemoteInput[]{input},
                    resultIntent, results);
            RemoteInput.setResultsSource(
                    resultIntent, RemoteInput.SOURCE_CHOICE);
            Bundle restored = RemoteInput.getResultsFromIntent(resultIntent);
            if (restored == null || !"Yes".equals(
                    restored.getCharSequence("reply").toString()) ||
                    RemoteInput.getResultsSource(resultIntent) !=
                            RemoteInput.SOURCE_CHOICE) {
                throw new AssertionError("remote input results");
            }

            Person sender = new Person.Builder()
                    .setName("Alice")
                    .setKey("alice")
                    .setImportant(true)
                    .build();
            Person user = new Person.Builder()
                    .setName("Me")
                    .setKey("me")
                    .build();
            Notification.Action action = new Notification.Action.Builder(
                    android.graphics.drawable.Icon.createWithContentUri(
                            "content://probe/icon"),
                    "Reply", null)
                    .addRemoteInput(input)
                    .setAllowGeneratedReplies(true)
                    .build();
            Notification.MessagingStyle style =
                    new Notification.MessagingStyle(user)
                            .setConversationTitle("Conversation")
                            .setGroupConversation(true)
                            .addMessage("Hello", 1L, sender)
                            .addMessage("Latest", 2L, sender);
            Notification notification = new Notification.Builder(
                    context, "messages")
                    .setStyle(style)
                    .addAction(action)
                    .build();
            String appliedTitle;
            String appliedText;
            try {
                java.lang.reflect.Field titleField =
                        Notification.class.getDeclaredField("contentTitle");
                java.lang.reflect.Field textField =
                        Notification.class.getDeclaredField("contentText");
                titleField.setAccessible(true);
                textField.setAccessible(true);
                appliedTitle = titleField.get(notification).toString();
                appliedText = textField.get(notification).toString();
            } catch (ReflectiveOperationException error) {
                throw new AssertionError("notification content fields", error);
            }
            if (notification.actions == null ||
                    notification.actions.length != 1 ||
                    notification.actions[0].getRemoteInputs() == null ||
                    notification.actions[0].getRemoteInputs().length != 1 ||
                    !notification.actions[0].getAllowGeneratedReplies() ||
                    !"Conversation".equals(appliedTitle) ||
                    !"Latest".equals(appliedText) ||
                    !style.isGroupConversation() ||
                    style.getMessages().size() != 2 ||
                    !"Alice".equals(style.getMessages().get(1)
                            .getSenderPerson().getName().toString())) {
                throw new AssertionError("notification action/messaging style");
            }
        });
        RuntimeCompletionProbe.check("platform.transition_model", () -> {
            ProbeTransition first = new ProbeTransition();
            first.addTarget(7)
                    .addTarget("hero")
                    .addTarget(View.class)
                    .setDuration(220L)
                    .setStartDelay(30L);
            first.excludeTarget(9, true);
            int[] listenerEvents = new int[2];
            first.addListener(new Transition.TransitionListener() {
                @Override
                public void onTransitionStart(Transition transition) {
                    listenerEvents[0]++;
                }

                @Override
                public void onTransitionEnd(Transition transition) {
                    listenerEvents[1]++;
                }

                @Override
                public void onTransitionCancel(Transition transition) {}

                @Override
                public void onTransitionPause(Transition transition) {}

                @Override
                public void onTransitionResume(Transition transition) {}
            });
            int targetCount;
            int excludedCount;
            try {
                java.lang.reflect.Method start = Transition.class
                        .getDeclaredMethod("notifyListenersStart");
                java.lang.reflect.Method end = Transition.class
                        .getDeclaredMethod("notifyListenersEnd");
                start.setAccessible(true);
                end.setAccessible(true);
                start.invoke(first);
                end.invoke(first);
                targetCount = reflectListSize(first, "mTargetIds")
                        + reflectListSize(first, "mTargetNames")
                        + reflectListSize(first, "mTargetTypes")
                        + reflectListSize(first, "mTargets");
                excludedCount = reflectListSize(first, "mExcludedTargetIds")
                        + reflectListSize(first, "mExcludedTargetNames")
                        + reflectListSize(first, "mExcludedTargetTypes")
                        + reflectListSize(first, "mExcludedTargets");
            } catch (ReflectiveOperationException error) {
                throw new AssertionError("transition internals", error);
            }

            ProbeTransition second = new ProbeTransition();
            TransitionSet set = new TransitionSet()
                    .addTransition(first)
                    .addTransition(second)
                    .setOrdering(TransitionSet.ORDERING_SEQUENTIAL)
                    .setDuration(500L)
                    .addTarget("scene");
            if (targetCount != 3 || excludedCount != 1 ||
                    first.getDuration() != 220L ||
                    first.getStartDelay() != 30L ||
                    listenerEvents[0] != 1 || listenerEvents[1] != 1 ||
                    set.getTransitionCount() != 2 ||
                    set.getTransitionAt(0) != first ||
                    set.getOrdering() != TransitionSet.ORDERING_SEQUENTIAL ||
                    set.getDuration() != 500L) {
                throw new AssertionError("transition model");
            }
        });
        RuntimeCompletionProbe.check("platform.xml_roundtrip", () -> {
            StringWriter output = new StringWriter();
            XmlSerializer serializer = Xml.newSerializer();
            serializer.setOutput(output);
            serializer.startDocument("UTF-8", Boolean.TRUE);
            serializer.startTag(null, "root");
            serializer.attribute(null, "id", "7");
            serializer.text("hello");
            serializer.endTag(null, "root");
            serializer.endDocument();
            serializer.flush();

            XmlPullParser parser = Xml.newPullParser();
            parser.setInput(new StringReader(output.toString()));
            boolean sawRoot = false;
            boolean sawText = false;
            for (int event = parser.getEventType();
                    event != XmlPullParser.END_DOCUMENT;
                    event = parser.next()) {
                if (event == XmlPullParser.START_TAG) {
                    sawRoot = "root".equals(parser.getName())
                            && "7".equals(parser.getAttributeValue(null, "id"));
                } else if (event == XmlPullParser.TEXT) {
                    sawText = "hello".equals(parser.getText());
                }
            }
            if (!sawRoot || !sawText ||
                    Xml.findEncodingByName("utf-8") != Xml.Encoding.UTF_8) {
                throw new AssertionError("XML pull/serializer roundtrip");
            }
        });
    }

    private static int reflectListSize(Object target, String fieldName)
            throws ReflectiveOperationException {
        java.lang.reflect.Field field =
                Transition.class.getDeclaredField(fieldName);
        field.setAccessible(true);
        return ((java.util.List<?>) field.get(target)).size();
    }
}
