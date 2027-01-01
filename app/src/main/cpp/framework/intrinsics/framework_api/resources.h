#pragma once

#include "framework/intrinsics/framework_api/common.h"

namespace nestvm::runtime {

Value ResGetConfiguration(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ResInitWithConfig(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
VObject* AllocResources(VMState& state, const std::string& apk_path, const std::string& package_name);
Value ResGetColor(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThemeSetTo(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThemeApplyStyle(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThemeObtainStyledSelf(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThemeObtainStyled28(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThemeObtainStyledSet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ThemeResolveAttribute(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ResGetResourcesSelf(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ResGetValue(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ResGetDrawable(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ResNewTheme(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriBuildUpon(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ResGetDisplayMetrics(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ResUpdateConfiguration(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ResGetDimensionPx(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ResGetDimension(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ResGetColorStateList(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ResGetStringArgs(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ResGetQuantityString(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ResGetBoolean(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ResGetInteger(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ResOpenRawResource(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ResOpenRawResourceFd(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ResResourceName(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ResResourceEntryName(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ResResourceTypeName(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value CtxGetResources(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ResGetAssets(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ResGetSystem(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmAssetsOpen(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmAssetsOpenInApk(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmAssetsList(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmAssetsListInApk(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmAssetsOpenFd(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmAssetsOpenXmlResourceParser(VMState& state, VObject* self, const Value* args, size_t n,
                                    bool* ok);
Value VmResOpenRawFd(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ResGetIdentifier(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ResGetString(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
void NotifyGuestLocaleFromConfiguration(VMState& state, VObject* cfg);
Value ResGetStringArray(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ResGetIntArray(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ResGetResourcePackageName(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok);
Value ResOpenXmlParser(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriDecode(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriEncode1(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriEncode2(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriEquals(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriFromParts(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriGetAuthority(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriGetEncodedAuthority(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriGetEncodedFragment(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriGetEncodedPath(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriGetEncodedQuery(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriGetFragment(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriGetHost(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriGetLastPathSegment(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriGetPath(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriGetPathSegments(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriGetPort(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriGetQuery(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriGetQueryParameter(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriGetQueryParameterNames(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriGetQueryParameters(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriGetScheme(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriGetSchemeSpecificPart(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriGetUserInfo(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriHashCode(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriIsAbsolute(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriIsHierarchical(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriIsOpaque(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriIsRelative(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriNormalizeScheme(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriParse(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriToString(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UriWithAppendedPath(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value XmlGetAttributeValue(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value XmlGetName(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value XmlNext(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);

}  // namespace nestvm::runtime
