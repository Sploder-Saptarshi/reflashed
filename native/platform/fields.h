// AIR's structures have no headers here: their fields are read by offset (armv7 layout, which wasm32 shares).
#pragma once

#define FIELD(object, offset, type) (*(type *)((char *)(object) + (offset)))
