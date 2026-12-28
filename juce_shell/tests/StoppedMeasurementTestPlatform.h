#pragma once
#include <memory>
#include <future>
#include "HyphaBuildIdentity.h"
#include "../src/HyphaFaultSources.h"
#include "../src/HyphaFaultNotice.h"
#include "../src/signal/MeasureAdmissionFeedback.h"
#if defined(_WIN32)
 #include <process.h>
#else
 #include <unistd.h>
#endif
