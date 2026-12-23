#pragma once

#include <unistd.h>

#if defined(__ANDROID__)
#include <android/log.h>
#endif

#include <dirent.h>
#include <sys/stat.h>

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <new>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "core/builtins.h"
#include "core/builtins_api/activity_window.h"
#include "core/builtins_api/builtins.h"
#include "core/builtins_api/common.h"
#include "core/builtins_api/string.h"
#include "core/builtins_api/unsafe.h"
#include "core/class_linker.h"
#include "core/exception.h"
#include "framework/intrinsics/framework_builtins.h"
#include "framework/intrinsics/framework_api/app.h"
#include "framework/intrinsics/framework_api/common.h"
#include "framework/intrinsics/framework_api/misc.h"
#include "framework/intrinsics/framework_api/net.h"
#include "framework/intrinsics/framework_api/os.h"
#include "framework/intrinsics/framework_api/resources.h"
#include "framework/intrinsics/framework_api/view.h"
#include "framework/intrinsics/framework_uri_internal.h"
#include "core/interpreter.h"
#include "core/intrinsic.h"
