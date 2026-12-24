#pragma once

#define RADIOLIB_STATIC_ONLY 1
#include <RadioLib.h>
#include <helpers/radiolib/RadioLibWrappers.h>
#include <ThinkNodeM7Board.h>
#include <helpers/radiolib/CustomLR1110Wrapper.h>
#include <helpers/AutoDiscoverRTCClock.h>
#include <helpers/SensorManager.h>
#include <helpers/sensors/EnvironmentSensorManager.h>
#include <helpers/sensors/LocationProvider.h>
#ifdef DISPLAY_CLASS
  #include "NullDisplayDriver.h"
  #include <UITask.h>
#endif

extern ThinkNodeM7Board board;
extern WRAPPER_CLASS radio_driver;
extern AutoDiscoverRTCClock rtc_clock;
extern EnvironmentSensorManager sensors;

#ifdef DISPLAY_CLASS
  extern NullDisplayDriver display;
  extern UITask ui_task;
#endif

/// Probe the clock and retry LR1110 startup until the radio responds.
void radio_init();
/// Mount LittleFS or enter serial recovery. Auto-format only an unmarked, erased partition.
void mountM7Filesystem();
/// @fn bool m7::eraseServerStorage()
/// Clear LittleFS and reset provisioning while preserving unrelated NVS data.
namespace m7 { bool eraseServerStorage(); }
/// Generate a local identity before Wi-Fi, BLE and ADC users start.
mesh::LocalIdentity radio_new_identity();
