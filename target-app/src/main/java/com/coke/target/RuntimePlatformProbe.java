package com.coke.target;

import android.content.Context;
import android.os.Build;
import android.media.MediaDescription;
import android.media.MediaMetadata;
import android.media.Rating;
import android.media.session.MediaController;
import android.media.session.MediaSession;
import android.media.session.PlaybackState;
import android.util.LruCache;

import java.lang.reflect.Method;

final class RuntimePlatformProbe {
    private RuntimePlatformProbe() {}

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
                    null, "dexvm.missing.system.property", "fallback");
            if (!"fallback".equals(fallback)) {
                throw new AssertionError("default system property");
            }
            if (!Boolean.TRUE.equals(getBoolean.invoke(
                    null, "dexvm.missing.system.property", true))) {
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
    }
}
