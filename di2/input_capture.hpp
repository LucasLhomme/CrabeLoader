#pragma once
#include <windows.h>
using Di2CapturePredicate=bool(*)();
using Di2CaptureLog=void(*)(const char*,...);
bool installDi2InputCapture(Di2CapturePredicate predicate,Di2CaptureLog logger);
bool di2InputCaptureReady();
