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
#include "core/builtins_internal.h"
#include "core/class_linker.h"
#include "core/exception.h"
#include "core/framework_builtins.h"
#include "core/framework_builtins_internal.h"
#include "core/framework_uri_internal.h"
#include "core/interpreter.h"
#include "core/intrinsic.h"
