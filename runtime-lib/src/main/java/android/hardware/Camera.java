package android.hardware;

/**
 * Guest 侧 android.hardware.Camera（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class Camera {

    public static final java.lang.String ACTION_NEW_PICTURE = "android.hardware.action.NEW_PICTURE";
    public static final java.lang.String ACTION_NEW_VIDEO = "android.hardware.action.NEW_VIDEO";
    public static final int CAMERA_ERROR_EVICTED = 2;
    public static final int CAMERA_ERROR_SERVER_DIED = 100;
    public static final int CAMERA_ERROR_UNKNOWN = 1;

    public Camera() {
    }

    public static int getNumberOfCameras() {
        return 0;
    }

    public static void getCameraInfo(int a0, android.hardware.Camera.CameraInfo a1) {
    }

    public static android.hardware.Camera open(int a0) {
        return null;
    }

    public static android.hardware.Camera open() {
        return null;
    }

    public void finalize() {
    }

    public void release() {
    }

    public void unlock() {
    }

    public void lock() {
    }

    public void reconnect() {
    }

    public void setPreviewDisplay(android.view.SurfaceHolder a0) {
    }

    public void setPreviewTexture(android.graphics.SurfaceTexture a0) {
    }

    public void startPreview() {
    }

    public void stopPreview() {
    }

    public void setPreviewCallback(android.hardware.Camera.PreviewCallback a0) {
    }

    public void setOneShotPreviewCallback(android.hardware.Camera.PreviewCallback a0) {
    }

    public void setPreviewCallbackWithBuffer(android.hardware.Camera.PreviewCallback a0) {
    }

    public void addCallbackBuffer(byte[] a0) {
    }

    public void autoFocus(android.hardware.Camera.AutoFocusCallback a0) {
    }

    public void cancelAutoFocus() {
    }

    public void setAutoFocusMoveCallback(android.hardware.Camera.AutoFocusMoveCallback a0) {
    }

    public void takePicture(android.hardware.Camera.ShutterCallback a0, android.hardware.Camera.PictureCallback a1, android.hardware.Camera.PictureCallback a2) {
    }

    public void takePicture(android.hardware.Camera.ShutterCallback a0, android.hardware.Camera.PictureCallback a1, android.hardware.Camera.PictureCallback a2, android.hardware.Camera.PictureCallback a3) {
    }

    public void startSmoothZoom(int a0) {
    }

    public void stopSmoothZoom() {
    }

    public void setDisplayOrientation(int a0) {
    }

    public boolean enableShutterSound(boolean a0) {
        return false;
    }

    public void setZoomChangeListener(android.hardware.Camera.OnZoomChangeListener a0) {
    }

    public void setFaceDetectionListener(android.hardware.Camera.FaceDetectionListener a0) {
    }

    public void startFaceDetection() {
    }

    public void stopFaceDetection() {
    }

    public void setErrorCallback(android.hardware.Camera.ErrorCallback a0) {
    }

    public void setParameters(android.hardware.Camera.Parameters a0) {
    }

    public android.hardware.Camera.Parameters getParameters() {
        return null;
    }

    public class Area {

        public android.graphics.Rect rect = null;
        public int weight = 0;

        public Area() {
        }

        public Area(android.graphics.Rect a0, int a1) {
        }

        public boolean equals(java.lang.Object a0) {
            return false;
        }
    }

    public interface AutoFocusCallback {

        default void onAutoFocus(boolean a0, android.hardware.Camera a1) {
        }
    }

    public interface AutoFocusMoveCallback {

        default void onAutoFocusMoving(boolean a0, android.hardware.Camera a1) {
        }
    }

    public class CameraInfo {

        public static final int CAMERA_FACING_BACK = 0;
        public static final int CAMERA_FACING_FRONT = 1;
        public boolean canDisableShutterSound = false;
        public int facing = 0;
        public int orientation = 0;

        public CameraInfo() {
        }
    }

    public interface ErrorCallback {

        default void onError(int a0, android.hardware.Camera a1) {
        }
    }

    public class Face {

        public int id = 0;
        public android.graphics.Point leftEye = null;
        public android.graphics.Point mouth = null;
        public android.graphics.Rect rect = null;
        public android.graphics.Point rightEye = null;
        public int score = 0;

        public Face() {
        }
    }

    public interface FaceDetectionListener {

        default void onFaceDetection(android.hardware.Camera.Face[] a0, android.hardware.Camera a1) {
        }
    }

    public interface OnZoomChangeListener {

        default void onZoomChange(int a0, boolean a1, android.hardware.Camera a2) {
        }
    }

    public class Parameters {

        public static final java.lang.String ANTIBANDING_50HZ = "50hz";
        public static final java.lang.String ANTIBANDING_60HZ = "60hz";
        public static final java.lang.String ANTIBANDING_AUTO = "auto";
        public static final java.lang.String ANTIBANDING_OFF = "off";
        public static final java.lang.String EFFECT_AQUA = "aqua";
        public static final java.lang.String EFFECT_BLACKBOARD = "blackboard";
        public static final java.lang.String EFFECT_MONO = "mono";
        public static final java.lang.String EFFECT_NEGATIVE = "negative";
        public static final java.lang.String EFFECT_NONE = "none";
        public static final java.lang.String EFFECT_POSTERIZE = "posterize";
        public static final java.lang.String EFFECT_SEPIA = "sepia";
        public static final java.lang.String EFFECT_SOLARIZE = "solarize";
        public static final java.lang.String EFFECT_WHITEBOARD = "whiteboard";
        public static final java.lang.String FLASH_MODE_AUTO = "auto";
        public static final java.lang.String FLASH_MODE_OFF = "off";
        public static final java.lang.String FLASH_MODE_ON = "on";
        public static final java.lang.String FLASH_MODE_RED_EYE = "red-eye";
        public static final java.lang.String FLASH_MODE_TORCH = "torch";
        public static final int FOCUS_DISTANCE_FAR_INDEX = 2;
        public static final int FOCUS_DISTANCE_NEAR_INDEX = 0;
        public static final int FOCUS_DISTANCE_OPTIMAL_INDEX = 1;
        public static final java.lang.String FOCUS_MODE_AUTO = "auto";
        public static final java.lang.String FOCUS_MODE_CONTINUOUS_PICTURE = "continuous-picture";
        public static final java.lang.String FOCUS_MODE_CONTINUOUS_VIDEO = "continuous-video";
        public static final java.lang.String FOCUS_MODE_EDOF = "edof";
        public static final java.lang.String FOCUS_MODE_FIXED = "fixed";
        public static final java.lang.String FOCUS_MODE_INFINITY = "infinity";
        public static final java.lang.String FOCUS_MODE_MACRO = "macro";
        public static final int PREVIEW_FPS_MAX_INDEX = 1;
        public static final int PREVIEW_FPS_MIN_INDEX = 0;
        public static final java.lang.String SCENE_MODE_ACTION = "action";
        public static final java.lang.String SCENE_MODE_AUTO = "auto";
        public static final java.lang.String SCENE_MODE_BARCODE = "barcode";
        public static final java.lang.String SCENE_MODE_BEACH = "beach";
        public static final java.lang.String SCENE_MODE_CANDLELIGHT = "candlelight";
        public static final java.lang.String SCENE_MODE_FIREWORKS = "fireworks";
        public static final java.lang.String SCENE_MODE_HDR = "hdr";
        public static final java.lang.String SCENE_MODE_LANDSCAPE = "landscape";
        public static final java.lang.String SCENE_MODE_NIGHT = "night";
        public static final java.lang.String SCENE_MODE_NIGHT_PORTRAIT = "night-portrait";
        public static final java.lang.String SCENE_MODE_PARTY = "party";
        public static final java.lang.String SCENE_MODE_PORTRAIT = "portrait";
        public static final java.lang.String SCENE_MODE_SNOW = "snow";
        public static final java.lang.String SCENE_MODE_SPORTS = "sports";
        public static final java.lang.String SCENE_MODE_STEADYPHOTO = "steadyphoto";
        public static final java.lang.String SCENE_MODE_SUNSET = "sunset";
        public static final java.lang.String SCENE_MODE_THEATRE = "theatre";
        public static final java.lang.String WHITE_BALANCE_AUTO = "auto";
        public static final java.lang.String WHITE_BALANCE_CLOUDY_DAYLIGHT = "cloudy-daylight";
        public static final java.lang.String WHITE_BALANCE_DAYLIGHT = "daylight";
        public static final java.lang.String WHITE_BALANCE_FLUORESCENT = "fluorescent";
        public static final java.lang.String WHITE_BALANCE_INCANDESCENT = "incandescent";
        public static final java.lang.String WHITE_BALANCE_SHADE = "shade";
        public static final java.lang.String WHITE_BALANCE_TWILIGHT = "twilight";
        public static final java.lang.String WHITE_BALANCE_WARM_FLUORESCENT = "warm-fluorescent";

        public Parameters() {
        }

        public Parameters(android.hardware.Camera a0) {
        }

        public java.lang.String flatten() {
            return null;
        }

        public void unflatten(java.lang.String a0) {
        }

        public void remove(java.lang.String a0) {
        }

        public void set(java.lang.String a0, java.lang.String a1) {
        }

        public void set(java.lang.String a0, int a1) {
        }

        public java.lang.String get(java.lang.String a0) {
            return null;
        }

        public int getInt(java.lang.String a0) {
            return 0;
        }

        public void setPreviewSize(int a0, int a1) {
        }

        public android.hardware.Camera.Size getPreviewSize() {
            return null;
        }

        public java.util.List getSupportedPreviewSizes() {
            return null;
        }

        public java.util.List getSupportedVideoSizes() {
            return null;
        }

        public android.hardware.Camera.Size getPreferredPreviewSizeForVideo() {
            return null;
        }

        public void setJpegThumbnailSize(int a0, int a1) {
        }

        public android.hardware.Camera.Size getJpegThumbnailSize() {
            return null;
        }

        public java.util.List getSupportedJpegThumbnailSizes() {
            return null;
        }

        public void setJpegThumbnailQuality(int a0) {
        }

        public int getJpegThumbnailQuality() {
            return 0;
        }

        public void setJpegQuality(int a0) {
        }

        public int getJpegQuality() {
            return 0;
        }

        public void setPreviewFrameRate(int a0) {
        }

        public int getPreviewFrameRate() {
            return 0;
        }

        public java.util.List getSupportedPreviewFrameRates() {
            return null;
        }

        public void setPreviewFpsRange(int a0, int a1) {
        }

        public void getPreviewFpsRange(int[] a0) {
        }

        public java.util.List getSupportedPreviewFpsRange() {
            return null;
        }

        public void setPreviewFormat(int a0) {
        }

        public int getPreviewFormat() {
            return 0;
        }

        public java.util.List getSupportedPreviewFormats() {
            return null;
        }

        public void setPictureSize(int a0, int a1) {
        }

        public android.hardware.Camera.Size getPictureSize() {
            return null;
        }

        public java.util.List getSupportedPictureSizes() {
            return null;
        }

        public void setPictureFormat(int a0) {
        }

        public int getPictureFormat() {
            return 0;
        }

        public java.util.List getSupportedPictureFormats() {
            return null;
        }

        public void setRotation(int a0) {
        }

        public void setGpsLatitude(double a0) {
        }

        public void setGpsLongitude(double a0) {
        }

        public void setGpsAltitude(double a0) {
        }

        public void setGpsTimestamp(long a0) {
        }

        public void setGpsProcessingMethod(java.lang.String a0) {
        }

        public void removeGpsData() {
        }

        public java.lang.String getWhiteBalance() {
            return null;
        }

        public void setWhiteBalance(java.lang.String a0) {
        }

        public java.util.List getSupportedWhiteBalance() {
            return null;
        }

        public java.lang.String getColorEffect() {
            return null;
        }

        public void setColorEffect(java.lang.String a0) {
        }

        public java.util.List getSupportedColorEffects() {
            return null;
        }

        public java.lang.String getAntibanding() {
            return null;
        }

        public void setAntibanding(java.lang.String a0) {
        }

        public java.util.List getSupportedAntibanding() {
            return null;
        }

        public java.lang.String getSceneMode() {
            return null;
        }

        public void setSceneMode(java.lang.String a0) {
        }

        public java.util.List getSupportedSceneModes() {
            return null;
        }

        public java.lang.String getFlashMode() {
            return null;
        }

        public void setFlashMode(java.lang.String a0) {
        }

        public java.util.List getSupportedFlashModes() {
            return null;
        }

        public java.lang.String getFocusMode() {
            return null;
        }

        public void setFocusMode(java.lang.String a0) {
        }

        public java.util.List getSupportedFocusModes() {
            return null;
        }

        public float getFocalLength() {
            return 0.0f;
        }

        public float getHorizontalViewAngle() {
            return 0.0f;
        }

        public float getVerticalViewAngle() {
            return 0.0f;
        }

        public int getExposureCompensation() {
            return 0;
        }

        public void setExposureCompensation(int a0) {
        }

        public int getMaxExposureCompensation() {
            return 0;
        }

        public int getMinExposureCompensation() {
            return 0;
        }

        public float getExposureCompensationStep() {
            return 0.0f;
        }

        public void setAutoExposureLock(boolean a0) {
        }

        public boolean getAutoExposureLock() {
            return false;
        }

        public boolean isAutoExposureLockSupported() {
            return false;
        }

        public void setAutoWhiteBalanceLock(boolean a0) {
        }

        public boolean getAutoWhiteBalanceLock() {
            return false;
        }

        public boolean isAutoWhiteBalanceLockSupported() {
            return false;
        }

        public int getZoom() {
            return 0;
        }

        public void setZoom(int a0) {
        }

        public boolean isZoomSupported() {
            return false;
        }

        public int getMaxZoom() {
            return 0;
        }

        public java.util.List getZoomRatios() {
            return null;
        }

        public boolean isSmoothZoomSupported() {
            return false;
        }

        public void getFocusDistances(float[] a0) {
        }

        public int getMaxNumFocusAreas() {
            return 0;
        }

        public java.util.List getFocusAreas() {
            return null;
        }

        public void setFocusAreas(java.util.List a0) {
        }

        public int getMaxNumMeteringAreas() {
            return 0;
        }

        public java.util.List getMeteringAreas() {
            return null;
        }

        public void setMeteringAreas(java.util.List a0) {
        }

        public int getMaxNumDetectedFaces() {
            return 0;
        }

        public void setRecordingHint(boolean a0) {
        }

        public boolean isVideoSnapshotSupported() {
            return false;
        }

        public void setVideoStabilization(boolean a0) {
        }

        public boolean getVideoStabilization() {
            return false;
        }

        public boolean isVideoStabilizationSupported() {
            return false;
        }
    }

    public interface PictureCallback {

        default void onPictureTaken(byte[] a0, android.hardware.Camera a1) {
        }
    }

    public interface PreviewCallback {

        default void onPreviewFrame(byte[] a0, android.hardware.Camera a1) {
        }
    }

    public interface ShutterCallback {

        default void onShutter() {
        }
    }

    public class Size {

        public int height = 0;
        public int width = 0;

        public Size() {
        }

        public Size(android.hardware.Camera a0, int a1, int a2) {
        }

        public boolean equals(java.lang.Object a0) {
            return false;
        }

        public int hashCode() {
            return 0;
        }
    }
}
