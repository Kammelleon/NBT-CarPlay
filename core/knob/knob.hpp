// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the includes every part of the program shares

#pragma once
#include "platform/most-dsi/most/client.hpp"
#include "core/knob/kombi_list.hpp"
#include "platform/most-dsi/car/ccs_config.hpp"
#include "platform/most-dsi/car/ccs_input.hpp"
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <string>
#include <vector>
#include "core/knob/log_stamp.hpp"
#include "core/contract/ram3_audio.h"
#include "core/contract/ram3_car.h"
#include "core/contract/ram3_package.h"
#include "core/contract/ram3_phone.h"
#include "core/contract/ram3_screen.h"
