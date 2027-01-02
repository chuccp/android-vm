// framework_builtins_content.cc —— android.content / ContentProvider /
// Resources 骨架内建类注册（从 framework_builtins.cc 拆出）。

#include "framework/intrinsics/framework_builtins_shared.h"

namespace nestvm::runtime {

void RegisterContentResourcesBuiltins(ClassLinker* linker,
                                      std::vector<VClass*>& all, VClass* object,
                                      uint32_t ctor, uint32_t pub, uint32_t stat) {
  // ---- ContentProvider 签名类型面（ContentValues/Cursor/Uri/ProviderInfo） ----
  // ContentValues 已按 §31.7 POJO→lib 归位（runtime-libs android/content/
  // ContentValues.java 随 runtime.dex 打包；HashMap 数据载体），不再内建。
  //
  // Cursor（AOSP android.database 接口全形骨架：方法面按公开集登记，实现类
  // = dex（MatrixCursor 等 lib/dex 形），无覆写调用按 AbstractMethodError）。
  VClass* cursor = MakeClass(linker, &all, "Landroid/database/Cursor;", object, 0,
                             kAccPublic | kAccInterface | kAccAbstract);
  if (cursor != nullptr) {
    // AOSP android.database.Cursor extends java.io.Closeable（try-with-resources 语义）。
    if (VClass* closeable = linker->FindClass("Ljava/io/Closeable;")) {
      cursor->interfaces.push_back(closeable);
    }
    AddMethodSkeleton(cursor, "close", {}, "V", pub);
    AddMethodSkeleton(cursor, "getCount", {}, "I", pub);
    AddMethodSkeleton(cursor, "getPosition", {}, "I", pub);
    AddMethodSkeleton(cursor, "move", {"I"}, "Z", pub);
    AddMethodSkeleton(cursor, "moveToPosition", {"I"}, "Z", pub);
    AddMethodSkeleton(cursor, "moveToFirst", {}, "Z", pub);
    AddMethodSkeleton(cursor, "moveToLast", {}, "Z", pub);
    AddMethodSkeleton(cursor, "moveToNext", {}, "Z", pub);
    AddMethodSkeleton(cursor, "moveToPrevious", {}, "Z", pub);
    AddMethodSkeleton(cursor, "isFirst", {}, "Z", pub);
    AddMethodSkeleton(cursor, "isLast", {}, "Z", pub);
    AddMethodSkeleton(cursor, "isBeforeFirst", {}, "Z", pub);
    AddMethodSkeleton(cursor, "isAfterLast", {}, "Z", pub);
    AddMethodSkeleton(cursor, "getColumnIndex", {"Ljava/lang/String;"}, "I", pub);
    AddMethodSkeleton(cursor, "getColumnIndexOrThrow", {"Ljava/lang/String;"}, "I", pub);
    AddMethodSkeleton(cursor, "getColumnName", {"I"}, "Ljava/lang/String;", pub);
    AddMethodSkeleton(cursor, "getColumnNames", {}, "[Ljava/lang/String;", pub);
    AddMethodSkeleton(cursor, "getColumnCount", {}, "I", pub);
    AddMethodSkeleton(cursor, "getBlob", {"I"}, "[B", pub);
    AddMethodSkeleton(cursor, "getString", {"I"}, "Ljava/lang/String;", pub);
    AddMethodSkeleton(cursor, "copyStringToBuffer",
                      {"I", "Landroid/database/CharArrayBuffer;"}, "V", pub);
    AddMethodSkeleton(cursor, "getShort", {"I"}, "S", pub);
    AddMethodSkeleton(cursor, "getInt", {"I"}, "I", pub);
    AddMethodSkeleton(cursor, "getLong", {"I"}, "J", pub);
    AddMethodSkeleton(cursor, "getFloat", {"I"}, "F", pub);
    AddMethodSkeleton(cursor, "getDouble", {"I"}, "D", pub);
    AddMethodSkeleton(cursor, "getType", {"I"}, "I", pub);
    AddMethodSkeleton(cursor, "isNull", {"I"}, "Z", pub);
    AddMethodSkeleton(cursor, "deactivate", {}, "V", pub);
    AddMethodSkeleton(cursor, "requery", {}, "Z", pub);
    AddMethodSkeleton(cursor, "isClosed", {}, "Z", pub);
    AddMethodSkeleton(cursor, "registerContentObserver",
                      {"Landroid/database/ContentObserver;"}, "V", pub);
    AddMethodSkeleton(cursor, "unregisterContentObserver",
                      {"Landroid/database/ContentObserver;"}, "V", pub);
    AddMethodSkeleton(cursor, "registerDataSetObserver",
                      {"Landroid/database/DataSetObserver;"}, "V", pub);
    AddMethodSkeleton(cursor, "unregisterDataSetObserver",
                      {"Landroid/database/DataSetObserver;"}, "V", pub);
    AddMethodSkeleton(cursor, "setNotificationUri",
                      {"Landroid/content/ContentResolver;", "Landroid/net/Uri;"}, "V", pub);
    AddMethodSkeleton(cursor, "setNotificationUris",
                      {"Landroid/content/ContentResolver;", "Ljava/util/List;"}, "V", pub);
    AddMethodSkeleton(cursor, "getNotificationUri", {}, "Landroid/net/Uri;", pub);
    AddMethodSkeleton(cursor, "getNotificationUris", {}, "Ljava/util/List;", pub);
    AddMethodSkeleton(cursor, "getWantsAllOnMoveCalls", {}, "Z", pub);
    AddMethodSkeleton(cursor, "setExtras", {"Landroid/os/Bundle;"}, "V", pub);
    AddMethodSkeleton(cursor, "getExtras", {}, "Landroid/os/Bundle;", pub);
    AddMethodSkeleton(cursor, "respond", {"Landroid/os/Bundle;"}, "Landroid/os/Bundle;", pub);
  }
  // ProviderInfo 类链（AOSP android.content.pm 继承链原样）：
  //   PackageItemInfo <- ComponentInfo <- ProviderInfo。
  // 字段按 AOSP 归属分布（offset 全局布局不变，8 字节槽约定）：
  //   PackageItemInfo.name/packageName/metaData + ComponentInfo.processName/
  //   exported/enabled/applicationInfo + ProviderInfo.authority/initOrder/
  //   readPermission/writePermission/multiprocess/grantUriPermissions/
  //   pathPermissions。方法引用声明类（GDTFileProvider 等直指
  //   PackageItemInfo.loadXmlMetaData）经 ResolveMethod 超链 + FindInterfaceImpl
  //   超链双命中。值装配 = 生命周期驱动侧
  // framework/lifecycle_driver.cc AssembleProviderInfo，manifest 值投影源 =
  // apk::ProviderEntry。
  // PackageItemInfo / ComponentInfo / ProviderInfo 已按 AOSP 形态归 runtime-lib
  // （纯 Java 数据类，零 native）：C++ 不再造类，避免同 descriptor 双 owner。
  // 值装配仍由 framework/lifecycle_driver.cc AssembleProviderInfo 负责，
  // 字段按名定位（name/packageName/authority/readPermission/...）。
  // pm 信息族续（ServiceInfo/ActivityInfo/ApplicationInfo/PackageInfo）按既有
  // 分工归 semface（contract/host_jni/runtime_contract.cpp Complete：同 ApplicationInfo 形态
  // 值投影；framework_builtins 不重复登记防双 VClass 换布局红线）。

  // ---- android.content.res / pm.PackageManager（docs 20 章 Resources 面）----
  // Resources（每 APK 资源表；mApkPath/mPackageName = 资源表身份）。
  // getXml/openXmlResourceParser：resId -> AXML 事件流 -> XmlBlock$Parser。
  VClass* resources = MakeClass(linker, &all, "Landroid/content/res/Resources;", object, 32, pub);
  if (resources != nullptr) {
    AddInstanceField(resources, "mApkPath", "Ljava/lang/String;", 0);
    AddInstanceField(resources, "mPackageName", "Ljava/lang/String;", 8);
    AddInstanceField(resources, "mConfiguration", "Landroid/content/res/Configuration;", 16);
    AddIntrinsicMethod(resources, "getConfiguration", {}, "Landroid/content/res/Configuration;",
                       pub, ResGetConfiguration);
    AddIntrinsicMethod(resources, "updateConfiguration",
                       {"Landroid/content/res/Configuration;",
                        "Landroid/util/DisplayMetrics;"},
                       "V", pub, ResUpdateConfiguration);
    AddMethodSkeleton(resources, "<init>", {}, "V", ctor);
    AddIntrinsicMethod(resources, "<init>",
                       {"Landroid/content/res/AssetManager;", "Landroid/util/DisplayMetrics;",
                        "Landroid/content/res/Configuration;"},
                       "V", ctor, ResInitWithConfig);
    AddIntrinsicMethod(resources, "<init>", {"Ljava/lang/ClassLoader;"}, "V", ctor, NoOp);
    // android.content.res.Resources$Theme（内建内嵌类：主题面骨架）
    VClass* theme = MakeClass(linker, &all, "Landroid/content/res/Resources$Theme;", object, 16,
                              kAccPublic);
    if (theme != nullptr) {
      AddInstanceField(theme, "mResources", "Landroid/content/res/Resources;", 0);
      AddInstanceField(theme, "mThemeResId", "I", 8);
      AddIntrinsicMethod(theme, "<init>", {}, "V", ctor, NoOp);
      AddIntrinsicMethod(theme, "setTo", {"Landroid/content/res/Resources$Theme;"}, "V", pub,
                         ThemeSetTo);
      AddIntrinsicMethod(theme, "applyStyle", {"I", "Z"}, "V", pub, ThemeApplyStyle);
      AddIntrinsicMethod(theme, "obtainStyledAttributes", {"I", "[I"},
                         "Landroid/content/res/TypedArray;", pub, ThemeObtainStyled28);
      AddIntrinsicMethod(theme, "obtainStyledAttributes", {"I", "[I", "I", "I"},
                         "Landroid/content/res/TypedArray;", pub, ThemeObtainStyled28);
      AddIntrinsicMethod(theme, "obtainStyledAttributes",
                         {"Landroid/util/AttributeSet;", "[I"}, "Landroid/content/res/TypedArray;",
                         pub, ThemeObtainStyledSet);
      AddIntrinsicMethod(theme, "obtainStyledAttributes",
                         {"Landroid/util/AttributeSet;", "[I", "I", "I"},
                         "Landroid/content/res/TypedArray;", pub, ThemeObtainStyledSet);
      AddIntrinsicMethod(theme, "obtainStyledAttributes", {"[I"},
                         "Landroid/content/res/TypedArray;", pub, ThemeObtainStyledSelf);
      AddIntrinsicMethod(theme, "resolveAttribute", {"I", "Landroid/util/TypedValue;", "Z"}, "Z",
                         pub, ThemeResolveAttribute);
      AddIntrinsicMethod(theme, "getResources", {}, "Landroid/content/res/Resources;", pub,
                         ResGetResourcesSelf);
      AddIntrinsicMethod(theme, "rebase", {}, "V", pub, NoOp);
    }
    AddIntrinsicMethod(resources,
                       "getIdentifier",
                       {"Ljava/lang/String;", "Ljava/lang/String;", "Ljava/lang/String;"},
                       "I", pub, ResGetIdentifier);
    AddIntrinsicMethod(resources, "getXml", {"I"}, "Landroid/content/res/XmlResourceParser;", pub,
                       ResOpenXmlParser);
    // Resources.getLayout(int)：AOSP 返回布局资源的 XmlResourceParser（与
    // getXml 同面；app 直接取布局解析器的调用点必需）。
    AddIntrinsicMethod(resources, "getLayout", {"I"},
                       "Landroid/content/res/XmlResourceParser;", pub, ResOpenXmlParser);
    AddIntrinsicMethod(resources, "openXmlResourceParser", {"I"},
                       "Landroid/content/res/XmlResourceParser;", pub, ResOpenXmlParser);
    // 值面（docs 20 章：arsc string/array 值缝）
    AddIntrinsicMethod(resources, "getString", {"I"}, "Ljava/lang/String;", pub, ResGetString);
    AddIntrinsicMethod(resources, "getText", {"I"}, "Ljava/lang/CharSequence;", pub, ResGetString);
    AddIntrinsicMethod(resources, "getResourcePackageName", {"I"}, "Ljava/lang/String;", pub,
                       ResGetResourcePackageName);
    AddIntrinsicMethod(resources, "getColor", {"I"}, "I", pub, ResGetColor);
    AddIntrinsicMethod(resources, "newTheme", {}, "Landroid/content/res/Resources$Theme;", pub,
                       ResNewTheme);
    // ---- Resources 值面批（常用 getter 组；真实 arsc 值 + 缺省回落）----
    AddIntrinsicMethod(resources, "getDisplayMetrics", {}, "Landroid/util/DisplayMetrics;", pub,
                       ResGetDisplayMetrics);
    AddIntrinsicMethod(resources, "getDimensionPixelSize", {"I"}, "I", pub, ResGetDimensionPx);
    AddIntrinsicMethod(resources, "getDimensionPixelOffset", {"I"}, "I", pub, ResGetDimensionPx);
    AddIntrinsicMethod(resources, "getDimension", {"I"}, "F", pub, ResGetDimension);
    AddIntrinsicMethod(resources, "getFraction", {"I", "I", "I"}, "F", pub, ResGetDimension);
    AddIntrinsicMethod(resources, "getColorStateList", {"I"},
                       "Landroid/content/res/ColorStateList;", pub, ResGetColorStateList);
    AddIntrinsicMethod(resources, "getColorStateList",
                       {"I", "Landroid/content/res/Resources$Theme;"},
                       "Landroid/content/res/ColorStateList;", pub, ResGetColorStateList);
    AddIntrinsicMethod(resources, "getDrawable",
                       {"I", "Landroid/content/res/Resources$Theme;"},
                       "Landroid/graphics/drawable/Drawable;", pub, ResGetDrawable);
    AddIntrinsicMethod(resources, "getDrawableForDensity",
                       {"I", "I", "Landroid/content/res/Resources$Theme;"},
                       "Landroid/graphics/drawable/Drawable;", pub, ResGetDrawable);
    AddIntrinsicMethod(resources, "getDrawableForDensity", {"I", "I"},
                       "Landroid/graphics/drawable/Drawable;", pub, ResGetDrawable);
    AddIntrinsicMethod(resources, "getColor",
                       {"I", "Landroid/content/res/Resources$Theme;"}, "I", pub, ResGetColor);
    AddIntrinsicMethod(resources, "getValue",
                       {"Ljava/lang/String;", "Landroid/util/TypedValue;", "Z"}, "V", pub,
                       ResGetValue);
    AddIntrinsicMethod(resources, "getString", {"I", "[Ljava/lang/Object;"},
                       "Ljava/lang/String;", pub, ResGetStringArgs);
    AddIntrinsicMethod(resources, "getText", {"I", "[Ljava/lang/CharSequence;"},
                       "Ljava/lang/CharSequence;", pub, ResGetStringArgs);
    AddIntrinsicMethod(resources, "getQuantityString", {"I", "I"}, "Ljava/lang/String;", pub,
                       ResGetQuantityString);
    AddIntrinsicMethod(resources, "getQuantityString",
                       {"I", "I", "[Ljava/lang/Object;"}, "Ljava/lang/String;", pub,
                       ResGetQuantityString);
    AddIntrinsicMethod(resources, "getQuantityText", {"I", "I"},
                       "Ljava/lang/CharSequence;", pub, ResGetQuantityString);
    AddIntrinsicMethod(resources, "getBoolean", {"I"}, "Z", pub, ResGetBoolean);
    AddIntrinsicMethod(resources, "getInteger", {"I"}, "I", pub, ResGetInteger);
    AddIntrinsicMethod(resources, "getInteger", {"I", "I"}, "I", pub, ResGetInteger);
    AddIntrinsicMethod(resources, "openRawResource", {"I"}, "Ljava/io/InputStream;", pub,
                       ResOpenRawResource);
    AddIntrinsicMethod(resources, "openRawResource",
                       {"I", "Landroid/util/TypedValue;"}, "Ljava/io/InputStream;", pub,
                       ResOpenRawResource);
    AddIntrinsicMethod(resources, "openRawResourceFd", {"I"},
                       "Landroid/content/res/AssetFileDescriptor;", pub,
                       ResOpenRawResourceFd);
    AddIntrinsicMethod(resources, "openRawResourceFd",
                       {"I", "Landroid/util/TypedValue;"},
                       "Landroid/content/res/AssetFileDescriptor;", pub,
                       ResOpenRawResourceFd);
    AddIntrinsicMethod(resources, "getResourceName", {"I"}, "Ljava/lang/String;", pub,
                       ResResourceName);
    AddIntrinsicMethod(resources, "getResourceEntryName", {"I"}, "Ljava/lang/String;", pub,
                       ResResourceEntryName);
    AddIntrinsicMethod(resources, "getResourceTypeName", {"I"}, "Ljava/lang/String;", pub,
                       ResResourceTypeName);
    AddIntrinsicMethod(resources, "getAssets", {}, "Landroid/content/res/AssetManager;", pub,
                       ResGetAssets);
    AddIntrinsicMethod(resources, "getSystem", {}, "Landroid/content/res/Resources;",
                       pub | kAccStatic, ResGetSystem);
    AddIntrinsicMethod(resources, "getValue",
                       {"I", "Landroid/util/TypedValue;", "Z"}, "V", pub, ResGetValue);
    AddIntrinsicMethod(resources, "getDrawable", {"I"}, "Landroid/graphics/drawable/Drawable;",
                       pub, ResGetDrawable);
    AddIntrinsicMethod(resources, "getValue", {"Ljava/lang/String;", "Landroid/util/TypedValue;", "Z"},
                       "V", pub, ResGetValue);
    AddIntrinsicMethod(resources, "getStringArray", {"I"}, "[Ljava/lang/String;", pub,
                       ResGetStringArray);
    AddIntrinsicMethod(resources, "getTextArray", {"I"}, "[Ljava/lang/CharSequence;", pub,
                       ResGetStringArray);
    AddIntrinsicMethod(resources, "getIntArray", {"I"}, "[I", pub, ResGetIntArray);
  }
  // android.app.IntentService 为 runtime-lib 纯 Java 类（Service 子类）；
// 其上还有 android.appwidget.* 纯 Java 标准类。
// Resources.NotFoundException（AOSP：extends RuntimeException）
  MakeClass(linker, &all, "Landroid/content/res/Resources$NotFoundException;",
            linker->FindClass("Ljava/lang/RuntimeException;"), 16, pub);
  // android.content.pm.PackageManager（AOSP 系统服务桥类；设备/宿主装配单例）。
  // resolveContentProvider/getResourcesForApplication = manifest/资源表查询面
  // （RegisterProviderInfo/AllocResources 落点）；getPackageInfo/getApplicationInfo
  // 等身份面由 semface/宿主测试按需补（方法骨架不预置防重复登记）。
  VClass* pm_cls = MakeClass(linker, &all, "Landroid/content/pm/PackageManager;", object, 0, pub);
  if (pm_cls != nullptr) {
    static const struct { const char* name; int32_t value; } kPmInts[] = {
        {"CERT_INPUT_RAW_X509", 0},
        {"CERT_INPUT_SHA256", 1},
        {"COMPONENT_ENABLED_STATE_DEFAULT", 0},
        {"COMPONENT_ENABLED_STATE_ENABLED", 1},
        {"COMPONENT_ENABLED_STATE_DISABLED", 2},
        {"COMPONENT_ENABLED_STATE_DISABLED_USER", 3},
        {"COMPONENT_ENABLED_STATE_DISABLED_UNTIL_USED", 4},
        {"DONT_KILL_APP", 1},
        {"DELETE_ARCHIVE", 16},
        {"FLAG_PERMISSION_WHITELIST_SYSTEM", 1},
        {"FLAG_PERMISSION_WHITELIST_INSTALLER", 2},
        {"FLAG_PERMISSION_WHITELIST_UPGRADE", 4},
        {"GET_ACTIVITIES", 1},
        {"GET_RECEIVERS", 2},
        {"GET_SERVICES", 4},
        {"GET_PROVIDERS", 8},
        {"GET_INSTRUMENTATION", 16},
        {"GET_INTENT_FILTERS", 32},
        {"GET_RESOLVED_FILTER", 64},
        {"GET_SIGNATURES", 64},
        {"GET_META_DATA", 128},
        {"GET_GIDS", 256},
        {"GET_DISABLED_COMPONENTS", 512},
        {"GET_SHARED_LIBRARY_FILES", 1024},
        {"GET_URI_PERMISSION_PATTERNS", 2048},
        {"GET_PERMISSIONS", 4096},
        {"GET_UNINSTALLED_PACKAGES", 8192},
        {"GET_CONFIGURATIONS", 16384},
        {"GET_DISABLED_UNTIL_USED_COMPONENTS", 32768},
        {"GET_SIGNING_CERTIFICATES", 134217728},
        {"GET_ATTRIBUTIONS", -2147483648},
        {"INSTALL_REASON_UNKNOWN", 0},
        {"INSTALL_REASON_POLICY", 1},
        {"INSTALL_REASON_DEVICE_RESTORE", 2},
        {"INSTALL_REASON_DEVICE_SETUP", 3},
        {"INSTALL_REASON_USER", 4},
        {"INSTALL_SCENARIO_DEFAULT", 0},
        {"INSTALL_SCENARIO_FAST", 1},
        {"INSTALL_SCENARIO_BULK", 2},
        {"INSTALL_SCENARIO_BULK_SECONDARY", 3},
        {"MATCH_DEFAULT_ONLY", 65536},
        {"MATCH_ALL", 131072},
        {"MATCH_DISABLED_COMPONENTS", 512},
        {"MATCH_DISABLED_UNTIL_USED_COMPONENTS", 32768},
        {"MATCH_DIRECT_BOOT_UNAWARE", 262144},
        {"MATCH_DIRECT_BOOT_AWARE", 524288},
        {"MATCH_DIRECT_BOOT_AUTO", 268435456},
        {"MATCH_SYSTEM_ONLY", 1048576},
        {"MATCH_UNINSTALLED_PACKAGES", 8192},
        {"MATCH_APEX", 1073741824},
        {"PERMISSION_DENIED", -1},
        {"PERMISSION_GRANTED", 0},
        {"SIGNATURE_FIRST_NOT_SIGNED", -1},
        {"SIGNATURE_SECOND_NOT_SIGNED", -2},
        {"SIGNATURE_NO_MATCH", -3},
        {"SIGNATURE_UNKNOWN_PACKAGE", -4},
        {"SIGNATURE_MATCH", 0},
        {"SIGNATURE_NEITHER_SIGNED", 1},
        {"SYNCHRONOUS", 2},
        {"VERIFICATION_ALLOW", 1},
    };
    for (const auto& c : kPmInts) {
      AddStaticField(pm_cls, c.name, "I");
      pm_cls->static_storage.back().i = c.value;
    }
    static const struct { const char* name; const char* value; } kPmFeatures[] = {
        {"FEATURE_AUDIO_LOW_LATENCY", "android.hardware.audio.low_latency"},
        {"FEATURE_BLUETOOTH", "android.hardware.bluetooth"},
        {"FEATURE_BLUETOOTH_LE", "android.hardware.bluetooth_le"},
        {"FEATURE_CAMERA", "android.hardware.camera"},
        {"FEATURE_CAMERA_ANY", "android.hardware.camera.any"},
        {"FEATURE_CAMERA_AUTOFOCUS", "android.hardware.camera.autofocus"},
        {"FEATURE_CAMERA_FLASH", "android.hardware.camera.flash"},
        {"FEATURE_CAMERA_FRONT", "android.hardware.camera.front"},
        {"FEATURE_LOCATION", "android.hardware.location"},
        {"FEATURE_LOCATION_GPS", "android.hardware.location.gps"},
        {"FEATURE_LOCATION_NETWORK", "android.hardware.location.network"},
        {"FEATURE_MICROPHONE", "android.hardware.microphone"},
        {"FEATURE_NFC", "android.hardware.nfc"},
        {"FEATURE_NFC_HOST_CARD_EMULATION", "android.hardware.nfc.hce"},
        {"FEATURE_SENSOR_ACCELEROMETER", "android.hardware.sensor.accelerometer"},
        {"FEATURE_SENSOR_GYROSCOPE", "android.hardware.sensor.gyroscope"},
        {"FEATURE_SENSOR_LIGHT", "android.hardware.sensor.light"},
        {"FEATURE_SENSOR_PROXIMITY", "android.hardware.sensor.proximity"},
        {"FEATURE_TELEPHONY", "android.hardware.telephony"},
        {"FEATURE_TELEPHONY_CDMA", "android.hardware.telephony.cdma"},
        {"FEATURE_TELEPHONY_GSM", "android.hardware.telephony.gsm"},
        {"FEATURE_TOUCHSCREEN", "android.hardware.touchscreen"},
        {"FEATURE_TOUCHSCREEN_MULTITOUCH", "android.hardware.touchscreen.multitouch"},
        {"FEATURE_USB_ACCESSORY", "android.hardware.usb.accessory"},
        {"FEATURE_USB_HOST", "android.hardware.usb.host"},
        {"FEATURE_WIFI", "android.hardware.wifi"},
        {"FEATURE_WIFI_DIRECT", "android.hardware.wifi.direct"},
    };
    for (const auto& c : kPmFeatures) {
      AddStaticField(pm_cls, c.name, "Ljava/lang/String;");
      std::u16string text(c.value, c.value + std::strlen(c.value));
      Value slot{};
      slot.ref = reinterpret_cast<ObjHeader*>(linker->AllocString(text));
      pm_cls->static_storage.back() = slot;
    }
    AddInstanceField(pm_cls, "mPM", "Landroid/content/pm/IPackageManager;", 0);
    AddMethodSkeleton(pm_cls, "<init>", {}, "V", ctor);
    AddIntrinsicMethod(pm_cls, "resolveContentProvider", {"Ljava/lang/String;", "I"},
                       "Landroid/content/pm/ProviderInfo;", pub, PMResolveContentProvider);
    AddIntrinsicMethod(pm_cls, "getProviderInfo", {"Landroid/content/ComponentName;", "I"},
                       "Landroid/content/pm/ProviderInfo;", pub, PMGetProviderInfo);
    AddIntrinsicMethod(pm_cls, "getReceiverInfo", {"Landroid/content/ComponentName;", "I"},
                       "Landroid/content/pm/ActivityInfo;", pub, PMGetReceiverInfo);
    // 身份面 truthful 语义：真实设备只安装当前 guest 包（以及框架包 android）；
    // 其余包名必须抛 NameNotFoundException，供社交 SDK 的已安装检测走缺省分支。
    AddIntrinsicMethod(pm_cls, "getPackageInfo", {"Ljava/lang/String;", "I"},
                       "Landroid/content/pm/PackageInfo;", pub, PMGetPackageInfo);
    AddIntrinsicMethod(pm_cls, "getPackageInfo",
                       {"Ljava/lang/String;",
                        "Landroid/content/pm/PackageManager$PackageInfoFlags;"},
                       "Landroid/content/pm/PackageInfo;", pub, PMGetPackageInfoFlags);
    AddIntrinsicMethod(pm_cls, "getApplicationInfo", {"Ljava/lang/String;", "I"},
                       "Landroid/content/pm/ApplicationInfo;", pub, PMGetApplicationInfo);
    AddIntrinsicMethod(pm_cls, "getApplicationInfo",
                       {"Ljava/lang/String;",
                        "Landroid/content/pm/PackageManager$PackageInfoFlags;"},
                       "Landroid/content/pm/ApplicationInfo;", pub, PMGetApplicationInfoFlags);
    AddIntrinsicMethod(pm_cls, "getApplicationInfo",
                       {"Ljava/lang/String;",
                        "Landroid/content/pm/ApplicationInfoFlags;"},
                       "Landroid/content/pm/ApplicationInfo;", pub, PMGetApplicationInfoFlags);
    AddIntrinsicMethod(pm_cls, "getResourcesForApplication",
                       {"Landroid/content/pm/ApplicationInfo;"},
                       "Landroid/content/res/Resources;", pub, PMGetResourcesForApplication);
    AddIntrinsicMethod(pm_cls, "getXml",
                       {"Ljava/lang/String;", "I", "Landroid/content/pm/ApplicationInfo;"},
                       "Landroid/content/res/XmlResourceParser;", pub, PMGetXml);
    AddIntrinsicMethod(pm_cls, "getText",
                       {"Ljava/lang/String;", "I", "Landroid/content/pm/ApplicationInfo;"},
                       "Ljava/lang/CharSequence;", pub, PMGetText);
    AddIntrinsicMethod(pm_cls, "getPackageUid", {"Ljava/lang/String;", "I"}, "I", pub,
                       PMGetPackageUid);
    AddIntrinsicMethod(pm_cls, "getPackageUid",
                       {"Ljava/lang/String;",
                        "Landroid/content/pm/PackageManager$PackageInfoFlags;"},
                       "I", pub, PMGetPackageUidFlags);
    AddIntrinsicMethod(pm_cls, "hasSystemFeature", {"Ljava/lang/String;"}, "Z", pub,
                       VmHostFeaturesHas);
    AddIntrinsicMethod(pm_cls, "hasSystemFeature", {"Ljava/lang/String;", "I"}, "Z", pub,
                       VmHostFeaturesHas);
    // 组件启用态面（AOSP PMS；VM 无 PackageManager 写入面——默认态/空转）
    AddIntrinsicMethod(pm_cls, "getComponentEnabledSetting",
                       {"Landroid/content/ComponentName;"}, "I", pub, ReturnZeroInt);
    AddIntrinsicMethod(pm_cls, "setComponentEnabledSetting",
                       {"Landroid/content/ComponentName;", "I", "I"}, "V", pub, NoOp);
    AddIntrinsicMethod(pm_cls, "getApplicationEnabledSetting", {"Ljava/lang/String;"}, "I", pub,
                       ReturnZeroInt);
    AddIntrinsicMethod(pm_cls, "setApplicationEnabledSetting",
                       {"Ljava/lang/String;", "I", "I"}, "V", pub, NoOp);
  }
  // ActivityInfo 同样按 AOSP 形态归 runtime-lib（纯 Java 数据类）：字段与
  // SCREEN_ORIENTATION_* 常量都在 lib 声明，C++ 不再造类（防同 descriptor 双 owner
  // 以及父类布局冲突——它的父类 ComponentInfo 已归 lib）。

  // com.nestvm.runtime.Host：宿主桥接值面（telephony.* 等系统服务真值快照；
  // 宿主 Java 经 nativeSetHostValues 推入）。lib 同名源仅为 Java 可见入口。
  VClass* host_bridge =
      MakeClass(linker, &all, "Lcom/nestvm/runtime/Host;", object, 0, pub | kAccFinal);
  if (host_bridge != nullptr) {
    AddIntrinsicMethod(host_bridge, "get", {"Ljava/lang/String;"}, "Ljava/lang/String;", stat,
                       HostGet);
  }
  VClass* vm_block_cache = MakeClass(
      linker, &all, "Lcom/nestvm/runtime/VmBlockCache;", object, 0, pub | kAccFinal);
  if (vm_block_cache != nullptr) {
    AddIntrinsicMethod(vm_block_cache, "setEnabled", {"Z"}, "V", stat,
                       VmBlockCacheSetEnabled);
    AddIntrinsicMethod(vm_block_cache, "isEnabled", {}, "Z", stat,
                       VmBlockCacheIsEnabled);
    AddIntrinsicMethod(vm_block_cache, "executions", {}, "J", stat,
                       VmBlockCacheExecutions);
  }
  VClass* vm_jit =
      MakeClass(linker, &all, "Lcom/nestvm/runtime/VmJit;", object, 0, pub | kAccFinal);
  if (vm_jit != nullptr) {
    AddIntrinsicMethod(vm_jit, "setEnabled", {"Z"}, "V", stat, VmJitSetEnabled);
    AddIntrinsicMethod(vm_jit, "isEnabled", {}, "Z", stat, VmJitIsEnabled);
    AddIntrinsicMethod(vm_jit, "executions", {}, "J", stat, VmJitExecutions);
    AddIntrinsicMethod(vm_jit, "instructions", {}, "J", stat, VmJitInstructions);
    AddIntrinsicMethod(vm_jit, "fallbacks", {}, "J", stat, VmJitFallbacks);
    AddIntrinsicMethod(vm_jit, "boundaries", {}, "J", stat, VmJitBoundaries);
    AddIntrinsicMethod(vm_jit, "blocks", {}, "J", stat, VmJitBlocks);
    AddIntrinsicMethod(vm_jit, "lastUnsupportedPc", {}, "J", stat,
                       VmJitLastUnsupportedPc);
    AddIntrinsicMethod(vm_jit, "lastUnsupportedInstruction", {}, "I", stat,
                       VmJitLastUnsupportedInstruction);
  }

  VClass* skia_path =
      MakeClass(linker, &all, "Landroid/graphics/VmHostSkiaPath;",
                object, 0, pub | kAccFinal);
  if (skia_path != nullptr) {
    AddIntrinsicMethod(
        skia_path, "op", {"[F", "I", "[F", "I", "I"}, "[F", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          Value result{};
          if (n < 5 || args[0].ref == nullptr || args[2].ref == nullptr) return result;
          auto read_floats = [](VArray* array) {
            std::vector<float> values;
            if (array == nullptr) return values;
            values.resize(static_cast<size_t>(std::max(0, array->length)));
            for (int32_t i = 0; i < array->length; i++) {
              uint32_t bits = static_cast<uint32_t>(array->load_raw(i));
              float value = 0.0f;
              std::memcpy(&value, &bits, sizeof(value));
              values[static_cast<size_t>(i)] = value;
            }
            return values;
          };
          std::vector<float> path_a =
              read_floats(reinterpret_cast<VArray*>(args[0].ref));
          std::vector<float> path_b =
              read_floats(reinterpret_cast<VArray*>(args[2].ref));
          std::vector<float> encoded;
          if (!RequestSkiaPathBoolean(path_a, args[1].i, path_b, args[3].i,
                                      args[4].i, &encoded)) {
            return result;
          }
          VClass* array_class =
              state.linker->FindArrayClass(state.linker->PrimitiveClass('F'));
          VArray* array =
              state.linker->AllocArray(array_class, static_cast<int32_t>(encoded.size()));
          if (array == nullptr) return result;
          for (size_t i = 0; i < encoded.size(); i++) {
            uint32_t bits = 0;
            std::memcpy(&bits, &encoded[i], sizeof(bits));
            array->store_raw(static_cast<int32_t>(i), bits);
          }
          result.ref = reinterpret_cast<ObjHeader*>(array);
          return result;
        });
  }

  // android.view.LayoutInflater$Factory / $Factory2（AOSP 接口面）：androidx 的
  // FragmentLayoutInflaterFactory 等实现类需要 implements 它们。android.view.*
  // 不回落宿主（REV-1.13），因此必须由内建显式供给，否则链接期报
  // "interface not found"（实测：activity.create 卡死点）。
  VClass* lf_factory = MakeClass(linker, &all, "Landroid/view/LayoutInflater$Factory;",
                                 object, 0, kAccPublic | kAccInterface | kAccAbstract);
  if (lf_factory != nullptr) {
    AddMethodSkeleton(lf_factory, "onCreateView",
                      {"Ljava/lang/String;", "Landroid/content/Context;",
                       "Landroid/util/AttributeSet;"},
                      "Landroid/view/View;", pub);
  }
  VClass* lf_factory2 = MakeClass(linker, &all, "Landroid/view/LayoutInflater$Factory2;",
                                  lf_factory != nullptr ? lf_factory : object, 0,
                                  kAccPublic | kAccInterface | kAccAbstract);
  if (lf_factory2 != nullptr) {
    AddMethodSkeleton(lf_factory2, "onCreateView",
                      {"Landroid/view/View;", "Ljava/lang/String;", "Landroid/content/Context;",
                       "Landroid/util/AttributeSet;"},
                      "Landroid/view/View;", pub);
  }

  // android.view.VmLayoutHost：lib VmLayoutInflater 的平台钩子（资源布局引擎
  // core/framework_inflate.cc 入口；类先于 lib 定义，静态面 intrinsic）。
  VClass* vm_layout_host =
      MakeClass(linker, &all, "Landroid/view/VmLayoutHost;", object, 0, pub);
  if (vm_layout_host != nullptr) {
    AddIntrinsicMethod(vm_layout_host, "inflate",
                       {"Landroid/view/LayoutInflater;", "I", "Landroid/view/ViewGroup;", "Z"},
                       "Landroid/view/View;", stat, VmLayoutHostInflate);
    // Dialog 窗口面：内容树登记为 VM 窗口根（快照叠加导出；Dialog 对象不出 guest）。
    AddIntrinsicMethod(
        vm_layout_host, "showDialog",
        {"Ljava/lang/Object;", "Landroid/view/View;", "I", "I", "I", "F", "Z"}, "V", stat,
        VmDialogShow);
    AddIntrinsicMethod(vm_layout_host, "dismissDialog", {"Ljava/lang/Object;"}, "V", stat,
                       VmDialogDismiss);
    // 窗口类弹层：PopupMenu（宿主真弹层菜单）/ PopupWindow（叠加浮层卡片）。
    AddIntrinsicMethod(vm_layout_host, "showPopupMenu",
                       {"Ljava/lang/Object;", "Landroid/view/View;", "[Ljava/lang/String;"},
                       "V", stat, VmPopupShowMenu);
    AddIntrinsicMethod(vm_layout_host, "dismissPopupMenu", {"Ljava/lang/Object;"}, "V", stat,
                       VmPopupDismissMenu);
    AddIntrinsicMethod(vm_layout_host, "showPopupWindow",
                       {"Ljava/lang/Object;", "Landroid/view/View;", "I", "I", "I", "I"}, "V",
                       stat, VmPopupShowWindow);
    AddIntrinsicMethod(vm_layout_host, "dismissPopupWindow", {"Ljava/lang/Object;"}, "V", stat,
                       VmPopupDismissWindow);
  }

  // android.content.res.VmAssets：lib AssetManager.open 的资产读取钩子
  // （assets/<name> -> APK zip 原始字节；查无返回 null）。
  VClass* vm_assets =
      MakeClass(linker, &all, "Landroid/content/res/VmAssets;", object, 0, pub);
  if (vm_assets != nullptr) {
    AddIntrinsicMethod(vm_assets, "open", {"Ljava/lang/String;"}, "[B", stat, VmAssetsOpen);
    AddIntrinsicMethod(vm_assets, "openInApk",
                       {"Ljava/lang/String;", "Ljava/lang/String;"}, "[B", stat,
                       VmAssetsOpenInApk);
    AddIntrinsicMethod(vm_assets, "list", {"Ljava/lang/String;"}, "[Ljava/lang/String;", stat,
                       VmAssetsList);
    AddIntrinsicMethod(vm_assets, "listInApk",
                       {"Ljava/lang/String;", "Ljava/lang/String;"}, "[Ljava/lang/String;", stat,
                       VmAssetsListInApk);
    AddIntrinsicMethod(vm_assets, "openFd", {"Ljava/lang/String;"}, "[J", stat, VmAssetsOpenFd);
    AddIntrinsicMethod(vm_assets, "openXmlResourceParser",
                       {"Ljava/lang/String;", "Ljava/lang/String;"},
                       "Landroid/content/res/XmlResourceParser;", stat,
                       VmAssetsOpenXmlResourceParser);
  }

  // java.security.VmDigest：lib sun.security.provider 摘要 SPI 的原生桥
  // （启动期 JarVerifier 全 APK 摘要校验热点；AOSP 口径 MessageDigest 由
  // native Conscrypt/BoringSSL 承接，这里由 libnestvm C++ 摘要实现承接）。
  VClass* vm_digest = MakeClass(linker, &all, "Ljava/security/VmDigest;", object, 0, pub);
  if (vm_digest != nullptr) {
    AddIntrinsicMethod(vm_digest, "create", {"Ljava/lang/String;"}, "J", stat, VmDigestCreate);
    AddIntrinsicMethod(vm_digest, "update", {"J", "[B", "I", "I"}, "V", stat, VmDigestUpdate);
    AddIntrinsicMethod(vm_digest, "digest", {"J"}, "[B", stat, VmDigestDigest);
    AddIntrinsicMethod(vm_digest, "reset", {"J"}, "V", stat, VmDigestReset);
    AddIntrinsicMethod(vm_digest, "close", {"J"}, "V", stat, VmDigestClose);
  }

  // java.lang.VmSerialization：Java 对象反序列化“序列化构造器”的 VM 接缝
  // （ObjectStreamClass.getSerializableConstructor → ReflectionFactory
  // .newConstructorForSerialization 语义：分配实例 + 仅调首个非 Serializable
  // 超类无参构造器）。
  Value VmNewSerializationConstructor(VMState& state, VObject* self,
                                      const Value* args, size_t n, bool* ok);
  VClass* vm_ser =
      MakeClass(linker, &all, "Ljava/lang/VmSerialization;", object, 0, pub);
  if (vm_ser != nullptr) {
    AddIntrinsicMethod(vm_ser, "newSerializationConstructor",
                       {"Ljava/lang/Class;"}, "Ljava/lang/reflect/Constructor;",
                       stat, VmNewSerializationConstructor);
  }

  // java.util.VmLinkedList：lib LinkedList 节点遍历原生桥（启动期 app 模块
  // 追踪按 index 反复取节点，解释器下是 O(n²) 调用开销热点）。
  // android.graphics.VmHostFonts：runtime-lib 字体基础类的宿主字体桥
  // （真 Typeface 创建 + 文本度量；AOSP：字体解析与 shaping 在平台 native）。
  VClass* vm_fonts =
      MakeClass(linker, &all, "Landroid/graphics/VmHostFonts;", object, 0, pub);
  if (vm_fonts != nullptr) {
    AddIntrinsicMethod(vm_fonts, "available", {}, "Z", stat, VmHostFontsAvailable);
    AddIntrinsicMethod(vm_fonts, "createFromFamily", {"Ljava/lang/String;", "I"}, "J", stat,
                       VmHostFontsCreateFromFamily);
    AddIntrinsicMethod(vm_fonts, "createFromFile", {"Ljava/lang/String;", "I"}, "J", stat,
                       VmHostFontsCreateFromFile);
    AddIntrinsicMethod(vm_fonts, "materializeAssetFont", {"Ljava/lang/String;"},
                       "Ljava/lang/String;", stat, VmHostFontsMaterializeAssetFont);
    AddIntrinsicMethod(vm_fonts, "restyle", {"J", "I"}, "J", stat, VmHostFontsRestyle);
    AddIntrinsicMethod(vm_fonts, "createFromResource", {"I", "I"}, "J", stat,
                       VmHostFontsCreateFromResource);
    AddIntrinsicMethod(vm_fonts, "measureText", {"J", "Ljava/lang/String;", "F"}, "F", stat,
                       VmHostFontsMeasureText);
    AddIntrinsicMethod(vm_fonts, "fontMetrics", {"J", "F", "[I"}, "Z", stat,
                       VmHostFontsFontMetrics);
    AddIntrinsicMethod(vm_fonts, "systemFontTable", {}, "Ljava/lang/String;", stat,
                       VmHostFontsSystemFontTable);
    AddIntrinsicMethod(vm_fonts, "shapeTextRun",
                       {"J", "F", "Ljava/lang/String;", "[I"},
                       "Ljava/lang/String;", stat, VmHostFontsShapeTextRun);
  }

  VClass* vm_linked_list =
      MakeClass(linker, &all, "Ljava/util/VmLinkedList;", object, 0, pub);
  if (vm_linked_list != nullptr) {
    AddIntrinsicMethod(vm_linked_list, "get",
                       {"Ljava/util/LinkedList;", "I"}, "Ljava/lang/Object;", stat,
                       VmLinkedListGet);
    AddIntrinsicMethod(vm_linked_list, "node",
                       {"Ljava/util/LinkedList;", "I"}, "Ljava/lang/Object;", stat,
                       VmLinkedListNode);
  }

  // android.hardware.VmHostAudio：guest AudioTrack PCM -> 宿主 AAudio 输出流。
  VClass* vm_audio =
      MakeClass(linker, &all, "Landroid/hardware/VmHostAudio;", object, 0, pub);
  if (vm_audio != nullptr) {
    AddIntrinsicMethod(vm_audio, "open", {"I", "I", "I", "I"}, "I", stat, VmHostAudioOpen);
    AddIntrinsicMethod(vm_audio, "write", {"I", "[B", "I", "I", "I"}, "I", stat,
                       VmHostAudioWrite);
    AddIntrinsicMethod(vm_audio, "play", {"I"}, "V", stat, VmHostAudioPlay);
    AddIntrinsicMethod(vm_audio, "pause", {"I"}, "V", stat, VmHostAudioPause);
    AddIntrinsicMethod(vm_audio, "stop", {"I"}, "V", stat, VmHostAudioStop);
    AddIntrinsicMethod(vm_audio, "flush", {"I"}, "V", stat, VmHostAudioFlush);
    AddIntrinsicMethod(vm_audio, "release", {"I"}, "V", stat, VmHostAudioRelease);
    AddIntrinsicMethod(vm_audio, "setVolume", {"I", "F"}, "V", stat, VmHostAudioSetVolume);
  }

  // android.hardware.VmHostSensors：runtime-lib SensorManager 的宿主桥
  // （list() 描述表、pollEvent([F[J)I 事件轮询；宿主 SensorBridge.java 推送）。
  VClass* vm_sensors =
      MakeClass(linker, &all, "Landroid/hardware/VmHostSensors;", object, 0, pub);
  if (vm_sensors != nullptr) {
    AddIntrinsicMethod(vm_sensors, "list", {}, "Ljava/lang/String;", stat, VmHostSensorsList);
    AddIntrinsicMethod(vm_sensors, "pollEvent", {"[F", "[J"}, "I", stat, VmHostSensorsPoll);
  }

  // android.app.VmHostNotifications：runtime-lib NotificationManager 的宿主桥
  // （请求入队列 -> 宿主 NotificationBridge.java 真通知下发）。
  VClass* vm_notifications =
      MakeClass(linker, &all, "Landroid/app/VmHostNotifications;", object, 0, pub);
  if (vm_notifications != nullptr) {
    AddIntrinsicMethod(vm_notifications, "post",
                       {"I", "Ljava/lang/String;", "Ljava/lang/String;", "Ljava/lang/String;",
                        "Ljava/lang/String;", "I", "I"},
                       "V", stat, VmHostNotificationsPost);
    AddIntrinsicMethod(vm_notifications, "cancel", {"I", "Ljava/lang/String;"}, "V", stat,
                       VmHostNotificationsCancel);
    AddIntrinsicMethod(vm_notifications, "cancelAll", {}, "V", stat, VmHostNotificationsCancelAll);
    AddIntrinsicMethod(vm_notifications, "createChannel",
                       {"Ljava/lang/String;", "Ljava/lang/String;", "I"}, "V", stat,
                       VmHostNotificationsCreateChannel);
    AddIntrinsicMethod(vm_notifications, "deleteChannel", {"Ljava/lang/String;"}, "V", stat,
                       VmHostNotificationsDeleteChannel);
  }
  // PackageManager.NameNotFoundException 由 runtime-lib 的
  // android/content/pm/PackageManager.java 提供（继承 Exception，布局与
  // Throwable 一致）。不要在此用 MakeClass 覆盖：那会按 16 字节重算
  // object_size，导致 detailMessage 等 Throwable 字段越界，guest 一旦
  // printStackTrace 就会读到垃圾指针而崩溃。
  // android.net.Uri / Uri$Builder 已归位 lib（android/net/Uri.java：纯字符串
  // 解析/构造逻辑，无 VM 布局/native 需求——§31.7 C 档）。

  // ---- android.content.ContentResolver（§31.7 B 档：CRUD 路由钩子；
  //      authority -> provider 实例分发，AOSP ContentService 语义面）----
  VClass* cr_cls = MakeClass(linker, &all, "Landroid/content/ContentResolver;", object, 0,
                             kAccPublic | kAccAbstract);
  if (cr_cls != nullptr) {
    AddMethodSkeleton(cr_cls, "<init>", {"Landroid/content/Context;"}, "V", ctor);
    // CRUD 路由（query/insert/update/delete/getType -> provider 实例方法）
    AddIntrinsicMethod(cr_cls, "query",
                       {"Landroid/net/Uri;", "[Ljava/lang/String;", "Ljava/lang/String;",
                        "[Ljava/lang/String;", "Ljava/lang/String;"},
                       "Landroid/database/Cursor;", pub, CRQuery);
    AddIntrinsicMethod(cr_cls, "query",
                       {"Landroid/net/Uri;", "[Ljava/lang/String;", "Ljava/lang/String;",
                        "[Ljava/lang/String;", "Ljava/lang/String;",
                        "Landroid/os/CancellationSignal;"},
                       "Landroid/database/Cursor;", pub, CRQuerySignal);
    AddIntrinsicMethod(cr_cls, "query",
                       {"Landroid/net/Uri;", "[Ljava/lang/String;", "Landroid/os/Bundle;",
                        "Landroid/os/CancellationSignal;"},
                       "Landroid/database/Cursor;", pub, CRQueryBundle);
    AddIntrinsicMethod(cr_cls, "insert", {"Landroid/net/Uri;", "Landroid/content/ContentValues;"},
                       "Landroid/net/Uri;", pub, CRInsert);
    AddIntrinsicMethod(cr_cls, "insert",
                       {"Landroid/net/Uri;", "Landroid/content/ContentValues;", "Landroid/os/Bundle;"},
                       "Landroid/net/Uri;", pub, CRInsertExtras);
    AddIntrinsicMethod(cr_cls, "update",
                       {"Landroid/net/Uri;", "Landroid/content/ContentValues;", "Ljava/lang/String;",
                        "[Ljava/lang/String;"},
                       "I", pub, CRUpdate);
    AddIntrinsicMethod(cr_cls, "update",
                       {"Landroid/net/Uri;", "Landroid/content/ContentValues;", "Landroid/os/Bundle;"},
                       "I", pub, CRUpdateExtras);
    AddIntrinsicMethod(cr_cls, "delete", {"Landroid/net/Uri;", "Ljava/lang/String;",
                                          "[Ljava/lang/String;"},
                       "I", pub, CRDelete);
    AddIntrinsicMethod(cr_cls, "delete", {"Landroid/net/Uri;", "Landroid/os/Bundle;"}, "I", pub,
                       CRDeleteExtras);
    AddIntrinsicMethod(cr_cls, "getType", {"Landroid/net/Uri;"}, "Ljava/lang/String;", pub,
                       CRGetType);
    AddIntrinsicMethod(cr_cls, "bulkInsert", {"Landroid/net/Uri;", "[Landroid/content/ContentValues;"},
                       "I", pub, CRBulkInsert);
    AddIntrinsicMethod(cr_cls, "call",
                       {"Landroid/net/Uri;", "Ljava/lang/String;", "Ljava/lang/String;",
                        "Landroid/os/Bundle;"},
                       "Landroid/os/Bundle;", pub, CRCallUri);
    AddIntrinsicMethod(cr_cls, "call",
                       {"Ljava/lang/String;", "Ljava/lang/String;", "Ljava/lang/String;",
                        "Landroid/os/Bundle;"},
                       "Landroid/os/Bundle;", pub, CRCallAuth);
    // 观察者/通知面：无变更泵语义 = 登记空操作（AOSP 无监听者时的同效口径）
    AddIntrinsicMethod(cr_cls, "notifyChange",
                       {"Landroid/net/Uri;", "Landroid/database/ContentObserver;"}, "V", pub, NoOp);
    AddIntrinsicMethod(cr_cls, "notifyChange",
                       {"Landroid/net/Uri;", "Landroid/database/ContentObserver;", "Z"}, "V", pub,
                       NoOp);
    AddIntrinsicMethod(cr_cls, "notifyChange",
                       {"Landroid/net/Uri;", "Landroid/database/ContentObserver;", "I"}, "V", pub,
                       NoOp);
    AddIntrinsicMethod(cr_cls, "notifyChange",
                       {"Ljava/util/Collection;", "Landroid/database/ContentObserver;", "I"}, "V",
                       pub, NoOp);
    AddIntrinsicMethod(cr_cls, "registerContentObserver",
                       {"Landroid/net/Uri;", "Z", "Landroid/database/ContentObserver;"}, "V", pub,
                       NoOp);
    AddIntrinsicMethod(cr_cls, "unregisterContentObserver",
                       {"Landroid/database/ContentObserver;"}, "V", pub, NoOp);
    AddIntrinsicMethod(cr_cls, "getStreamTypes", {"Landroid/net/Uri;", "Ljava/lang/String;"},
                       "[Ljava/lang/String;", pub, ReturnNull);
    // Client 包装面后置（AOSP acquire*Client 无主返回 null 同值口径）
    AddIntrinsicMethod(cr_cls, "acquireContentProviderClient", {"Landroid/net/Uri;"},
                       "Landroid/content/ContentProviderClient;", pub, ReturnNull);
    AddIntrinsicMethod(cr_cls, "acquireUnstableContentProviderClient", {"Landroid/net/Uri;"},
                       "Landroid/content/ContentProviderClient;", pub, ReturnNull);
    // fd/流面 + 事务面：方法骨架（解析可达；调用 = AbstractMethodError 显式缺口）
    AddIntrinsicMethod(cr_cls, "openInputStream", {"Landroid/net/Uri;"},
                       "Ljava/io/InputStream;", pub, CROpenInputStream);
    AddMethodSkeleton(cr_cls, "openOutputStream", {"Landroid/net/Uri;"}, "Ljava/io/OutputStream;",
                      pub);
    AddMethodSkeleton(cr_cls, "openOutputStream", {"Landroid/net/Uri;", "Ljava/lang/String;"},
                      "Ljava/io/OutputStream;", pub);
    AddIntrinsicMethod(cr_cls, "openFile", {"Landroid/net/Uri;", "Ljava/lang/String;"},
                       "Landroid/os/ParcelFileDescriptor;", pub, CROpenFileDescriptor);
    AddIntrinsicMethod(cr_cls, "openFile",
                       {"Landroid/net/Uri;", "Ljava/lang/String;", "Landroid/os/CancellationSignal;"},
                       "Landroid/os/ParcelFileDescriptor;", pub, CROpenFileDescriptor);
    AddIntrinsicMethod(cr_cls, "openFileDescriptor", {"Landroid/net/Uri;", "Ljava/lang/String;"},
                       "Landroid/os/ParcelFileDescriptor;", pub, CROpenFileDescriptor);
    AddIntrinsicMethod(cr_cls, "openFileDescriptor",
                       {"Landroid/net/Uri;", "Ljava/lang/String;", "Landroid/os/CancellationSignal;"},
                       "Landroid/os/ParcelFileDescriptor;", pub, CROpenFileDescriptor);
    AddIntrinsicMethod(cr_cls, "openAssetFileDescriptor",
                       {"Landroid/net/Uri;", "Ljava/lang/String;"},
                       "Landroid/content/res/AssetFileDescriptor;", pub,
                       CROpenAssetFileDescriptor);
    AddMethodSkeleton(cr_cls, "openTypedAssetFileDescriptor",
                      {"Landroid/net/Uri;", "Ljava/lang/String;", "Landroid/os/Bundle;"},
                      "Landroid/content/res/AssetFileDescriptor;", pub);
    AddMethodSkeleton(cr_cls, "openTypedAssetFile",
                      {"Landroid/net/Uri;", "Ljava/lang/String;", "Landroid/os/Bundle;",
                       "Landroid/os/CancellationSignal;"},
                      "Landroid/content/res/AssetFileDescriptor;", pub);
    AddMethodSkeleton(cr_cls, "applyBatch", {"Ljava/lang/String;", "Ljava/util/ArrayList;"},
                      "[Landroid/content/ContentProviderResult;", pub);
    AddMethodSkeleton(cr_cls, "getPersistedUriPermissions", {}, "Ljava/util/List;", pub);
    AddMethodSkeleton(cr_cls, "getOutgoingPersistedUriPermissions", {}, "Ljava/util/List;", pub);
    AddMethodSkeleton(cr_cls, "loadThumbnail",
                      {"Landroid/net/Uri;", "Landroid/util/Size;", "Landroid/os/CancellationSignal;"},
                      "Landroid/graphics/Bitmap;", pub);
  }

}

}  // namespace nestvm::runtime
