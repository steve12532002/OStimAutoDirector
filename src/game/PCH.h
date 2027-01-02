#pragma once

#include <SKSE/Impl/PCH.h>

#include <RE/Skyrim.h>
#include <SKSE/SKSE.h>

// windows.h 必須在 CommonLib 之後
#include <windows.h>
#undef GetObject
#undef min
#undef max

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <format>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

using namespace std::literals;
namespace logger = SKSE::log;
