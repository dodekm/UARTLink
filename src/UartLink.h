#ifndef UARTLINK_ARDUINO_LIBRARY_HPP
#define UARTLINK_ARDUINO_LIBRARY_HPP

/**
 * @file UartLink.h
 * @brief Convenience umbrella header for Arduino library consumers.
 *
 * Includes the complete portable API and, in an Arduino build, ArduinoStream and
 * ArduinoClock. Portable host applications may include
 * `uartlink/uartlink.hpp` directly.
 */

#include "uartlink/uartlink.hpp"

#if defined(ARDUINO)
#include "uartlink/arduino_stream.hpp"
#endif

#endif  // UARTLINK_ARDUINO_LIBRARY_HPP
