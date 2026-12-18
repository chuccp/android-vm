package android.hardware.camera2;

/**
 * Guest 侧 android.hardware.camera2.CameraCharacteristics（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class CameraCharacteristics extends android.hardware.camera2.CameraMetadata<android.hardware.camera2.CameraCharacteristics.Key<?>> {

    public static final android.hardware.camera2.CameraCharacteristics.Key AUTOMOTIVE_LENS_FACING = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key AUTOMOTIVE_LOCATION = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key COLOR_CORRECTION_AVAILABLE_ABERRATION_MODES = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AE_AVAILABLE_ANTIBANDING_MODES = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AE_AVAILABLE_MODES = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AE_COMPENSATION_RANGE = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AE_COMPENSATION_STEP = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AE_LOCK_AVAILABLE = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AF_AVAILABLE_MODES = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AUTOFRAMING_AVAILABLE = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AVAILABLE_EFFECTS = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AVAILABLE_EXTENDED_SCENE_MODE_CAPABILITIES = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AVAILABLE_MODES = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AVAILABLE_SCENE_MODES = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AVAILABLE_SETTINGS_OVERRIDES = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AVAILABLE_VIDEO_STABILIZATION_MODES = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AWB_AVAILABLE_MODES = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_AWB_LOCK_AVAILABLE = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_LOW_LIGHT_BOOST_INFO_LUMINANCE_RANGE = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_MAX_REGIONS_AE = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_MAX_REGIONS_AF = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_MAX_REGIONS_AWB = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_POST_RAW_SENSITIVITY_BOOST_RANGE = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key CONTROL_ZOOM_RATIO_RANGE = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key DEPTH_DEPTH_IS_EXCLUSIVE = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key DISTORTION_CORRECTION_AVAILABLE_MODES = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key EDGE_AVAILABLE_EDGE_MODES = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key FLASH_INFO_AVAILABLE = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key FLASH_INFO_STRENGTH_DEFAULT_LEVEL = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key FLASH_INFO_STRENGTH_MAXIMUM_LEVEL = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key FLASH_SINGLE_STRENGTH_DEFAULT_LEVEL = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key FLASH_SINGLE_STRENGTH_MAX_LEVEL = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key FLASH_TORCH_STRENGTH_DEFAULT_LEVEL = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key FLASH_TORCH_STRENGTH_MAX_LEVEL = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key HOT_PIXEL_AVAILABLE_HOT_PIXEL_MODES = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key INFO_DEVICE_STATE_SENSOR_ORIENTATION_MAP = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key INFO_SESSION_CONFIGURATION_QUERY_VERSION = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key INFO_SUPPORTED_HARDWARE_LEVEL = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key INFO_VERSION = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key JPEG_AVAILABLE_THUMBNAIL_SIZES = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_DISTORTION = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_DISTORTION_MAXIMUM_RESOLUTION = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_FACING = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_INFO_AVAILABLE_APERTURES = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_INFO_AVAILABLE_FILTER_DENSITIES = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_INFO_AVAILABLE_FOCAL_LENGTHS = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_INFO_AVAILABLE_OPTICAL_STABILIZATION = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_INFO_FOCUS_DISTANCE_CALIBRATION = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_INFO_HYPERFOCAL_DISTANCE = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_INFO_MINIMUM_FOCUS_DISTANCE = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_INTRINSIC_CALIBRATION = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_INTRINSIC_CALIBRATION_MAXIMUM_RESOLUTION = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_POSE_REFERENCE = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_POSE_ROTATION = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_POSE_TRANSLATION = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key LENS_RADIAL_DISTORTION = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key LOGICAL_MULTI_CAMERA_SENSOR_SYNC_TYPE = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key NOISE_REDUCTION_AVAILABLE_NOISE_REDUCTION_MODES = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key REPROCESS_MAX_CAPTURE_STALL = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key REQUEST_AVAILABLE_CAPABILITIES = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key REQUEST_AVAILABLE_COLOR_SPACE_PROFILES = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key REQUEST_AVAILABLE_DYNAMIC_RANGE_PROFILES = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key REQUEST_MAX_NUM_INPUT_STREAMS = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key REQUEST_MAX_NUM_OUTPUT_PROC = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key REQUEST_MAX_NUM_OUTPUT_PROC_STALLING = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key REQUEST_MAX_NUM_OUTPUT_RAW = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key REQUEST_PARTIAL_RESULT_COUNT = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key REQUEST_PIPELINE_MAX_DEPTH = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key REQUEST_RECOMMENDED_TEN_BIT_DYNAMIC_RANGE_PROFILE = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_AVAILABLE_MAX_DIGITAL_ZOOM = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_AVAILABLE_ROTATE_AND_CROP_MODES = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_AVAILABLE_STREAM_USE_CASES = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_CROPPING_TYPE = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_DEFAULT_SECURE_IMAGE_SIZE = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_MANDATORY_CONCURRENT_STREAM_COMBINATIONS = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_MANDATORY_MAXIMUM_RESOLUTION_STREAM_COMBINATIONS = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_MANDATORY_PREVIEW_STABILIZATION_OUTPUT_STREAM_COMBINATIONS = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_MANDATORY_STREAM_COMBINATIONS = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_MANDATORY_TEN_BIT_OUTPUT_STREAM_COMBINATIONS = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_MANDATORY_USE_CASE_STREAM_COMBINATIONS = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_MULTI_RESOLUTION_STREAM_CONFIGURATION_MAP = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_STREAM_CONFIGURATION_MAP = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SCALER_STREAM_CONFIGURATION_MAP_MAXIMUM_RESOLUTION = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_AVAILABLE_TEST_PATTERN_MODES = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_BLACK_LEVEL_PATTERN = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_CALIBRATION_TRANSFORM1 = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_CALIBRATION_TRANSFORM2 = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_COLOR_TRANSFORM1 = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_COLOR_TRANSFORM2 = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_FORWARD_MATRIX1 = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_FORWARD_MATRIX2 = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_INFO_ACTIVE_ARRAY_SIZE = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_INFO_ACTIVE_ARRAY_SIZE_MAXIMUM_RESOLUTION = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_INFO_BINNING_FACTOR = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_INFO_COLOR_FILTER_ARRANGEMENT = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_INFO_EXPOSURE_TIME_RANGE = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_INFO_LENS_SHADING_APPLIED = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_INFO_MAX_FRAME_DURATION = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_INFO_PHYSICAL_SIZE = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_INFO_PIXEL_ARRAY_SIZE = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_INFO_PIXEL_ARRAY_SIZE_MAXIMUM_RESOLUTION = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_INFO_PRE_CORRECTION_ACTIVE_ARRAY_SIZE = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_INFO_PRE_CORRECTION_ACTIVE_ARRAY_SIZE_MAXIMUM_RESOLUTION = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_INFO_SENSITIVITY_RANGE = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_INFO_TIMESTAMP_SOURCE = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_INFO_WHITE_LEVEL = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_MAX_ANALOG_SENSITIVITY = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_OPTICAL_BLACK_REGIONS = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_ORIENTATION = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_READOUT_TIMESTAMP = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_REFERENCE_ILLUMINANT1 = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SENSOR_REFERENCE_ILLUMINANT2 = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SHADING_AVAILABLE_MODES = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key STATISTICS_INFO_AVAILABLE_FACE_DETECT_MODES = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key STATISTICS_INFO_AVAILABLE_HOT_PIXEL_MAP_MODES = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key STATISTICS_INFO_AVAILABLE_LENS_SHADING_MAP_MODES = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key STATISTICS_INFO_AVAILABLE_OIS_DATA_MODES = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key STATISTICS_INFO_MAX_FACE_COUNT = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key SYNC_MAX_LATENCY = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key TONEMAP_AVAILABLE_TONE_MAP_MODES = null;
    public static final android.hardware.camera2.CameraCharacteristics.Key TONEMAP_MAX_CURVE_POINTS = null;

    public CameraCharacteristics() {
    }

    public java.lang.Object get(android.hardware.camera2.CameraCharacteristics.Key a0) {
        return null;
    }

    public java.util.List<android.hardware.camera2.CameraCharacteristics.Key<?>> getKeys() {
        return null;
    }

    public java.util.List<android.hardware.camera2.CameraCharacteristics.Key<?>> getKeysNeedingPermission() {
        return null;
    }

    public android.hardware.camera2.params.RecommendedStreamConfigurationMap getRecommendedStreamConfigurationMap(int a0) {
        return null;
    }

    public java.util.List<android.hardware.camera2.CaptureRequest.Key<?>> getAvailableSessionKeys() {
        return null;
    }

    public java.util.List<android.hardware.camera2.CameraCharacteristics.Key<?>> getAvailableSessionCharacteristicsKeys() {
        return null;
    }

    public java.util.List<android.hardware.camera2.CaptureRequest.Key<?>> getAvailablePhysicalCameraRequestKeys() {
        return null;
    }

    public java.util.List<android.hardware.camera2.CaptureRequest.Key<?>> getAvailableCaptureRequestKeys() {
        return null;
    }

    public java.util.List<android.hardware.camera2.CaptureResult.Key<?>> getAvailableCaptureResultKeys() {
        return null;
    }

    public java.util.Set<java.lang.String> getPhysicalCameraIds() {
        return null;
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
