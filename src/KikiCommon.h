// license:GPLv3+
#pragma once

#include "plugins/LoggingPlugin.h"
#include "plugins/ScriptablePlugin.h"

#include <string>

using namespace std::string_literals;

namespace Kiki {
LPI_USE_CPP();
PSC_USE_ERROR();
}

#define LOGD Kiki::LPI_LOGD_CPP
#define LOGI Kiki::LPI_LOGI_CPP
#define LOGW Kiki::LPI_LOGW_CPP
#define LOGE Kiki::LPI_LOGE_CPP
