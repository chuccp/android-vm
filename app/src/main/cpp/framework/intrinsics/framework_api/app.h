#pragma once

#include "framework/intrinsics/framework_api/common.h"

namespace nestvm::runtime {

Value ATCurrentActivityThread(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ATCurrentApplication(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ATCurrentPackageName(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ActAttach(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ActGetApplication(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ActGetWindow(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ActGetIntent(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ActSetContentView(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ActFindViewById(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ActAddContentView(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AppGetProcessName(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AppRegisterComponentCallbacks(VMState& state, VObject* self, const Value* args, size_t n,
                                    bool* ok);
Value AppUnregisterComponentCallbacks(VMState& state, VObject* self, const Value* args, size_t n,
                                      bool* ok);
Value ActStartActivityImpl(VMState& state, VObject* self, const Value* args, size_t n, bool* ok,
                           int request_code = -1);
Value ActLifecycleCallbacks(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok);
Value ActGetComponentName(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ActGetLocalClassName(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmHostActivityGetWindow(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmHostActivityGetApplication(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok);
Value VmHostActivitySetContentView(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok);
Value VmHostActivityAddContentView(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok);
Value VmHostActivityStartActivity(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok);
Value VmHostActivityStartActivityForResult(VMState& state, VObject* self, const Value* args,
                                           size_t n, bool* ok);
Value VmHostActivityFinish(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmHostActivityGetProcessName(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok);
Value IntentFilterInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value IntentFilterAddAction(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value IntentFilterAddCategory(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok);
Value IntentFilterCountActions(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok);
Value IntentFilterGetAction(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value IntentFilterHasAction(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
// android.content.ComponentName（framework_intent_identity.cc）
Value ComponentNameInit2(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ComponentNameInitCtx(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ComponentNameInitCtxClass(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok);
Value ComponentNameGetPackageName(VMState& state, VObject* self, const Value* args, size_t n,
                                  bool* ok);
Value ComponentNameGetClassName(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok);
Value ComponentNameFlattenToString(VMState& state, VObject* self, const Value* args, size_t n,
                                   bool* ok);
Value ComponentNameEquals(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ComponentNameUnflatten(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok);
Value CPAttachInfo(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CPGetContext(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CPSelfCall4(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CPSelfDeleteExtras(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CPSelfInsertExtras(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CPSelfQueryBundle(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CPSelfQuerySignal(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CPSelfUpdateExtras(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CRBulkInsert(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CRCallAuth(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CRCallUri(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CRDelete(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CRDeleteExtras(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CRGetType(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CROpenAssetFileDescriptor(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok);
Value CROpenFileDescriptor(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CROpenInputStream(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CRInsert(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CRInsertExtras(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CRQuery(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CRQueryBundle(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CRQuerySignal(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CRUpdate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CRUpdateExtras(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CWAttachBaseContext(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
// Context/ContextWrapper.startActivity(s)：AOSP 中经 AMS 拉起目标 Activity；
// 非 Activity Context（Application/ContextWrapper）同样必须落到 VmHost 启动面。
Value CtxStartActivity(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxStartActivities(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CWInitBase(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
const std::string& CtxDataRoot();
Value CtxDeleteDatabase(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxDeviceProtectedContext(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
std::string CtxExternalRoot();
Value CtxGetApplicationContext(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetApplicationInfo(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetPackageCodePath(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetBaseContext(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetCacheDir(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetCodeCacheDir(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetContentResolver(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetDataDir(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetDatabaseNames(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetDatabasePath(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetDir(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetExternalCacheDir(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetExternalCacheDirs(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetExternalFilesDir(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetExternalFilesDirs(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetExternalMediaDirs(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetFilesDir(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetFileStreamPath(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxOpenFileOutput(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxOpenFileInput(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetColor(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxObtainStyledAttributes(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok);
Value CtxObtainStyledAttrsRes(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok);
Value CtxGetTheme(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetMainLooper(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetStringArgs(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ActSetTheme(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetNoBackupFilesDir(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetPackageManager(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetPackageName(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxCreatePackageContext(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxCheckSelfPermission(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok);
Value CtxCheckCallingOrSelfPermission(VMState& state, VObject* self,
                                      const Value* args, size_t n, bool* ok);
Value CtxCheckCallingPermission(VMState& state, VObject* self, const Value* args,
                                size_t n, bool* ok);
Value CtxCheckPermission(VMState& state, VObject* self, const Value* args,
                         size_t n, bool* ok);
Value CtxEnforceCallingOrSelfPermission(VMState& state, VObject* self,
                                        const Value* args, size_t n, bool* ok);
Value CtxEnforcePermission(VMState& state, VObject* self, const Value* args,
                           size_t n, bool* ok);
Value CtxRevokeSelfPermissionOnKill(VMState& state, VObject* self,
                                    const Value* args, size_t n, bool* ok);
Value CtxRevokeSelfPermissionsOnKill(VMState& state, VObject* self,
                                     const Value* args, size_t n, bool* ok);
Value CtxGetSharedPreferences(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetSharedPreferencesPath(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetString(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetStringArray(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetText(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetTextArray(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxIsDeviceProtected(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxMoveDatabaseFrom(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxMoveSharedPreferencesFrom(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PMGetProviderInfo(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PMGetReceiverInfo(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PMGetActivityInfo(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PMGetPackageInfo(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PMGetApplicationInfo(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PMGetResourcesForApplication(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PMGetPackageUid(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PMGetPackageInfoFlags(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PMGetApplicationInfoFlags(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PMGetPackageUidFlags(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PMResolveContentProvider(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetSystemService(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetDisplay(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetSystemServiceClass(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok);

}  // namespace nestvm::runtime
