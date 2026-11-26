#ifndef UART_LINK_SFUN_COMMON_HPP
#define UART_LINK_SFUN_COMMON_HPP

#include <cmath>

namespace uartlink::simulink {

constexpr int kToken = 0;
constexpr int kStreamId = 1;
constexpr int kElementCount = 2;
constexpr int kSamplePeriod = 3;
constexpr int kLegacyCount = 3;
constexpr int kOptionalPeriodCount = 4;

inline bool hasPeriodParameter(SimStruct* simulation) {
    return ssGetSFcnParamsCount(simulation) == kOptionalPeriodCount;
}

inline double configuredPeriod(SimStruct* simulation) {
    return hasPeriodParameter(simulation)
               ? mxGetScalar(ssGetSFcnParam(simulation, kSamplePeriod))
               : INHERITED_SAMPLE_TIME;
}

inline bool isRealNumericScalar(const mxArray* value) {
    return value != nullptr && mxIsNumeric(value) && !mxIsComplex(value) &&
           !mxIsSparse(value) && mxGetNumberOfElements(value) == 1U;
}

inline bool isIntegerInRange(const mxArray* value, double minimum, double maximum) {
    if (!isRealNumericScalar(value)) {
        return false;
    }
    const double scalar = mxGetScalar(value);
    return scalar >= minimum && scalar <= maximum && scalar == std::floor(scalar);
}

inline bool parametersValid(SimStruct* simulation) {
    const mxArray* token = ssGetSFcnParam(simulation, kToken);
    if (token == nullptr || !mxIsUint64(token) || !isRealNumericScalar(token)) {
        ssSetErrorStatus(simulation, "Session token must be a scalar uint64.");
        return false;
    }
    if (!isIntegerInRange(ssGetSFcnParam(simulation, kStreamId), 0.0, 15.0)) {
        ssSetErrorStatus(simulation, "Stream ID must be an integer from 0 through 15.");
        return false;
    }
    if (!isIntegerInRange(ssGetSFcnParam(simulation, kElementCount), 1.0, 63.0)) {
        ssSetErrorStatus(simulation, "Simulink element count must be an integer from 1 through 63.");
        return false;
    }
    if (hasPeriodParameter(simulation)) {
        const mxArray* period = ssGetSFcnParam(simulation, kSamplePeriod);
        const double seconds = isRealNumericScalar(period) ? mxGetScalar(period) : 0.0;
        if (!std::isfinite(seconds) ||
            (seconds != INHERITED_SAMPLE_TIME && seconds <= 0.0)) {
            ssSetErrorStatus(simulation,
                             "Sample period must be -1 (inherited) or a positive finite scalar in seconds.");
            return false;
        }
    }
    return true;
}

inline bool initializeParameters(SimStruct* simulation) {
    const int count = hasPeriodParameter(simulation) ? kOptionalPeriodCount : kLegacyCount;
    ssSetNumSFcnParams(simulation, count);
    if (count != ssGetSFcnParamsCount(simulation) || !parametersValid(simulation)) {
        return false;
    }
    for (int index = 0; index < count; ++index) {
        ssSetSFcnParamTunable(simulation, index, 0);
    }
    return true;
}

inline void initializeSampleTime(SimStruct* simulation) {
    const double period = configuredPeriod(simulation);
    ssSetSampleTime(simulation, 0, period);
    ssSetOffsetTime(simulation, 0,
                    period == INHERITED_SAMPLE_TIME ? FIXED_IN_MINOR_STEP_OFFSET : 0.0);
}

inline bool shouldTransfer(SimStruct* simulation, int_T task_id) {
    return ssIsMajorTimeStep(simulation) &&
           (configuredPeriod(simulation) == INHERITED_SAMPLE_TIME ||
            ssIsSampleHit(simulation, 0, task_id));
}

inline void destroyArrays(mxArray* arrays[], size_t count) {
    for (size_t index = 0U; index < count; ++index) {
        if (arrays[index] != nullptr) {
            mxDestroyArray(arrays[index]);
        }
    }
}

}  // namespace uartlink::simulink

#endif
