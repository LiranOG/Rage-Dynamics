#pragma once
#include "core/hardware/backend.hpp"
#include <memory>
namespace rd {
std::unique_ptr<IHardwareBackend> makeDirectInput();
}
