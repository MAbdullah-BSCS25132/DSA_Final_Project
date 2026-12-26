#pragma once
#include "core/App.h"
#include "httplib.h"

void registerRoutes(httplib::Server& svr, AppContext& app);
