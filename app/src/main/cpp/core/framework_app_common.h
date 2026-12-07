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
#include "core/framework_builtins.h"
#include "core/framework_api/app.h"
#include "core/framework_api/common.h"
#include "core/framework_api/misc.h"
#include "core/framework_api/net.h"
#include "core/framework_api/os.h"
#include "core/framework_api/resources.h"
#include "core/framework_api/view.h"
#include "core/framework_uri_internal.h"
#include "core/interpreter.h"
#include "core/intrinsic.h"
