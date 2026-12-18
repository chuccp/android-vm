package android.hardware.camera2;

/**
 * Guest 侧 android.hardware.camera2.CaptureResult（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class CaptureResult extends android.hardware.camera2.CameraMetadata<android.hardware.camera2.CaptureResult.Key<?>> {

    public static final android.hardware.camera2.CaptureResult.Key BLACK_LEVEL_LOCK = null;
    public static final android.hardware.camera2.CaptureResult.Key COLOR_CORRECTION_ABERRATION_MODE = null;
    public static final android.hardware.camera2.CaptureResult.Key COLOR_CORRECTION_GAINS = null;
    public static final android.hardware.camera2.CaptureResult.Key COLOR_CORRECTION_MODE = null;
    public static final android.hardware.camera2.CaptureResult.Key COLOR_CORRECTION_TRANSFORM = null;
    public static final android.hardware.camera2.CaptureResult.Key CONTROL_AE_ANTIBANDING_MODE = null;
    public static final android.hardware.camera2.CaptureResult.Key CONTROL_AE_EXPOSURE_COMPENSATION = null;
    public static final android.hardware.camera2.CaptureResult.Key CONTROL_AE_LOCK = null;
    public static final android.hardware.camera2.CaptureResult.Key CONTROL_AE_MODE = null;
    public static final android.hardware.camera2.CaptureResult.Key CONTROL_AE_PRECAPTURE_TRIGGER = null;
    public static final android.hardware.camera2.CaptureResult.Key CONTROL_AE_REGIONS = null;
    public static final android.hardware.camera2.CaptureResult.Key CONTROL_AE_STATE = null;
    public static final android.hardware.camera2.CaptureResult.Key CONTROL_AE_TARGET_FPS_RANGE = null;
    public static final android.hardware.camera2.CaptureResult.Key CONTROL_AF_MODE = null;
    public static final android.hardware.camera2.CaptureResult.Key CONTROL_AF_REGIONS = null;
    public static final android.hardware.camera2.CaptureResult.Key CONTROL_AF_SCENE_CHANGE = null;
    public static final android.hardware.camera2.CaptureResult.Key CONTROL_AF_STATE = null;
    public static final android.hardware.camera2.CaptureResult.Key CONTROL_AF_TRIGGER = null;
    public static final android.hardware.camera2.CaptureResult.Key CONTROL_AUTOFRAMING = null;
    public static final android.hardware.camera2.CaptureResult.Key CONTROL_AUTOFRAMING_STATE = null;
    public static final android.hardware.camera2.CaptureResult.Key CONTROL_AWB_LOCK = null;
    public static final android.hardware.camera2.CaptureResult.Key CONTROL_AWB_MODE = null;
    public static final android.hardware.camera2.CaptureResult.Key CONTROL_AWB_REGIONS = null;
    public static final android.hardware.camera2.CaptureResult.Key CONTROL_AWB_STATE = null;
    public static final android.hardware.camera2.CaptureResult.Key CONTROL_CAPTURE_INTENT = null;
    public static final android.hardware.camera2.CaptureResult.Key CONTROL_EFFECT_MODE = null;
    public static final android.hardware.camera2.CaptureResult.Key CONTROL_ENABLE_ZSL = null;
    public static final android.hardware.camera2.CaptureResult.Key CONTROL_EXTENDED_SCENE_MODE = null;
    public static final android.hardware.camera2.CaptureResult.Key CONTROL_LOW_LIGHT_BOOST_STATE = null;
    public static final android.hardware.camera2.CaptureResult.Key CONTROL_MODE = null;
    public static final android.hardware.camera2.CaptureResult.Key CONTROL_POST_RAW_SENSITIVITY_BOOST = null;
    public static final android.hardware.camera2.CaptureResult.Key CONTROL_SCENE_MODE = null;
    public static final android.hardware.camera2.CaptureResult.Key CONTROL_SETTINGS_OVERRIDE = null;
    public static final android.hardware.camera2.CaptureResult.Key CONTROL_VIDEO_STABILIZATION_MODE = null;
    public static final android.hardware.camera2.CaptureResult.Key CONTROL_ZOOM_RATIO = null;
    public static final android.hardware.camera2.CaptureResult.Key DISTORTION_CORRECTION_MODE = null;
    public static final android.hardware.camera2.CaptureResult.Key EDGE_MODE = null;
    public static final android.hardware.camera2.CaptureResult.Key EXTENSION_CURRENT_TYPE = null;
    public static final android.hardware.camera2.CaptureResult.Key EXTENSION_STRENGTH = null;
    public static final android.hardware.camera2.CaptureResult.Key FLASH_MODE = null;
    public static final android.hardware.camera2.CaptureResult.Key FLASH_STATE = null;
    public static final android.hardware.camera2.CaptureResult.Key FLASH_STRENGTH_LEVEL = null;
    public static final android.hardware.camera2.CaptureResult.Key HOT_PIXEL_MODE = null;
    public static final android.hardware.camera2.CaptureResult.Key JPEG_GPS_LOCATION = null;
    public static final android.hardware.camera2.CaptureResult.Key JPEG_ORIENTATION = null;
    public static final android.hardware.camera2.CaptureResult.Key JPEG_QUALITY = null;
    public static final android.hardware.camera2.CaptureResult.Key JPEG_THUMBNAIL_QUALITY = null;
    public static final android.hardware.camera2.CaptureResult.Key JPEG_THUMBNAIL_SIZE = null;
    public static final android.hardware.camera2.CaptureResult.Key LENS_APERTURE = null;
    public static final android.hardware.camera2.CaptureResult.Key LENS_DISTORTION = null;
    public static final android.hardware.camera2.CaptureResult.Key LENS_FILTER_DENSITY = null;
    public static final android.hardware.camera2.CaptureResult.Key LENS_FOCAL_LENGTH = null;
    public static final android.hardware.camera2.CaptureResult.Key LENS_FOCUS_DISTANCE = null;
    public static final android.hardware.camera2.CaptureResult.Key LENS_FOCUS_RANGE = null;
    public static final android.hardware.camera2.CaptureResult.Key LENS_INTRINSIC_CALIBRATION = null;
    public static final android.hardware.camera2.CaptureResult.Key LENS_OPTICAL_STABILIZATION_MODE = null;
    public static final android.hardware.camera2.CaptureResult.Key LENS_POSE_ROTATION = null;
    public static final android.hardware.camera2.CaptureResult.Key LENS_POSE_TRANSLATION = null;
    public static final android.hardware.camera2.CaptureResult.Key LENS_RADIAL_DISTORTION = null;
    public static final android.hardware.camera2.CaptureResult.Key LENS_STATE = null;
    public static final android.hardware.camera2.CaptureResult.Key LOGICAL_MULTI_CAMERA_ACTIVE_PHYSICAL_ID = null;
    public static final android.hardware.camera2.CaptureResult.Key LOGICAL_MULTI_CAMERA_ACTIVE_PHYSICAL_SENSOR_CROP_REGION = null;
    public static final android.hardware.camera2.CaptureResult.Key NOISE_REDUCTION_MODE = null;
    public static final android.hardware.camera2.CaptureResult.Key REPROCESS_EFFECTIVE_EXPOSURE_FACTOR = null;
    public static final android.hardware.camera2.CaptureResult.Key REQUEST_PIPELINE_DEPTH = null;
    public static final android.hardware.camera2.CaptureResult.Key SCALER_CROP_REGION = null;
    public static final android.hardware.camera2.CaptureResult.Key SCALER_RAW_CROP_REGION = null;
    public static final android.hardware.camera2.CaptureResult.Key SCALER_ROTATE_AND_CROP = null;
    public static final android.hardware.camera2.CaptureResult.Key SENSOR_DYNAMIC_BLACK_LEVEL = null;
    public static final android.hardware.camera2.CaptureResult.Key SENSOR_DYNAMIC_WHITE_LEVEL = null;
    public static final android.hardware.camera2.CaptureResult.Key SENSOR_EXPOSURE_TIME = null;
    public static final android.hardware.camera2.CaptureResult.Key SENSOR_FRAME_DURATION = null;
    public static final android.hardware.camera2.CaptureResult.Key SENSOR_GREEN_SPLIT = null;
    public static final android.hardware.camera2.CaptureResult.Key SENSOR_NEUTRAL_COLOR_POINT = null;
    public static final android.hardware.camera2.CaptureResult.Key SENSOR_NOISE_PROFILE = null;
    public static final android.hardware.camera2.CaptureResult.Key SENSOR_PIXEL_MODE = null;
    public static final android.hardware.camera2.CaptureResult.Key SENSOR_RAW_BINNING_FACTOR_USED = null;
    public static final android.hardware.camera2.CaptureResult.Key SENSOR_ROLLING_SHUTTER_SKEW = null;
    public static final android.hardware.camera2.CaptureResult.Key SENSOR_SENSITIVITY = null;
    public static final android.hardware.camera2.CaptureResult.Key SENSOR_TEST_PATTERN_DATA = null;
    public static final android.hardware.camera2.CaptureResult.Key SENSOR_TEST_PATTERN_MODE = null;
    public static final android.hardware.camera2.CaptureResult.Key SENSOR_TIMESTAMP = null;
    public static final android.hardware.camera2.CaptureResult.Key SHADING_MODE = null;
    public static final android.hardware.camera2.CaptureResult.Key STATISTICS_FACES = null;
    public static final android.hardware.camera2.CaptureResult.Key STATISTICS_FACE_DETECT_MODE = null;
    public static final android.hardware.camera2.CaptureResult.Key STATISTICS_HOT_PIXEL_MAP = null;
    public static final android.hardware.camera2.CaptureResult.Key STATISTICS_HOT_PIXEL_MAP_MODE = null;
    public static final android.hardware.camera2.CaptureResult.Key STATISTICS_LENS_INTRINSICS_SAMPLES = null;
    public static final android.hardware.camera2.CaptureResult.Key STATISTICS_LENS_SHADING_CORRECTION_MAP = null;
    public static final android.hardware.camera2.CaptureResult.Key STATISTICS_LENS_SHADING_MAP_MODE = null;
    public static final android.hardware.camera2.CaptureResult.Key STATISTICS_OIS_DATA_MODE = null;
    public static final android.hardware.camera2.CaptureResult.Key STATISTICS_OIS_SAMPLES = null;
    public static final android.hardware.camera2.CaptureResult.Key STATISTICS_SCENE_FLICKER = null;
    public static final android.hardware.camera2.CaptureResult.Key TONEMAP_CURVE = null;
    public static final android.hardware.camera2.CaptureResult.Key TONEMAP_GAMMA = null;
    public static final android.hardware.camera2.CaptureResult.Key TONEMAP_MODE = null;
    public static final android.hardware.camera2.CaptureResult.Key TONEMAP_PRESET_CURVE = null;

    public CaptureResult() {
    }

    public java.lang.String getCameraId() {
        return null;
    }

    public java.lang.Object get(android.hardware.camera2.CaptureResult.Key a0) {
        return null;
    }

    public java.util.List<android.hardware.camera2.CaptureResult.Key<?>> getKeys() {
        return null;
    }

    public android.hardware.camera2.CaptureRequest getRequest() {
        return null;
    }

    public long getFrameNumber() {
        return 0L;
    }

    public int getSequenceId() {
        return 0;
    }

    public final class Key<T> {

        public Key(java.lang.String a0, java.lang.Class a1) {
        }

        public java.lang.String getName() {
            return null;
        }

        public int hashCode() {
            return 0;
        }

        public boolean equals(java.lang.Object a0) {
            return false;
        }

        public java.lang.String toString() {
            return null;
        }
    }
}
